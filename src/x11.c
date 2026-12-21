#include "proofclick.h"
#include "text.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xfixes.h>
#include <sodium.h>
#include <stdio.h>

struct selection {
    Display *display;
    Window requestor, owner;
    Atom clipboard, targets, property, incr, requested;
    Atom formats[3], skip[3];
    Time timestamp;
    bool incremental;
    struct text text;
};

static void cancel(struct selection *s)
{
    if (s->requestor)
        XDestroyWindow(s->display, s->requestor);
    s->requestor = None;
    s->incremental = false;
    text_cancel(&s->text);
}

static void request(struct selection *s, Atom target)
{
    s->requested = target;
    XConvertSelection(s->display, s->clipboard, target, s->property,
                      s->requestor, s->timestamp);
}

static void begin(struct selection *s, Window owner, Time timestamp)
{
    cancel(s);
    if (!owner) {
        text_clear(&s->text);
        return;
    }
    // A fresh window isolates late replies and INCR chunks from older owners.
    s->owner = owner;
    s->timestamp = timestamp;
    s->requestor = XCreateSimpleWindow(s->display, DefaultRootWindow(s->display),
                                       0, 0, 1, 1, 0, 0, 0);
    XSelectInput(s->display, s->requestor, PropertyChangeMask);
    request(s, s->targets);
}

static void choose_format(struct selection *s, const Atom *targets, unsigned long count)
{
    int best = 3;
    for (unsigned long i = 0; i < count; i++) {
        for (int j = 0; j < 3; j++) {
            if (targets[i] == s->skip[j]) {
                cancel(s);
                return;
            }
            if (targets[i] == s->formats[j] && j < best)
                best = j;
        }
    }
    if (best == 3) {
        text_clear(&s->text);
        cancel(s);
    } else if (XGetSelectionOwner(s->display, s->clipboard) != s->owner) {
        cancel(s);
    } else {
        text_begin(&s->text);
        request(s, s->formats[best]);
    }
}

static void receive(struct selection *s)
{
    Atom type;
    int format;
    unsigned long count, remaining;
    unsigned char *data = NULL;
    // Deleting the property acknowledges each chunk to an INCR sender.
    int rc = XGetWindowProperty(s->display, s->requestor, s->property, 0, 262144,
                                True, AnyPropertyType, &type, &format, &count,
                                &remaining, &data);
    if (rc != Success || remaining) {
        cancel(s);
    } else if (s->requested == s->targets) {
        if (type == XA_ATOM && format == 32)
            choose_format(s, (Atom *)data, count);
        else
            cancel(s);
    } else if (!s->incremental && type == s->incr && format == 32) {
        s->incremental = true;
    } else if (type != s->requested || format != 8 ||
               (count && !text_append(&s->text, data, count))) {
        cancel(s);
    } else if (!s->incremental || !count) {
        if (text_finish(&s->text))
            play_snap();
        cancel(s);
    }
    if (data) {
        sodium_memzero(data, count * (format == 32 ? sizeof(long) : format / 8u));
        XFree(data);
    }
}

int watch_x11_clipboard(void)
{
    Display *d = XOpenDisplay(NULL);
    if (!d) {
        fputs("proofclick: cannot connect to Wayland or X11 display.\n", stderr);
        return 1;
    }
    int base, error;
    if (!XFixesQueryExtension(d, &base, &error)) {
        fputs("proofclick: XFixes extension unavailable.\n", stderr);
        XCloseDisplay(d);
        return 1;
    }
    struct selection s = {
        .display = d,
        .clipboard = XInternAtom(d, "CLIPBOARD", False),
        .targets = XInternAtom(d, "TARGETS", False),
        .property = XInternAtom(d, "PROOFCLICK_SEL", False),
        .incr = XInternAtom(d, "INCR", False),
        .formats = {XInternAtom(d, "UTF8_STRING", False),
                    XInternAtom(d, "text/plain;charset=utf-8", False),
                    XInternAtom(d, "text/plain", False)},
        .skip = {XInternAtom(d, "x-kde-passwordManagerHint", False),
                 XInternAtom(d, "application/x-kde-syncselection", False),
                 XInternAtom(d, "application/x-kde-onlyReplaceEmpty", False)},
    };
    text_init(&s.text);
    XFixesSelectSelectionInput(d, DefaultRootWindow(d), s.clipboard,
                               XFixesSetSelectionOwnerNotifyMask);
    begin(&s, XGetSelectionOwner(d, s.clipboard), CurrentTime);
    for (;;) {
        XEvent ev;
        XNextEvent(d, &ev);
        if (ev.type == base + XFixesSelectionNotify) {
            XFixesSelectionNotifyEvent *change = (XFixesSelectionNotifyEvent *)&ev;
            if (change->selection == s.clipboard)
                begin(&s, change->owner, change->selection_timestamp);
        } else if (ev.type == SelectionNotify && s.requestor &&
                   ev.xselection.requestor == s.requestor &&
                   ev.xselection.selection == s.clipboard &&
                   ev.xselection.target == s.requested) {
            if (ev.xselection.property == s.property)
                receive(&s);
            else
                cancel(&s);
        } else if (ev.type == PropertyNotify && s.incremental &&
                   ev.xproperty.window == s.requestor && ev.xproperty.atom == s.property &&
                   ev.xproperty.state == PropertyNewValue) {
            receive(&s);
        }
    }
}
