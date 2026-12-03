/*
 * ewmh.c - talk to the window manager (EWMH / NetWM) for workspaces,
 *          stacking and moving.  Plain Xlib.
 */
#include <stdlib.h>
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include "xcde.h"

Boolean ewmh_ok = False;

static Display *D;
static Window   R;
static Atom A_CUR, A_NUM, A_NAMES, A_UTF8, A_SUPPORTED, A_CHECK, A_MOVERESIZE,
            A_STATE, A_STICKY, A_ABOVE, A_SKIP_TB, A_SKIP_PG, A_WMDESK,
            A_WTYPE, A_WTYPE_DOCK, A_WTYPE_NORMAL;

static unsigned char *getprop(Window w, Atom a, Atom type, unsigned long *n)
{
    Atom rt;
    int rf;
    unsigned long nitems, after;
    unsigned char *data = NULL;

    if (XGetWindowProperty(D, w, a, 0, 65536, False, type, &rt, &rf,
                           &nitems, &after, &data) != Success || !data)
        return NULL;
    if (nitems == 0) {
        XFree(data);
        return NULL;
    }
    *n = nitems;
    return data;
}

static long get_cardinal(Atom a)
{
    unsigned long n;
    long *v = (long *)getprop(R, a, XA_CARDINAL, &n), r;

    if (!v)
        return -1;
    r = v[0];
    XFree(v);
    return r;
}

static void send_msg(Window w, Atom type, long l0, long l1, long l2, long l3, long l4)
{
    XEvent e;

    memset(&e, 0, sizeof e);
    e.xclient.type = ClientMessage;
    e.xclient.window = w;
    e.xclient.message_type = type;
    e.xclient.format = 32;
    e.xclient.data.l[0] = l0;
    e.xclient.data.l[1] = l1;
    e.xclient.data.l[2] = l2;
    e.xclient.data.l[3] = l3;
    e.xclient.data.l[4] = l4;
    XSendEvent(D, R, False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
    XFlush(D);
}

void ewmh_init(Display *dpy)
{
    unsigned long n;
    Window *w;

    D = dpy;
    R = DefaultRootWindow(dpy);
#define I(a) XInternAtom(D, a, False)
    A_CUR          = I("_NET_CURRENT_DESKTOP");
    A_NUM          = I("_NET_NUMBER_OF_DESKTOPS");
    A_NAMES        = I("_NET_DESKTOP_NAMES");
    A_UTF8         = I("UTF8_STRING");
    A_SUPPORTED    = I("_NET_SUPPORTED");
    A_CHECK        = I("_NET_SUPPORTING_WM_CHECK");
    A_MOVERESIZE   = I("_NET_WM_MOVERESIZE");
    A_STATE        = I("_NET_WM_STATE");
    A_STICKY       = I("_NET_WM_STATE_STICKY");
    A_ABOVE        = I("_NET_WM_STATE_ABOVE");
    A_SKIP_TB      = I("_NET_WM_STATE_SKIP_TASKBAR");
    A_SKIP_PG      = I("_NET_WM_STATE_SKIP_PAGER");
    A_WMDESK       = I("_NET_WM_DESKTOP");
    A_WTYPE        = I("_NET_WM_WINDOW_TYPE");
    A_WTYPE_DOCK   = I("_NET_WM_WINDOW_TYPE_DOCK");
    A_WTYPE_NORMAL = I("_NET_WM_WINDOW_TYPE_NORMAL");
#undef I
    w = (Window *)getprop(R, A_CHECK, XA_WINDOW, &n);
    ewmh_ok = (w != NULL);
    if (w)
        XFree(w);
}

static Boolean supported(Atom a)
{
    unsigned long n, i;
    Atom *v = (Atom *)getprop(R, A_SUPPORTED, XA_ATOM, &n);
    Boolean r = False;

    if (!v)
        return False;
    for (i = 0; i < n; i++)
        if (v[i] == a)
            r = True;
    XFree(v);
    return r;
}

int ewmh_num_desktops(void)   { return ewmh_ok ? (int)get_cardinal(A_NUM) : -1; }
int ewmh_current_desktop(void) { return ewmh_ok ? (int)get_cardinal(A_CUR) : -1; }

int ewmh_desktop_names(char **names, int max)
{
    unsigned long n, i;
    char *v = (char *)getprop(R, A_NAMES, A_UTF8, &n);
    int cnt = 0;
    char *p;

    if (!v)
        return 0;
    p = v;
    for (i = 0; i < n && cnt < max; i++) {
        if (v[i] == '\0') {
            names[cnt++] = strdup(p);
            p = v + i + 1;
        }
    }
    if (cnt < max && p < v + n)
        names[cnt++] = strndup(p, (v + n) - p);
    XFree(v);
    return cnt;
}

void ewmh_set_desktop_names(char **names, int n)
{
    size_t len = 0, off = 0;
    char *buf;
    int i;

    for (i = 0; i < n; i++)
        len += strlen(names[i]) + 1;
    buf = malloc(len + 1);
    for (i = 0; i < n; i++) {
        strcpy(buf + off, names[i]);
        off += strlen(names[i]) + 1;
    }
    XChangeProperty(D, R, A_NAMES, A_UTF8, 8, PropModeReplace,
                    (unsigned char *)buf, (int)len);
    XFlush(D);
    free(buf);
}

void ewmh_switch_desktop(int idx, Time t)
{
    if (ewmh_ok)
        send_msg(R, A_CUR, idx, (long)t, 0, 0, 0);
}

void ewmh_set_num_desktops(int n)
{
    if (ewmh_ok)
        send_msg(R, A_NUM, n, 0, 0, 0, 0);
}

void ewmh_setup_panel(Window w, Boolean sticky, Boolean ontop,
                      Boolean skiptaskbar, Boolean dock)
{
    Atom st[4];
    int n = 0;
    long all = 0xFFFFFFFFL;

    if (sticky) {
        st[n++] = A_STICKY;
        XChangeProperty(D, w, A_WMDESK, XA_CARDINAL, 32, PropModeReplace,
                        (unsigned char *)&all, 1);
    }
    if (ontop)
        st[n++] = A_ABOVE;
    if (skiptaskbar) {
        st[n++] = A_SKIP_TB;
        st[n++] = A_SKIP_PG;
    }
    XChangeProperty(D, w, A_STATE, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)st, n);
    XChangeProperty(D, w, A_WTYPE, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)(dock ? &A_WTYPE_DOCK : &A_WTYPE_NORMAL), 1);
}

void ewmh_toggle_above(Window w)
{
    send_msg(w, A_STATE, 2 /* toggle */, (long)A_ABOVE, 0, 1, 0);
}

Boolean ewmh_can_move(void)
{
    return ewmh_ok && supported(A_MOVERESIZE);
}

void ewmh_start_move(Window w, int xr, int yr, int button)
{
    XUngrabPointer(D, CurrentTime);
    send_msg(w, A_MOVERESIZE, xr, yr, 8 /* _NET_WM_MOVERESIZE_MOVE */, button, 1);
}

int ewmh_desktop_atom(Atom a)
{
    if (a == A_CUR)   return 1;
    if (a == A_NAMES) return 2;
    if (a == A_NUM)   return 3;
    return 0;
}
