#include "proofclick.h"
#include "client.h"
#include "text.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

struct watcher {
    struct wl_seat *seat;
    struct ext_data_control_manager_v1 *manager;
    uint32_t seat_id, manager_id;
    bool finished;

    // The compositor introduces one offer immediately before its selection event.
    char mime[64];
    int priority;
    bool skip;

    struct text text;
    int fd;
    int64_t deadline;
};

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void cancel_transfer(struct watcher *w)
{
    if (w->fd >= 0) {
        close(w->fd);
        w->fd = -1;
        text_cancel(&w->text);
    }
}

static void read_chunk(struct watcher *w)
{
    unsigned char buf[16384];
    ssize_t n = read(w->fd, buf, sizeof buf);
    if (n < 0 && (errno == EINTR || errno == EAGAIN))
        return;
    if (n > 0) {
        bool ok = text_append(&w->text, buf, (size_t)n);
        sodium_memzero(buf, (size_t)n);
        if (ok)
            return;
    }
    bool snap = n == 0 && text_finish(&w->text);
    cancel_transfer(w);
    if (snap)
        play_snap();
}

static void mime_type(void *data, struct ext_data_control_offer_v1 *offer, const char *mime)
{
    (void)offer;
    struct watcher *w = data;
    if (w->skip)
        return;

    if (!strcasecmp(mime, "x-kde-passwordManagerHint") ||
        !strcasecmp(mime, "application/x-kde-syncselection") ||
        !strcasecmp(mime, "application/x-kde-onlyReplaceEmpty")) {
        w->skip = true;
        return;
    }

    if (w->priority == 3 || strlen(mime) >= sizeof w->mime)
        return;

    int priority = 0;
    if (!strcasecmp(mime, "text/plain;charset=utf-8") ||
        !strcasecmp(mime, "text/plain; charset=utf-8"))
        priority = 3;
    else if (w->priority < 2 && !strcasecmp(mime, "UTF8_STRING"))
        priority = 2;
    else if (w->priority < 1 && !strcasecmp(mime, "text/plain"))
        priority = 1;

    if (priority > w->priority) {
        w->priority = priority;
        strcpy(w->mime, mime);
    }
}

static void data_offer(void *data, struct ext_data_control_device_v1 *device,
                       struct ext_data_control_offer_v1 *offer)
{
    (void)device;
    static const struct ext_data_control_offer_v1_listener listener = {.offer = mime_type};
    struct watcher *w = data;
    w->priority = 0;
    w->skip = false;
    ext_data_control_offer_v1_add_listener(offer, &listener, w);
}

static void start_transfer(struct watcher *w, struct ext_data_control_offer_v1 *offer)
{
    // Only our end is nonblocking. The source may expect blocking writes.
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0) {
        perror("proofclick: pipe");
        return;
    }
    if (fcntl(fds[0], F_SETFL, O_NONBLOCK) < 0) {
        perror("proofclick: nonblocking read");
        close(fds[0]);
        close(fds[1]);
        return;
    }
    w->fd = fds[0];
    w->deadline = now_ms() + 500;
    text_begin(&w->text);
    ext_data_control_offer_v1_receive(offer, w->mime, fds[1]);
    close(fds[1]);
}

static void selection(void *data, struct ext_data_control_device_v1 *device,
                      struct ext_data_control_offer_v1 *offer)
{
    (void)device;
    struct watcher *w = data;
    cancel_transfer(w);
    if (!offer) {
        text_clear(&w->text);
        return;
    }
    if (!w->skip) {
        if (w->priority)
            start_transfer(w, offer);
        else
            text_clear(&w->text);
    }
    ext_data_control_offer_v1_destroy(offer);
}

static void primary(void *data, struct ext_data_control_device_v1 *device,
                    struct ext_data_control_offer_v1 *offer)
{
    (void)data;
    (void)device;
    if (offer)
        ext_data_control_offer_v1_destroy(offer);
}

static void finished(void *data, struct ext_data_control_device_v1 *device)
{
    (void)device;
    ((struct watcher *)data)->finished = true;
}

static void global(void *data, struct wl_registry *registry, uint32_t id,
                   const char *interface, uint32_t version)
{
    (void)version;
    struct watcher *w = data;
    if (!w->seat && !strcmp(interface, wl_seat_interface.name)) {
        w->seat_id = id;
        w->seat = wl_registry_bind(registry, id, &wl_seat_interface, 1);
    } else if (!w->manager && !strcmp(interface, ext_data_control_manager_v1_interface.name)) {
        w->manager_id = id;
        w->manager = wl_registry_bind(registry, id, &ext_data_control_manager_v1_interface, 1);
    }
}

static void removed(void *data, struct wl_registry *registry, uint32_t id)
{
    (void)registry;
    struct watcher *w = data;
    if (id == w->seat_id || id == w->manager_id)
        w->finished = true;
}

static int run(struct watcher *w, struct wl_display *display)
{
    // This thread exclusively owns the display and its single event queue.
    while (!w->finished) {
        struct pollfd fds[] = {{wl_display_get_fd(display), POLLIN, 0}, {w->fd, POLLIN, 0}};
        if (wl_display_flush(display) < 0) {
            if (errno != EAGAIN)
                return -1;
            fds[0].events |= POLLOUT;
        }
        int timeout = -1;
        if (w->fd >= 0) {
            int64_t left = w->deadline - now_ms();
            if (left <= 0) {
                cancel_transfer(w);
                continue;
            }
            timeout = (int)left;
        }
        if (poll(fds, 2, timeout) < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        // Replacement takes precedence over EOF, even if the new pipe reuses the fd.
        if (fds[0].revents & (POLLIN | POLLERR | POLLHUP)) {
            if (wl_display_dispatch(display) < 0)
                return -1;
        } else if (fds[1].revents && now_ms() < w->deadline) {
            read_chunk(w);
        }
    }
    return 0;
}

int watch_clipboard(void)
{
    static const struct wl_registry_listener registry_events = {global, removed};
    static const struct ext_data_control_device_v1_listener events = {
        .data_offer = data_offer, .selection = selection,
        .finished = finished, .primary_selection = primary,
    };
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) {
        fputs("proofclick: cannot connect to Wayland. Run inside a Wayland session.\n", stderr);
        return 1;
    }
    struct watcher w = {.fd = -1};
    int status = 1;
    struct wl_registry *registry = wl_display_get_registry(display);
    if (!registry || wl_registry_add_listener(registry, &registry_events, &w) < 0 ||
        wl_display_roundtrip(display) < 0 || w.finished || !w.manager || !w.seat) {
        fputs("proofclick: need a Wayland seat and access to ext-data-control-v1.\n", stderr);
    } else {
        text_init(&w.text);
        struct ext_data_control_device_v1 *device =
            ext_data_control_manager_v1_get_data_device(w.manager, w.seat);
        if (!device || ext_data_control_device_v1_add_listener(device, &events, &w) < 0 ||
            run(&w, display) < 0)
            fputs("proofclick: Wayland connection lost.\n", stderr);
        else
            status = 0;
        cancel_transfer(&w);
        sodium_memzero(&w.text, sizeof w.text);
        if (device)
            ext_data_control_device_v1_destroy(device);
    }
    if (w.manager)
        ext_data_control_manager_v1_destroy(w.manager);
    if (w.seat)
        wl_seat_destroy(w.seat);
    if (registry)
        wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return status;
}
