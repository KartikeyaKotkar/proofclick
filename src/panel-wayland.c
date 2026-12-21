#include "panel.h"
#include "xdg-shell.h"
#include <glib-unix.h>
#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon.h>

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_surface *surface, *cursor_surface;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct wl_keyboard *keyboard;
static struct wl_touch *touch;
static struct wl_cursor_theme *theme;
static struct xdg_wm_base *shell;
static struct xdg_toplevel *toplevel;
static struct xkb_state *keys;
static int px, py, scale = 1, pending;
static bool configured, dirty;

static void released(void *data, struct wl_buffer *buffer)
{
    wl_buffer_destroy(buffer);
    pending--;
    if (dirty)
        wayland_draw();
}

void wayland_draw(void)
{
    if (!configured || pending >= 2) {
        dirty = true;
        return;
    }
    int w = WIDTH * scale, h = HEIGHT * scale, size = w * h * 4;
    int fd = memfd_create("proofclick-panel", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) {
        if (fd >= 0)
            close(fd);
        panel_close();
        return;
    }
    void *pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (pixels == MAP_FAILED) {
        close(fd);
        panel_close();
        return;
    }
    panel_draw(pixels, scale);
    munmap(pixels, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    close(fd);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    static const struct wl_buffer_listener listener = {.release = released};
    wl_buffer_add_listener(buffer, &listener, NULL);
    pending++;
    dirty = false;
    wl_surface_set_buffer_scale(surface, scale);
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage(surface, 0, 0, WIDTH, HEIGHT);
    wl_surface_commit(surface);
    wl_display_flush(display);
}

static void enter(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *s,
                  wl_fixed_t x, wl_fixed_t y)
{
    px = wl_fixed_to_int(x);
    py = wl_fixed_to_int(y);
    if (!theme)
        theme = wl_cursor_theme_load(NULL, 24, shm);
    struct wl_cursor *cursor = theme ? wl_cursor_theme_get_cursor(theme, "left_ptr") : NULL;
    if (cursor && cursor->image_count) {
        struct wl_cursor_image *image = cursor->images[0];
        wl_pointer_set_cursor(p, serial, cursor_surface, image->hotspot_x, image->hotspot_y);
        wl_surface_attach(cursor_surface, wl_cursor_image_get_buffer(image), 0, 0);
        wl_surface_damage(cursor_surface, 0, 0, image->width, image->height);
        wl_surface_commit(cursor_surface);
    }
}

static void motion(void *data, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
    px = wl_fixed_to_int(x);
    py = wl_fixed_to_int(y);
    panel_pointer(px, py, false);
}

static void press(uint32_t serial, int x, int y)
{
    if (y < 80 && x < 310)
        xdg_toplevel_move(toplevel, seat, serial);
    else
        panel_pointer(x, y, true);
}

static void button(void *data, struct wl_pointer *p, uint32_t serial, uint32_t time,
                   uint32_t code, uint32_t state)
{
    if (code == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_PRESSED)
        press(serial, px, py);
}

static void touch_down(void *data, struct wl_touch *t, uint32_t serial, uint32_t time,
                       struct wl_surface *s, int32_t id, wl_fixed_t x, wl_fixed_t y)
{
    press(serial, wl_fixed_to_int(x), wl_fixed_to_int(y));
}

static void keymap(void *data, struct wl_keyboard *k, uint32_t format, int fd, uint32_t size)
{
    if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && size > 1) {
        char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map != MAP_FAILED) {
            struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            struct xkb_keymap *km = ctx ? xkb_keymap_new_from_buffer(ctx, map, size - 1,
                XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
            xkb_state_unref(keys);
            keys = km ? xkb_state_new(km) : NULL;
            xkb_keymap_unref(km);
            xkb_context_unref(ctx);
            munmap(map, size);
        }
    }
    close(fd);
}

static void key(void *data, struct wl_keyboard *k, uint32_t serial, uint32_t time,
                uint32_t code, uint32_t state)
{
    if (keys && state == WL_KEYBOARD_KEY_STATE_PRESSED)
        panel_key(xkb_state_key_get_one_sym(keys, code + 8));
}

static void modifiers(void *data, struct wl_keyboard *k, uint32_t serial, uint32_t depressed,
                      uint32_t latched, uint32_t locked, uint32_t group)
{
    if (keys)
        xkb_state_update_mask(keys, depressed, latched, locked, 0, 0, group);
}

// Seat v1 has no pointer frames, repeat info or touch shape events.
static void leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {}
static void axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) {}
static void focus_in(void *d, struct wl_keyboard *k, uint32_t n, struct wl_surface *s, struct wl_array *a) {}
static void focus_out(void *d, struct wl_keyboard *k, uint32_t n, struct wl_surface *s) {}
static void touch_up(void *d, struct wl_touch *t, uint32_t n, uint32_t time, int32_t id) {}
static void touch_motion(void *d, struct wl_touch *t, uint32_t time, int32_t id, wl_fixed_t x, wl_fixed_t y) {}
static void touch_end(void *d, struct wl_touch *t) {}

static void capabilities(void *data, struct wl_seat *s, uint32_t caps)
{
    static const struct wl_pointer_listener mouse = {
        .enter = enter, .leave = leave, .motion = motion, .button = button, .axis = axis};
    static const struct wl_keyboard_listener kb = {
        .keymap = keymap, .enter = focus_in, .leave = focus_out, .key = key, .modifiers = modifiers};
    static const struct wl_touch_listener taps = {
        .down = touch_down, .up = touch_up, .motion = touch_motion, .frame = touch_end, .cancel = touch_end};
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !pointer) {
        pointer = wl_seat_get_pointer(s);
        wl_pointer_add_listener(pointer, &mouse, NULL);
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !keyboard) {
        keyboard = wl_seat_get_keyboard(s);
        wl_keyboard_add_listener(keyboard, &kb, NULL);
    }
    if ((caps & WL_SEAT_CAPABILITY_TOUCH) && !touch) {
        touch = wl_seat_get_touch(s);
        wl_touch_add_listener(touch, &taps, NULL);
    }
}

static void ping(void *d, struct xdg_wm_base *base, uint32_t serial)
{
    xdg_wm_base_pong(base, serial);
}

static void format(void *d, struct wl_shm *s, uint32_t fmt) {}
static void geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t w, int32_t h,
                     int32_t sub, const char *make, const char *model, int32_t transform) {}
static void mode(void *d, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t hz) {}
static void done(void *d, struct wl_output *o) {}
static void output_scale(void *d, struct wl_output *o, int32_t factor)
{
    if (factor > 1 && scale == 1) {
        scale = 2;
        wayland_draw();
    }
}

static void global(void *data, struct wl_registry *r, uint32_t name, const char *iface, uint32_t v)
{
    if (!strcmp(iface, "wl_compositor") && v >= 3)
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, 3);
    else if (!strcmp(iface, "wl_shm")) {
        static const struct wl_shm_listener events = {.format = format};
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
        wl_shm_add_listener(shm, &events, NULL);
    } else if (!strcmp(iface, "xdg_wm_base")) {
        static const struct xdg_wm_base_listener events = {.ping = ping};
        shell = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(shell, &events, NULL);
    } else if (!strcmp(iface, "wl_seat") && !seat) {
        static const struct wl_seat_listener events = {.capabilities = capabilities};
        seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
        wl_seat_add_listener(seat, &events, NULL);
    } else if (!strcmp(iface, "wl_output") && v >= 2) {
        static const struct wl_output_listener events = {
            .geometry = geometry, .mode = mode, .done = done, .scale = output_scale};
        struct wl_output *output = wl_registry_bind(r, name, &wl_output_interface, 2);
        wl_output_add_listener(output, &events, NULL);
    }
}

static void removed(void *d, struct wl_registry *r, uint32_t name) {}
static void resize(void *d, struct xdg_toplevel *t, int w, int h, struct wl_array *states) {}
static void close_window(void *d, struct xdg_toplevel *t) { panel_close(); }

static void configure(void *d, struct xdg_surface *s, uint32_t serial)
{
    xdg_surface_ack_configure(s, serial);
    configured = true;
    wayland_draw();
}

static gboolean dispatch(int fd, GIOCondition events, gpointer data)
{
    if (events & (G_IO_ERR | G_IO_HUP) || wl_display_dispatch(display) < 0) {
        panel_close();
        return G_SOURCE_REMOVE;
    }
    wl_display_flush(display);
    return G_SOURCE_CONTINUE;
}

bool wayland_open(void)
{
    if (!g_getenv("WAYLAND_DISPLAY") && !g_getenv("WAYLAND_SOCKET"))
        return false;
    display = wl_display_connect(NULL);
    if (!display)
        return false;
    static const struct wl_registry_listener registry = {.global = global, .global_remove = removed};
    wl_registry_add_listener(wl_display_get_registry(display), &registry, NULL);
    if (wl_display_roundtrip(display) < 0 || !shell || !compositor || !shm || !seat) {
        wl_display_disconnect(display);
        return false;
    }
    surface = wl_compositor_create_surface(compositor);
    cursor_surface = wl_compositor_create_surface(compositor);
    struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(shell, surface);
    static const struct xdg_surface_listener events = {.configure = configure};
    xdg_surface_add_listener(xdg, &events, NULL);
    toplevel = xdg_surface_get_toplevel(xdg);
    static const struct xdg_toplevel_listener window = {.configure = resize, .close = close_window};
    xdg_toplevel_add_listener(toplevel, &window, NULL);
    xdg_toplevel_set_title(toplevel, "ProofClick");
    xdg_toplevel_set_app_id(toplevel, "proofclick");
    xdg_toplevel_set_min_size(toplevel, WIDTH, HEIGHT);
    xdg_toplevel_set_max_size(toplevel, WIDTH, HEIGHT);
    wl_surface_commit(surface);
    wl_display_flush(display);
    g_unix_fd_add(wl_display_get_fd(display), G_IO_IN | G_IO_HUP | G_IO_ERR, dispatch, NULL);
    return true;
}
