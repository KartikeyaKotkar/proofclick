#include "panel.h"
#include <png.h>
#include <sys/mman.h>
#include <X11/keysym.h>
#include <string.h>
#include <unistd.h>

// Both window backends draw the same pre-rendered controls. Coordinates below
// are logical pixels in assets/panel.svg, including the off-screen states.
static const unsigned char normal[] = {
#include "panel.inc"
};
static const unsigned char large[] = {
#include "panel2.inc"
};

enum control { WATCH, SNAP, THOCK, POP, PLAY, LOGIN, CLOSE, COUNT };
struct rect { int x, y, w, h; };
static const struct rect controls[] = {
    [WATCH] = {24, 92, 312, 44}, [SNAP] = {32, 177, 68, 34},
    [THOCK] = {106, 177, 68, 34}, [POP] = {180, 177, 68, 34},
    [PLAY] = {254, 177, 74, 34}, [LOGIN] = {24, 228, 312, 44},
    [CLOSE] = {316, 12, 32, 32}
};

static AppState *state;
static bool wayland, playing;
static int focus = -1;
static guint preview_timer;

static void patch(uint32_t *dst, const uint32_t *src, int scale,
                  int x, int y, int w, int h, int source_y)
{
    int stride = WIDTH * scale;
    for (int i = 0; i < h * scale; i++)
        memcpy(dst + (y * scale + i) * stride + x * scale,
               src + (source_y * scale + i) * stride + x * scale, w * scale * 4);
}

void panel_draw(uint32_t *pixels, int scale)
{
    png_image image = {.version = PNG_IMAGE_VERSION};
    if (!png_image_begin_read_from_memory(&image, scale == 2 ? large : normal,
                                         scale == 2 ? sizeof large : sizeof normal) ||
        image.width != (unsigned)(WIDTH * scale) || image.height != (unsigned)(472 * scale))
        g_error("Invalid embedded settings image");
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
    image.format = PNG_FORMAT_BGRA;
#else
    image.format = PNG_FORMAT_ARGB;
#endif
    size_t bytes = PNG_IMAGE_SIZE(image);
    uint32_t *sheet = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (sheet == MAP_FAILED)
        g_error("Cannot allocate settings image");
    if (!png_image_finish_read(&image, NULL, sheet, 0, NULL))
        g_error("Cannot decode settings image");
    memcpy(pixels, sheet, WIDTH * HEIGHT * scale * scale * 4);
    if (state->daemon_pid)
        patch(pixels, sheet, scale, 278, 100, 50, 28, 324);
    if (state->daemon_pid || state->failed)
        patch(pixels, sheet, scale, 24, 115, 224, 20, state->failed ? 342 : 322);
    if (state->autostart)
        patch(pixels, sheet, scale, 278, 236, 50, 28, 324);
    patch(pixels, sheet, scale, controls[SNAP + state->sound_idx].x, 177, 68, 34, 367);
    if (playing)
        patch(pixels, sheet, scale, 254, 177, 74, 34, 367);
    if (state->error)
        patch(pixels, sheet, scale, 0, 283, WIDTH, 32, state->error == SAVE_ERROR ? 405 : 433);

    munmap(sheet, bytes);
    if (focus >= 0) {
        struct rect r = controls[focus];
        for (int y = -4; y < r.h + 4; y++)
            for (int x = -4; x < r.w + 4; x++) {
                if (x >= -2 && x < r.w + 2 && y >= -2 && y < r.h + 2)
                    continue;
                for (int dy = 0; dy < scale; dy++)
                    for (int dx = 0; dx < scale; dx++)
                        pixels[((r.y + y) * scale + dy) * WIDTH * scale + (r.x + x) * scale + dx] = 0xff00745d;
            }
    }
}

void panel_refresh(AppState *st)
{
    if (!st->open)
        return;
    if (wayland)
        wayland_draw();
    else
        x11_draw();
}

void panel_close(void)
{
    state->open = false;
    g_application_quit(state->app);
}

static gboolean end_preview(gpointer data)
{
    playing = false;
    preview_timer = 0;
    panel_refresh(data);
    return G_SOURCE_REMOVE;
}

static void activate(int control)
{
    switch (control) {
    case WATCH: set_watching(state, !state->daemon_pid); break;
    case LOGIN: set_autostart(state, !state->autostart); break;
    case SNAP: case THOCK: case POP: select_sound(state, control - SNAP); break;
    case PLAY:
        if (preview_timer)
            g_source_remove(preview_timer);
        playing = true;
        preview_timer = g_timeout_add(250, end_preview, state);
        preview(state);
        break;
    case CLOSE: panel_close(); break;
    }
}

void panel_key(unsigned key)
{
    switch (key) {
    case XK_Escape: panel_close(); return;
    case XK_Return: case XK_KP_Enter: case XK_space:
        if (focus >= 0)
            activate(focus);
        return;
    case XK_ISO_Left_Tab: case XK_Left: case XK_Up:
        focus = focus <= 0 ? COUNT - 1 : focus - 1;
        break;
    case XK_Tab: case XK_Right: case XK_Down:
        focus = (focus + 1) % COUNT;
        break;
    default: return;
    }
    panel_refresh(state);
}

void panel_pointer(int x, int y, bool click)
{
    int hit = -1;
    for (int i = 0; i < COUNT; i++) {
        struct rect r = controls[i];
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
            hit = i;
    }
    if (focus != hit) {
        focus = hit;
        panel_refresh(state);
    }
    if (click && hit >= 0)
        activate(hit);
}

static bool screen_reader_enabled(void)
{
    g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!bus)
        return false;
    g_autoptr(GVariant) result = g_dbus_connection_call_sync(bus,
        "org.a11y.Bus", "/org/a11y/bus", "org.freedesktop.DBus.Properties", "Get",
        g_variant_new("(ss)", "org.a11y.Status", "ScreenReaderEnabled"), G_VARIANT_TYPE("(v)"),
        G_DBUS_CALL_FLAGS_NO_AUTO_START, 250, NULL, NULL);
    if (!result)
        return false;
    g_autoptr(GVariant) enabled = NULL;
    g_variant_get(result, "(v)", &enabled);
    return g_variant_is_of_type(enabled, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(enabled);
}

GApplication *panel_application(void)
{
    // Use the native widget accessibility tree for assistive technology.
    if (screen_reader_enabled()) {
        g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);
        if (exe) {
            g_autofree char *gtk = g_strconcat(exe, "-gtk", NULL);
            execl(gtk, gtk, (char *)NULL);
            g_printerr("proofclick-ui: GTK panel unavailable\n");
        }
    }
    return g_application_new(APP_ID, G_APPLICATION_HANDLES_COMMAND_LINE);
}

void panel_present(AppState *st)
{
    if (st->open) {
        if (!wayland)
            x11_raise();
        return;
    }
    state = st;
    wayland = wayland_open();
    if (!wayland && !x11_open()) {
        g_printerr("proofclick-ui: no usable Wayland or X11 display\n");
        return;
    }
    st->open = true;
    g_application_hold(st->app);
    set_watching(st, true);
}
