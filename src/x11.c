#include "proofclick.h"
#include "text.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xfixes.h>
#include <errno.h>
#include <poll.h>
#include <sodium.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool read_selection_text(Display *dpy, Window win, Atom prop, struct text *text)
{
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0, bytes_after = 0;
    unsigned char *data = NULL;

    if (XGetWindowProperty(dpy, win, prop, 0, 1024 * 256, True, AnyPropertyType,
                           &actual_type, &actual_format, &nitems, &bytes_after,
                           &data) != Success) {
        return false;
    }

    bool snap = false;
    Atom incr = XInternAtom(dpy, "INCR", False);
    if (actual_type != None && actual_type != incr && actual_format == 8 &&
        bytes_after == 0 && data && nitems > 0) {
        text_begin(text);
        if (text_append(text, data, (size_t)nitems))
            snap = text_finish(text);
        else
            text_cancel(text);
    } else if (actual_type == None) {
        text_clear(text);
    }

    if (data) {
        sodium_memzero(data, (size_t)nitems);
        XFree(data);
    }
    return snap;
}

int watch_x11_clipboard(void)
{
    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fputs("proofclick: cannot connect to Wayland or X11 display.\n", stderr);
        return 1;
    }

    int xfixes_event = 0, xfixes_err = 0;
    if (!XFixesQueryExtension(dpy, &xfixes_event, &xfixes_err)) {
        fputs("proofclick: XFixes extension unavailable.\n", stderr);
        XCloseDisplay(dpy);
        return 1;
    }

    Atom clipboard = XInternAtom(dpy, "CLIPBOARD", False);
    Atom utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    Atom prop = XInternAtom(dpy, "PROOFCLICK_SEL", False);
    Window win = XCreateSimpleWindow(dpy, DefaultRootWindow(dpy), 0, 0, 1, 1, 0, 0, 0);

    XFixesSelectSelectionInput(dpy, win, clipboard, XFixesSetSelectionOwnerNotifyMask);

    struct text text;
    text_init(&text);

    // Establish silent baseline from current X11 clipboard.
    XConvertSelection(dpy, clipboard, utf8, prop, win, CurrentTime);
    XFlush(dpy);

    int xfd = ConnectionNumber(dpy);
    for (;;) {
        while (XPending(dpy) > 0) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (ev.type == xfixes_event + XFixesSelectionNotify) {
                XFixesSelectionNotifyEvent *sev = (XFixesSelectionNotifyEvent *)&ev;
                if (sev->selection == clipboard) {
                    if (sev->owner == None) {
                        text_clear(&text);
                    } else {
                        XConvertSelection(dpy, clipboard, utf8, prop, win, CurrentTime);
                        XFlush(dpy);
                    }
                }
            } else if (ev.type == SelectionNotify) {
                if (ev.xselection.property == None) {
                    text_clear(&text);
                } else if (read_selection_text(dpy, win, prop, &text)) {
                    play_snap();
                }
            }
        }

        struct pollfd pfd = {.fd = xfd, .events = POLLIN};
        if (poll(&pfd, 1, -1) < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (pfd.revents & (POLLERR | POLLHUP))
            break;
    }

    sodium_memzero(&text, sizeof text);
    XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);
    return 0;
}
