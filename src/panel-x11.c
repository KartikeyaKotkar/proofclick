#include "panel.h"
#include <X11/Xutil.h>
#include <glib-unix.h>
#include <stdlib.h>
#include <sys/mman.h>

static Display *display;
static Window window;
static Atom wm_delete;
static int scale;

void x11_draw(void)
{
    int screen = DefaultScreen(display);
    XImage *image = XCreateImage(display, DefaultVisual(display, screen),
                                DefaultDepth(display, screen), ZPixmap, 0, NULL,
                                WIDTH * scale, HEIGHT * scale, 32, 0);
    if (!image || image->bits_per_pixel != 32 || image->red_mask != 0xff0000) {
        if (image)
            XDestroyImage(image);
        g_printerr("proofclick-ui: unsupported X11 visual, use proofclick-ui-gtk\n");
        panel_close();
        return;
    }
    size_t bytes = image->bytes_per_line * image->height;
    image->data = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (image->data == MAP_FAILED)
        g_error("Cannot allocate X11 window buffer");
    panel_draw((uint32_t *)image->data, scale);
    XPutImage(display, window, DefaultGC(display, screen), image, 0, 0, 0, 0,
              image->width, image->height);
    munmap(image->data, bytes);
    image->data = NULL;
    XDestroyImage(image);
    XFlush(display);
}

static gboolean dispatch(int fd, GIOCondition events, gpointer data)
{
    (void)fd;
    (void)data;
    if (events & (G_IO_HUP | G_IO_ERR)) {
        panel_close();
        return G_SOURCE_REMOVE;
    }
    while (XPending(display)) {
        XEvent ev;
        XNextEvent(display, &ev);
        switch (ev.type) {
        case ClientMessage:
            if ((Atom)ev.xclient.data.l[0] == wm_delete)
                panel_close();
            break;
        case Expose:
            if (!ev.xexpose.count)
                x11_draw();
            break;
        case KeyPress:
            panel_key(XLookupKeysym(&ev.xkey, (ev.xkey.state & ShiftMask) ? 1 : 0));
            break;
        case ButtonPress:
            if (ev.xbutton.button == Button1)
                panel_pointer(ev.xbutton.x / scale, ev.xbutton.y / scale, true);
            break;
        case MotionNotify:
            panel_pointer(ev.xmotion.x / scale, ev.xmotion.y / scale, false);
            break;
        }
    }
    return G_SOURCE_CONTINUE;
}

void x11_raise(void)
{
    XMapRaised(display, window);
    XFlush(display);
}

bool x11_open(void)
{
    display = XOpenDisplay(NULL);
    if (!display)
        return false;
    char *dpi = XGetDefault(display, "Xft", "dpi");
    const char *override = g_getenv("GDK_SCALE");
    scale = override ? (atoi(override) >= 2 ? 2 : 1) : (dpi && atoi(dpi) >= 144 ? 2 : 1);
    int w = WIDTH * scale, h = HEIGHT * scale;
    window = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, w, h, 0, 0, 0xfff9ec);
    XStoreName(display, window, "ProofClick");
    XClassHint hint = {"proofclick-ui", APP_ID};
    XSetClassHint(display, window, &hint);
    XSizeHints size = {.flags = PMinSize | PMaxSize, .min_width = w, .max_width = w,
                       .min_height = h, .max_height = h};
    XSetWMNormalHints(display, window, &size);
    wm_delete = XInternAtom(display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(display, window, &wm_delete, 1);
    XSelectInput(display, window, ExposureMask | KeyPressMask | ButtonPressMask | PointerMotionMask);
    x11_raise();
    g_unix_fd_add(ConnectionNumber(display), G_IO_IN | G_IO_HUP | G_IO_ERR, dispatch, NULL);
    return true;
}
