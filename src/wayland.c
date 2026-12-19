#include "proofclick.h"
#include "client.h"
#include "wlr-client.h"
#include "text.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

struct watcher {
    struct wl_seat *seat;
    struct ext_data_control_manager_v1 *manager;
    struct zwlr_data_control_manager_v1 *wlr_manager;
    uint32_t seat_id, manager_id, wlr_manager_id;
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

static void handle_mime(struct watcher *w, const char *mime)
{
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

static int prepare_pipe(struct watcher *w)
{
    // Only our end is nonblocking. The source may expect blocking writes.
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0) {
        perror("proofclick: pipe");
        return -1;
    }
    if (fcntl(fds[0], F_SETFL, O_NONBLOCK) < 0) {
        perror("proofclick: nonblocking read");
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    w->fd = fds[0];
    w->deadline = now_ms() + 500;
    text_begin(&w->text);
    return fds[1];
}

static void reset_offer(struct watcher *w)
{
    w->priority = 0;
    w->skip = false;
}

/* --- ext-data-control-v1 handlers --- */

static void ext_mime_type(void *data, struct ext_data_control_offer_v1 *offer, const char *mime)
{
    (void)offer;
    handle_mime(data, mime);
}

static void ext_data_offer(void *data, struct ext_data_control_device_v1 *device,
                           struct ext_data_control_offer_v1 *offer)
{
    (void)device;
    static const struct ext_data_control_offer_v1_listener listener = {.offer = ext_mime_type};
    struct watcher *w = data;
    reset_offer(w);
    ext_data_control_offer_v1_add_listener(offer, &listener, w);
}

static void ext_selection(void *data, struct ext_data_control_device_v1 *device,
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
        if (w->priority) {
            int write_fd = prepare_pipe(w);
            if (write_fd >= 0) {
                ext_data_control_offer_v1_receive(offer, w->mime, write_fd);
                close(write_fd);
            }
        } else {
            text_clear(&w->text);
        }
    }
    ext_data_control_offer_v1_destroy(offer);
}

static void ext_primary(void *data, struct ext_data_control_device_v1 *device,
                        struct ext_data_control_offer_v1 *offer)
{
    (void)data;
    (void)device;
    if (offer)
        ext_data_control_offer_v1_destroy(offer);
}

static void ext_finished(void *data, struct ext_data_control_device_v1 *device)
{
    (void)device;
    ((struct watcher *)data)->finished = true;
}

/* --- zwlr-data-control-v1 fallback handlers --- */

static void wlr_mime_type(void *data, struct zwlr_data_control_offer_v1 *offer, const char *mime)
{
    (void)offer;
    handle_mime(data, mime);
}

static void wlr_data_offer(void *data, struct zwlr_data_control_device_v1 *device,
                           struct zwlr_data_control_offer_v1 *offer)
{
    (void)device;
    static const struct zwlr_data_control_offer_v1_listener listener = {.offer = wlr_mime_type};
    struct watcher *w = data;
    reset_offer(w);
    zwlr_data_control_offer_v1_add_listener(offer, &listener, w);
}

static void wlr_selection(void *data, struct zwlr_data_control_device_v1 *device,
                          struct zwlr_data_control_offer_v1 *offer)
{
    (void)device;
    struct watcher *w = data;
    cancel_transfer(w);
    if (!offer) {
        text_clear(&w->text);
        return;
    }
    if (!w->skip) {
        if (w->priority) {
            int write_fd = prepare_pipe(w);
            if (write_fd >= 0) {
                zwlr_data_control_offer_v1_receive(offer, w->mime, write_fd);
                close(write_fd);
            }
        } else {
            text_clear(&w->text);
        }
    }
    zwlr_data_control_offer_v1_destroy(offer);
}

static void wlr_primary(void *data, struct zwlr_data_control_device_v1 *device,
                        struct zwlr_data_control_offer_v1 *offer)
{
    (void)data;
    (void)device;
    if (offer)
        zwlr_data_control_offer_v1_destroy(offer);
}

static void wlr_finished(void *data, struct zwlr_data_control_device_v1 *device)
{
    (void)device;
    ((struct watcher *)data)->finished = true;
}

/* --- Registry & Event Loop --- */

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
    } else if (!w->wlr_manager && !strcmp(interface, zwlr_data_control_manager_v1_interface.name)) {
        w->wlr_manager_id = id;
        w->wlr_manager = wl_registry_bind(registry, id, &zwlr_data_control_manager_v1_interface, 1);
    }
}

static void removed(void *data, struct wl_registry *registry, uint32_t id)
{
    (void)registry;
    struct watcher *w = data;
    if (id == w->seat_id || (w->manager && id == w->manager_id) ||
        (!w->manager && w->wlr_manager && id == w->wlr_manager_id))
        w->finished = true;
}

static int run(struct watcher *w, struct wl_display *display)
{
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

int watch_wayland_clipboard(void)
{
    static const struct wl_registry_listener registry_events = {global, removed};
    static const struct ext_data_control_device_v1_listener ext_events = {
        .data_offer = ext_data_offer, .selection = ext_selection,
        .finished = ext_finished, .primary_selection = ext_primary,
    };
    static const struct zwlr_data_control_device_v1_listener wlr_events = {
        .data_offer = wlr_data_offer, .selection = wlr_selection,
        .finished = wlr_finished, .primary_selection = wlr_primary,
    };

    struct wl_display *display = wl_display_connect(NULL);
    if (!display) {
        if (getenv("DISPLAY"))
            return -2;
        fputs("proofclick: cannot connect to Wayland. Run inside a Wayland session.\n", stderr);
        return 1;
    }

    struct watcher w = {.fd = -1};
    int status = 1;
    struct wl_registry *registry = wl_display_get_registry(display);
    if (!registry || wl_registry_add_listener(registry, &registry_events, &w) < 0 ||
        wl_display_roundtrip(display) < 0 || w.finished || !w.seat ||
        (!w.manager && !w.wlr_manager)) {
        fputs("proofclick: need a Wayland seat and access to ext-data-control-v1 or zwlr-data-control-v1.\n",
              stderr);
    } else {
        text_init(&w.text);
        if (w.manager) {
            struct ext_data_control_device_v1 *device =
                ext_data_control_manager_v1_get_data_device(w.manager, w.seat);
            if (!device || ext_data_control_device_v1_add_listener(device, &ext_events, &w) < 0 ||
                run(&w, display) < 0)
                fputs("proofclick: Wayland connection lost.\n", stderr);
            else
                status = 0;
            cancel_transfer(&w);
            if (device)
                ext_data_control_device_v1_destroy(device);
        } else {
            struct zwlr_data_control_device_v1 *device =
                zwlr_data_control_manager_v1_get_data_device(w.wlr_manager, w.seat);
            if (!device || zwlr_data_control_device_v1_add_listener(device, &wlr_events, &w) < 0 ||
                run(&w, display) < 0)
                fputs("proofclick: Wayland connection lost.\n", stderr);
            else
                status = 0;
            cancel_transfer(&w);
            if (device)
                zwlr_data_control_device_v1_destroy(device);
        }
        sodium_memzero(&w.text, sizeof w.text);
    }

    if (w.wlr_manager)
        zwlr_data_control_manager_v1_destroy(w.wlr_manager);
    if (w.manager)
        ext_data_control_manager_v1_destroy(w.manager);
    if (w.seat)
        wl_seat_destroy(w.seat);
    if (registry)
        wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return status;
}
