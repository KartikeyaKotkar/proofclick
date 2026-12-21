// Run only on a private X server. Act as the owner and inspect all requests.
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static Display *d;
static Window owner;
static Atom clipboard, targets, utf8;

static XSelectionRequestEvent expect(Atom target)
{
    XEvent ev;
    XNextEvent(d, &ev);
    assert(ev.type == SelectionRequest && ev.xselectionrequest.target == target);
    return ev.xselectionrequest;
}

static void reply(XSelectionRequestEvent r, Atom type, int format, const void *data, int n)
{
    XChangeProperty(d, r.requestor, r.property, type, format, PropModeReplace, data, n);
    XEvent ev = {.xselection = {.type = SelectionNotify, .requestor = r.requestor,
        .selection = clipboard, .target = r.target, .property = r.property, .time = r.time}};
    XSendEvent(d, r.requestor, False, 0, &ev);
    XFlush(d);
}

static void offer(const char *value, int chunks)
{
    static int initial = 1;
    if (!initial)
        XSetSelectionOwner(d, clipboard, owner, CurrentTime);
    initial = 0;
    Atom types[] = {targets, utf8, XInternAtom(d, "x-kde-passwordManagerHint", False)};
    reply(expect(targets), XA_ATOM, 32, types, value ? 2 : 3);
    if (!value)
        return;
    XSelectionRequestEvent r = expect(utf8);
    if (!chunks) {
        reply(r, utf8, 8, value, strlen(value));
        return;
    }
    XSelectInput(d, r.requestor, PropertyChangeMask);
    unsigned long size = strlen(value);
    reply(r, XInternAtom(d, "INCR", False), 32, &size, 1);
    for (int i = 0; i <= chunks; i++) {
        XEvent ev;
        do {
            XNextEvent(d, &ev);
            assert(ev.type == PropertyNotify);
        } while (ev.xproperty.state != PropertyDelete);
        if (i == chunks)
            XSelectInput(d, r.requestor, 0);
        XChangeProperty(d, r.requestor, r.property, utf8, 8, PropModeReplace,
                        (const unsigned char *)value + i, i == chunks ? 0 : 1);
        XFlush(d);
    }
}

int main(int argc, char **argv)
{
    assert(argc == 2 && !strcmp(argv[1], "--private-display"));
    alarm(10);
    d = XOpenDisplay(NULL);
    assert(d);
    owner = XCreateSimpleWindow(d, DefaultRootWindow(d), 0, 0, 1, 1, 0, 0, 0);
    clipboard = XInternAtom(d, "CLIPBOARD", False);
    targets = XInternAtom(d, "TARGETS", False);
    utf8 = XInternAtom(d, "UTF8_STRING", False);
    XSetSelectionOwner(d, clipboard, owner, CurrentTime);
    XSync(d, False);
    puts("ready");
    fflush(stdout);
    offer("old", 0);
    offer(NULL, 0);
    offer("old", 0);
    offer("new", 3);
    offer("new", 0);
    XSync(d, False);
    puts("done");
    fflush(stdout);
    getchar();
    XCloseDisplay(d);
}
