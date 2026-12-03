/*
 * icons.c - builtin vector icons drawn with Xlib on a 48x48 design grid
 *           and scaled to any size, plus loading of .xpm/.xbm files
 *           through Motif's XmGetPixmapByDepth().
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <X11/Xlib.h>
#include <Xm/Xm.h>
#include "xcde.h"

static Display *D;
static Colormap CM;
static Drawable DR;
static GC       G;
static int      S;
static Pixel    BG;
static Boolean  show_seconds = True;

#define K "#2a2a2a"     /* outline color */

/* ---------------------------------------------------------------- utils */

static Pixel C(const char *name)
{
    static struct { char *name; Pixel pix; } cache[128];
    static int n;
    XColor sc, ex;
    int i;

    for (i = 0; i < n; i++)
        if (!strcmp(cache[i].name, name))
            return cache[i].pix;
    if (!XAllocNamedColor(D, CM, name, &sc, &ex))
        sc.pixel = BlackPixel(D, DefaultScreen(D));
    if (n < 128) {
        cache[n].name = strdup(name);
        cache[n++].pix = sc.pixel;
    }
    return sc.pixel;
}

/* load the nearest available size of a family (core fonts are bitmaps here) */
static XFontStruct *font_family(const char *fam, int px)
{
    static struct { const char *fam; int px; XFontStruct *f; } cache[48];
    static int n;
    char name[160];
    XFontStruct *f = NULL;
    int i, d;

    if (px < 6)
        px = 6;
    for (i = 0; i < n; i++)
        if (cache[i].fam == fam && cache[i].px == px)
            return cache[i].f;
    for (d = 0; !f && d < 12; d++) {             /* px, px-1, px+1, px-2 ... */
        int t = px - d;
        if (t >= 6) {
            snprintf(name, sizeof name, fam, t);
            f = XLoadQueryFont(D, name);
        }
        if (!f && d) {
            snprintf(name, sizeof name, fam, px + d);
            f = XLoadQueryFont(D, name);
        }
    }
    if (!f)
        f = XLoadQueryFont(D, "fixed");
    if (n < 48) {
        cache[n].fam = fam;
        cache[n].px = px;
        cache[n++].f = f;
    }
    return f;
}

static const char SANS[]  = "-*-helvetica-bold-r-normal--%d-*-*-*-p-*-iso8859-1";
static const char SERIF[] = "-adobe-new century schoolbook-medium-r-normal--%d-*-*-*-p-*-iso8859-1";
static const char SERIFB[] = "-adobe-new century schoolbook-bold-r-normal--%d-*-*-*-p-*-iso8859-1";


/* derived shades of the icon background, for drop shadows and bevels */
static Pixel SHD, HIL;

static Pixel shade(Pixel p, double k)
{
    XColor c;
    c.pixel = p;
    XQueryColor(D, CM, &c);
    if (k < 1) {
        c.red *= k; c.green *= k; c.blue *= k;
    } else {
        c.red += (65535 - c.red) * (k - 1);
        c.green += (65535 - c.green) * (k - 1);
        c.blue += (65535 - c.blue) * (k - 1);
    }
    c.flags = DoRed | DoGreen | DoBlue;
    if (!XAllocColor(D, CM, &c))
        return p;
    return c.pixel;
}

static int sc(double v) { return (int)floor(v * S / 48.0 + 0.5); }

static void lw(double w)
{
    int p = sc(w);
    XSetLineAttributes(D, G, p < 1 ? 1 : p, LineSolid, CapRound, JoinRound);
}

static void rect(const char *fill, const char *line, double x, double y, double w, double h)
{
    int x0 = sc(x), y0 = sc(y), x1 = sc(x + w), y1 = sc(y + h);

    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    if (fill) {
        XSetForeground(D, G, C(fill));
        XFillRectangle(D, DR, G, x0, y0, x1 - x0, y1 - y0);
    }
    if (line) {
        lw(0);
        XSetForeground(D, G, C(line));
        XDrawRectangle(D, DR, G, x0, y0, x1 - x0 - 1, y1 - y0 - 1);
    }
}

static void ellipse_p(Pixel *fill, const char *line, double x, double y, double w, double h)
{
    int x0 = sc(x), y0 = sc(y), x1 = sc(x + w), y1 = sc(y + h);

    if (fill) {
        XSetForeground(D, G, *fill);
        XFillArc(D, DR, G, x0, y0, x1 - x0, y1 - y0, 0, 360 * 64);
    }
    if (line) {
        lw(0);
        XSetForeground(D, G, C(line));
        XDrawArc(D, DR, G, x0, y0, x1 - x0 - 1, y1 - y0 - 1, 0, 360 * 64);
    }
}

static void ellipse(const char *fill, const char *line, double x, double y, double w, double h)
{
    Pixel p;

    if (fill)
        p = C(fill);
    ellipse_p(fill ? &p : NULL, line, x, y, w, h);
}

static void poly(const char *fill, const char *line, int n, const double *pt)
{
    XPoint xp[32];
    int i;

    for (i = 0; i < n && i < 31; i++) {
        xp[i].x = sc(pt[2 * i]);
        xp[i].y = sc(pt[2 * i + 1]);
    }
    if (fill) {
        XSetForeground(D, G, C(fill));
        XFillPolygon(D, DR, G, xp, n, Complex, CoordModeOrigin);
    }
    if (line) {
        xp[n] = xp[0];
        lw(0);
        XSetForeground(D, G, C(line));
        XDrawLines(D, DR, G, xp, n + 1, CoordModeOrigin);
    }
}

static void line(const char *col, double w, double x1, double y1, double x2, double y2)
{
    lw(w);
    XSetForeground(D, G, C(col));
    XDrawLine(D, DR, G, sc(x1), sc(y1), sc(x2), sc(y2));
}

static void text_f(const char *fam, const char *col, double px, double cx, double cy,
                   const char *s)
{
    XFontStruct *f = font_family(fam, sc(px));
    XCharStruct ov;
    int dir, a, d, n = (int)strlen(s);

    if (!f)
        return;
    XSetFont(D, G, f->fid);
    XSetForeground(D, G, C(col));
    XTextExtents(f, s, n, &dir, &a, &d, &ov);
    XDrawString(D, DR, G, sc(cx) - (ov.lbearing + ov.rbearing) / 2,
                sc(cy) + (ov.ascent - ov.descent) / 2, s, n);
}

static void text(const char *col, double px, double cx, double cy, const char *s)
{
    text_f(SANS, col, px, cx, cy, s);
}

/* drop shadow helpers: same shape, offset, in a darker shade of the background */
static void shadow_rect(double x, double y, double w, double h, double o)
{
    XSetForeground(D, G, SHD);
    XFillRectangle(D, DR, G, sc(x + o), sc(y + o), sc(x + w) - sc(x), sc(y + h) - sc(y));
}

static void shadow_poly(int n, const double *pt, double o)
{
    XPoint xp[32];
    int i;
    for (i = 0; i < n && i < 32; i++) {
        xp[i].x = sc(pt[2 * i] + o);
        xp[i].y = sc(pt[2 * i + 1] + o);
    }
    XSetForeground(D, G, SHD);
    XFillPolygon(D, DR, G, xp, n, Complex, CoordModeOrigin);
}

/* raised (out) or sunken (in) bevel around a rectangle */
static void bevel(double x, double y, double w, double h, int out, const char *lt, const char *dk)
{
    line(out ? lt : dk, 0, x, y, x + w, y);
    line(out ? lt : dk, 0, x, y, x, y + h);
    line(out ? dk : lt, 0, x, y + h, x + w, y + h);
    line(out ? dk : lt, 0, x + w, y, x + w, y + h);
}

/* ---------------------------------------------------------------- icons */

static Pixel FACE;      /* slightly darker background, clock face */

static void poly_px(Pixel fill, int n, const double *pt)
{
    XPoint xp[32];
    int i;
    for (i = 0; i < n && i < 32; i++) {
        xp[i].x = sc(pt[2 * i]);
        xp[i].y = sc(pt[2 * i + 1]);
    }
    XSetForeground(D, G, fill);
    XFillPolygon(D, DR, G, xp, n, Complex, CoordModeOrigin);
}

#define OL "#3c3c3c"    /* CDE icons: dark grey outline */
#define WH "#f6f6f6"

static void i_clock(int st)
{
    static const double outer[] = { 5,2, 43,2, 46,5, 46,43, 43,46, 5,46, 2,43, 2,5 };
    static const double face[]  = { 16,7, 32,7, 41,16, 41,32, 32,41, 16,41, 7,32, 7,16 };
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    double a, h, m, s;
    int i;

    (void)st;
    poly(NULL, WH, 8, outer);
    {   /* dark inner edge of the frame */
        static const double o2[] = { 9.5,3, 38.5,3, 45,9.5, 45,38.5, 38.5,45, 9.5,45, 3,38.5, 3,9.5 };
        static const double ln[] = { 45,5.5, 45,42.5, 42.5,45, 5.5,45 };
        (void)o2;
        line("#6a6a6a", 0, ln[0], ln[1], ln[2], ln[3]);
        line("#6a6a6a", 0, ln[2], ln[3], ln[4], ln[5]);
        line("#6a6a6a", 0, ln[4], ln[5], ln[6], ln[7]);
    }
    poly_px(FACE, 8, face);
    line("#6a6a6a", 0, 7, 16, 16, 7);  line("#6a6a6a", 0, 16, 7, 32, 7);
    line("#6a6a6a", 0, 7, 16, 7, 32);
    line(WH, 0, 41, 16, 41, 32);       line(WH, 0, 41, 32, 32, 41);
    line(WH, 0, 32, 41, 16, 41);
    for (i = 0; i < 8; i++) {          /* small white crosses */
        double r = 19.5, x, y;
        a = i * M_PI / 4;
        x = 24 + r * sin(a);
        y = 24 - r * cos(a);
        line(WH, 0, x - 1.3, y, x + 1.3, y);
        line(WH, 0, x, y - 1.3, x, y + 1.3);
    }
    s = tm->tm_sec;
    m = tm->tm_min + s / 60.0;
    h = (tm->tm_hour % 12) + m / 60.0;
    a = h * M_PI / 6;
    line("#a8dcec", 1.8, 24, 24, 24 + 9 * sin(a), 24 - 9 * cos(a));
    a = m * M_PI / 30;
    line("#a8dcec", 1.3, 24, 24, 24 + 14 * sin(a), 24 - 14 * cos(a));
    if (show_seconds) {
        a = s * M_PI / 30;
        line("#e8e8e8", 0, 24, 24, 24 + 14.5 * sin(a), 24 - 14.5 * cos(a));
    }
}

static void i_calendar(int st)
{
    static const double ear[] = { 36,44, 43,37, 43,44 };
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char mon[16], day[8];

    (void)st;
    strftime(mon, sizeof mon, "%b", tm);
    snprintf(day, sizeof day, "%d", tm->tm_mday);

    shadow_rect(6, 7, 37, 37, 2.5);
    rect("#c4c4c4", OL, 6, 7, 37, 37);
    bevel(7, 8, 35, 35, 1, WH, "#8c8c8c");
    rect("#e4e4e4", OL, 11, 2, 4, 9);               /* binder hooks */
    rect("#e4e4e4", OL, 34, 2, 4, 9);
    poly("#ececec", OL, 3, ear);
    text_f(SERIF, "#000000", 18, 24.5, 18.5, mon);
    text_f(SERIF, "#000000", 18, 24.5, 34, day);
}

static void i_folder(int st)              /* file manager: drawer with folders */
{
    static const double sheet[] = { 22,16, 33,3, 40,8, 31,17 };
    (void)st;
    poly(WH, OL, 4, sheet);
    line("#2244e0", 2.2, 33.5, 4, 40, 8.5);
    shadow_rect(4, 17, 36, 24, 3);
    rect("#a9a9a9", OL, 4, 17, 36, 24);
    bevel(5, 18, 34, 22, 1, "#d6d6d6", "#7c7c7c");
    rect("#ff2020", NULL, 6, 14, 8, 3);
    rect("#ff20ff", NULL, 14, 14, 8, 3);
    rect("#20d040", NULL, 22, 14, 8, 3);
    rect("#20d0f0", NULL, 30, 14, 8, 3);
    rect(WH, OL, 13, 24, 18, 9);
    rect("#f0d000", NULL, 15, 26, 14, 3);
    rect("#e02020", NULL, 15, 26, 2, 1.5); rect("#e02020", NULL, 19, 26, 2, 1.5);
    rect("#e02020", NULL, 23, 26, 2, 1.5); rect("#e02020", NULL, 27, 26, 2, 1.5);
    rect("#202020", NULL, 15, 29, 14, 2);
}

static void i_editor(int st)
{
    static const double body[] = { 25,24, 22,27, 38,43, 41,40 };
    static const double cone[] = { 18,20, 25,24, 22,27 };
    static const double tip[]  = { 18,20, 20.5,21.5, 19.5,22.5 };
    static const double rub[]  = { 38,43, 41,40, 44,43, 41,46 };
    static const double sx[] = { 11,16, 18,23, 25,30 };
    int r;
    (void)st;
    shadow_rect(7, 4, 27, 34, 2.5);
    rect(WH, OL, 7, 4, 27, 34);
    for (r = 0; r < 4; r++) {                      /* handwriting */
        int y = 9 + r * 4;
        line("#303030", 0, sx[0], y, sx[1] - (r & 1), y);
        line("#303030", 0, sx[2], y, sx[3], y);
        if (r < 3) line("#303030", 0, sx[4], y, sx[5] - r, y);
    }
    shadow_poly(4, body, 2.5);
    poly("#ecd800", OL, 4, body);
    line("#a89800", 0, 23.5, 25.5, 39.5, 41.5);
    poly("#e8c898", OL, 3, cone);
    poly("#202020", NULL, 3, tip);
    poly("#e050c8", OL, 4, rub);
}

static void i_terminal(int st)
{
    (void)st;
    shadow_rect(4, 5, 40, 30, 2.5);
    rect("#c4c4c4", OL, 4, 5, 40, 30);
    rect("#1c2c1c", OL, 8, 9, 32, 21);
    line("#50e050", 1.5, 11, 13, 14, 16);
    line("#50e050", 1.5, 14, 16, 11, 19);
    line("#50e050", 1.5, 16, 20, 22, 20);
    rect("#a8a8a8", OL, 18, 35, 12, 3);
    shadow_rect(10, 38, 28, 6, 2);
    rect("#bcbcbc", OL, 10, 38, 28, 6);
}

static void i_home(int st)
{
    static const double roof[] = { 4,25, 24,7, 44,25 };
    (void)st;
    shadow_rect(10, 22, 28, 21, 2.5);
    rect("#8a8a8a", OL, 31, 9, 5, 10);
    rect("#d8d0c0", OL, 10, 22, 28, 21);
    poly("#a85040", OL, 3, roof);
    rect("#705040", OL, 20, 30, 8, 13);
    rect("#a8d0e8", OL, 12, 27, 6, 6);
    rect("#a8d0e8", OL, 30, 27, 6, 6);
}

static void i_mail(int st)                 /* in-tray with letters */
{
    static const double tray[] = { 2,26, 9,26, 12,32, 36,32, 39,26, 46,26, 46,41, 2,41 };
    if (st) {                              /* new mail: a second letter sticks out */
        rect(WH, OL, 13, 5, 28, 15);
        rect("#e02020", NULL, 34, 7, 4, 3);
    }
    rect(WH, OL, 8, 12, 32, 17);
    line("#505050", 0, 12, 16, 17, 16);
    line("#505050", 0, 12, 18, 15, 18);
    rect("#e02020", NULL, 32, 14, 2, 2); rect("#20c020", NULL, 34, 14, 2, 2);
    rect("#20c020", NULL, 32, 16, 2, 2); rect("#e02020", NULL, 34, 16, 2, 2);
    line("#505050", 0, 19, 23, 29, 23);
    line("#505050", 0, 19, 25, 26, 25);
    shadow_poly(8, tray, 2.5);
    poly("#bcbcbc", OL, 8, tray);
    line(WH, 0, 3, 27, 9, 27);
    line(WH, 0, 39, 27, 45, 27);
    line("#7c7c7c", 0, 12, 33, 36, 33);
    rect("#9c9c9c", NULL, 13, 35, 22, 2);
}

static void i_printer(int st)
{
    int y;
    (void)st;
    rect(WH, OL, 14, 5, 20, 12);
    for (y = 8; y <= 13; y += 2)
        line("#707070", 0, 17, y, 30 - (y & 2) * 2, y);
    shadow_rect(3, 15, 42, 19, 3);
    rect("#e2e2e2", OL, 3, 15, 42, 8);
    rect("#c8c8c8", OL, 3, 23, 42, 11);
    line("#5c5c5c", 0, 7, 27, 41, 27);
    rect("#6c6c6c", NULL, 36, 18, 5, 2);
    rect("#4a4a4a", NULL, 9, 34, 30, 3);
    rect("#ececec", OL, 10, 37, 28, 3);
}

static void i_style(int st)                /* style manager: desktop + palette + type */
{
    static const double pal[] = { 27,12, 33,7, 42,7, 46,12, 44,18, 37,21, 30,20 };
    (void)st;
    shadow_rect(8, 8, 28, 15, 2);
    rect("#b4b4b4", OL, 8, 8, 28, 15);
    rect("#d8d8d8", OL, 11, 11, 9, 7);
    rect("#d8d8d8", OL, 22, 11, 9, 7);
    line(OL, 0, 4, 14, 8, 14);
    shadow_rect(5, 25, 12, 17, 2);
    rect("#a8a8a8", OL, 5, 25, 12, 17);
    line(OL, 0, 9, 25, 9, 31);
    line(OL, 0, 13, 25, 13, 31);
    line("#d0d0d0", 0, 6, 34, 16, 34);
    poly("#ece0c8", OL, 7, pal);
    ellipse("#e02020", NULL, 29.5, 12.5, 3.5, 3.5);
    ellipse("#f0e000", NULL, 33, 8.5, 3.5, 3.5);
    ellipse("#e040e0", NULL, 38, 8.5, 3.5, 3.5);
    ellipse("#2040e0", NULL, 33, 15.5, 4, 4);
    ellipse("#20b040", NULL, 39, 14, 3.5, 3.5);
    text_f(SERIF, WH, 22, 33.5, 35.5, "Tt");
    text_f(SERIF, "#000000", 22, 32.5, 34.5, "Tt");
}

static void i_apps(int st)                 /* application manager: tool box */
{
    static const double pen[] = { 27,19, 29.5,20, 38,7, 35.5,6 };
    static const double pent[] = { 35.5,6, 38,7, 39,3 };
    int y;
    (void)st;
    rect("#ececec", OL, 8, 5, 5, 15);
    for (y = 7; y < 19; y += 3)
        line(OL, 0, 8, y, 10, y);
    rect("#6c6c6c", OL, 15, 3, 10, 16);
    rect("#c0c0c0", NULL, 17, 5, 6, 3);
    rect("#a0a0a0", NULL, 17, 10, 2, 2); rect("#a0a0a0", NULL, 21, 10, 2, 2);
    rect("#a0a0a0", NULL, 17, 14, 2, 2); rect("#a0a0a0", NULL, 21, 14, 2, 2);
    poly("#ecd800", OL, 4, pen);
    poly("#e050c8", NULL, 3, pent);
    shadow_rect(4, 18, 37, 24, 3);
    rect("#b8b8b8", OL, 4, 18, 37, 24);
    bevel(5, 19, 35, 22, 1, "#e0e0e0", "#808080");
    rect(WH, OL, 14, 24, 17, 9);
    rect("#20d0f0", NULL, 16, 26, 13, 2);
    rect("#f0d000", NULL, 16, 28, 13, 2);
    rect("#202020", NULL, 16, 30, 13, 1.5);
}

static void i_help(int st)                 /* help: open book with an "i" sign */
{
    static const double cover[] = { 2,22, 24,25, 46,22, 46,41, 24,44, 2,41 };
    static const double left[]  = { 4,21, 23,24, 23,41, 4,38 };
    static const double right[] = { 25,24, 44,21, 44,38, 25,41 };
    int i;
    (void)st;
    shadow_poly(6, cover, 2.5);
    poly("#5c5c5c", OL, 6, cover);
    poly(WH, OL, 4, left);
    poly(WH, OL, 4, right);
    for (i = 0; i < 5; i++) {
        line("#808080", 0, 7, 26 + i * 3, 20, 28 + i * 3);
        line("#808080", 0, 28, 28 + i * 3, 41, 26 + i * 3);
    }
    line("#404040", 1.6, 24, 20, 24, 33);
    ellipse("#2a3cd0", OL, 13, 1, 22, 21);
    ellipse("#5468f0", NULL, 15, 3, 10, 8);
    ellipse("#2a3cd0", NULL, 16.5, 4.5, 15, 15);
    text_f(SERIFB, WH, 19, 24, 12, "i");
}

static void i_trash(int st)
{
    static const double paper[] = { 15,8, 18,2, 23,4, 27,0, 31,3, 33,8 };
    if (st)
        poly(WH, OL, 6, paper);
    shadow_rect(13, 9, 22, 34, 3);
    rect("#b2b2b2", OL, 13, 9, 22, 34);
    rect("#8e8e8e", NULL, 30, 10, 4, 32);
    line(WH, 0, 14, 10, 14, 41);
    rect("#d2d2d2", OL, 12, 6, 24, 5);
    rect("#1c1c1c", NULL, 20, 39, 7, 2);
}

static void i_lock(int st)
{
    int y;
    (void)st;
    lw(3.2);
    XSetForeground(D, G, C("#6a6a6a"));
    XDrawArc(D, DR, G, sc(15), sc(5), sc(33) - sc(15), sc(31) - sc(5), 0, 180 * 64);
    line("#6a6a6a", 3.2, 15, 18, 15, 23);
    line("#6a6a6a", 3.2, 33, 18, 33, 23);
    rect("#7a7a7a", OL, 10, 21, 28, 23);
    for (y = 25; y <= 40; y += 3)
        line("#c4c4c4", 0, 12, y, 36, y);
}

static void i_exit(int st)
{
    (void)st;
    rect("#c6c6c6", OL, 4, 11, 40, 26);
    bevel(5, 12, 38, 24, 1, WH, "#7c7c7c");
    text_f(SANS, "#101010", 15, 24, 24.5, "EXIT");
}

static void i_calc(int st)
{
    int r, c;
    (void)st;
    rect("#5a6470", K, 10, 3, 28, 42);
    rect("#bcdcaa", K, 14, 7, 20, 9);
    for (r = 0; r < 4; r++)
        for (c = 0; c < 3; c++)
            rect(c == 2 && r == 3 ? "#e08040" : "#e8e8e0", NULL,
                 14 + c * 7, 20 + r * 6, 5, 4);
}

static void i_web(int st)
{
    int x0 = sc(16), y0 = sc(4), x1 = sc(32), y1 = sc(44);
    (void)st;
    ellipse("#3a7ad2", K, 4, 4, 40, 40);
    ellipse("#44a844", NULL, 9, 12, 13, 10);
    ellipse("#44a844", NULL, 24, 24, 14, 13);
    lw(0);
    XSetForeground(D, G, C("#d8e6f6"));
    XDrawArc(D, DR, G, x0, y0, x1 - x0, y1 - y0, 0, 360 * 64);
    line("#d8e6f6", 1, 4, 24, 44, 24);
    line("#d8e6f6", 1, 24, 4, 24, 44);
}

static void i_fonts(int st)
{
    (void)st;
    rect("#fdfdfa", K, 5, 6, 38, 36);
    text("#203060", 24, 24, 24, "Aa");
}

static void i_load(int st)
{
    static const double h[] = { 8, 14, 10, 20, 16, 24, 12 };
    int i;
    (void)st;
    rect("#162416", K, 4, 7, 40, 34);
    for (i = 0; i < 7; i++)
        rect("#40d040", NULL, 7 + i * 5, 38 - h[i], 4, h[i]);
}

static void i_search(int st)
{
    (void)st;
    line("#6a4220", 6, 28, 28, 42, 42);
    ellipse("#c6e2f6", NULL, 6, 6, 25, 25);
    lw(3);
    XSetForeground(D, G, C("#404040"));
    XDrawArc(D, DR, G, sc(6), sc(6), sc(25), sc(25), 0, 360 * 64);
}

static void i_generic(int st)
{
    (void)st;
    rect("#7c7c7c", NULL, 6, 10, 40, 32);
    rect("#ececec", K, 4, 8, 40, 32);
    rect("#4060a0", K, 4, 8, 40, 7);
    rect("#c0c0c0", K, 38, 9, 5, 5);
}

static const struct { const char *name; void (*fn)(int); } builtin[] = {
    { "clock", i_clock }, { "calendar", i_calendar }, { "folder", i_folder },
    { "files", i_folder }, { "home", i_home }, { "editor", i_editor },
    { "terminal", i_terminal }, { "mail", i_mail }, { "printer", i_printer },
    { "style", i_style }, { "apps", i_apps }, { "help", i_help },
    { "trash", i_trash }, { "lock", i_lock }, { "exit", i_exit },
    { "calc", i_calc }, { "web", i_web }, { "fonts", i_fonts },
    { "load", i_load }, { "search", i_search }, { "generic", i_generic },
};
#define NBUILTIN (int)(sizeof builtin / sizeof builtin[0])

/* ---------------------------------------------------------------- api */

void icons_init(Display *dpy)
{
    D = dpy;
    CM = DefaultColormap(dpy, DefaultScreen(dpy));
}

void icons_show_seconds(Boolean on) { show_seconds = on; }

Boolean icon_is_builtin(const char *name)
{
    int i;
    for (i = 0; i < NBUILTIN; i++)
        if (!strcmp(builtin[i].name, name))
            return True;
    return False;
}

static void begin(Widget w, Pixmap pm, int size)
{
    Pixel bg;

    XtVaGetValues(w, XmNbackground, &bg, NULL);
    if (bg != BG || !SHD) {
        BG = bg;
        SHD = shade(bg, 0.72);
        HIL = shade(bg, 1.5);
        FACE = shade(bg, 0.85);
    }
    DR = pm;
    S = size;
    if (!G)
        G = XCreateGC(D, pm, 0, NULL);
    XSetForeground(D, G, bg);
    XFillRectangle(D, pm, G, 0, 0, size, size);
}

Pixmap icon_render(Widget w, const char *name, int size, int state, Pixmap reuse)
{
    Screen *scr = XtScreen(w);
    int depth = DefaultDepthOfScreen(scr), i;
    Pixmap pm = reuse ? reuse
                      : XCreatePixmap(D, RootWindowOfScreen(scr), size, size, depth);

    begin(w, pm, size);
    for (i = 0; i < NBUILTIN; i++) {
        if (!strcmp(builtin[i].name, name)) {
            builtin[i].fn(state);
            return pm;
        }
    }

    /* not builtin: try an image file through Motif's pixmap cache */
    {
        Pixel fg = BlackPixelOfScreen(scr);
        Pixmap img = XmGetPixmapByDepth(scr, (char *)name, fg, BG, depth);
        Window r;
        int x, y;
        unsigned int iw, ih, bw, dp;

        if (img != XmUNSPECIFIED_PIXMAP && img != None) {
            XGetGeometry(D, img, &r, &x, &y, &iw, &ih, &bw, &dp);
            XCopyArea(D, img, pm, G,
                      iw > (unsigned)size ? (iw - size) / 2 : 0,
                      ih > (unsigned)size ? (ih - size) / 2 : 0,
                      iw > (unsigned)size ? (unsigned)size : iw,
                      ih > (unsigned)size ? (unsigned)size : ih,
                      iw < (unsigned)size ? (size - iw) / 2 : 0,
                      ih < (unsigned)size ? (size - ih) / 2 : 0);
            XmDestroyPixmap(scr, img);
            return pm;
        }
        fprintf(stderr, "xcde: cannot load icon '%s'\n", name);
    }
    i_generic(state);
    return pm;
}

/* small glyphs for the panel handles */
Pixmap glyph_render(Widget w, int kind, int size)
{
    Screen *scr = XtScreen(w);
    Pixel top, bot;
    Pixmap pm = XCreatePixmap(D, RootWindowOfScreen(scr), size, size,
                              DefaultDepthOfScreen(scr));
    int c = size / 2;

    begin(w, pm, size);
    XtVaGetValues(w, XmNtopShadowColor, &top, XmNbottomShadowColor, &bot, NULL);
    XSetLineAttributes(D, G, 1, LineSolid, CapButt, JoinMiter);
    if (kind == 0) {                       /* window menu: raised bar */
        int x0 = 2, x1 = size - 3, y0 = c - 2, y1 = c + 1;
        XSetForeground(D, G, top);
        XDrawLine(D, pm, G, x0, y0, x1, y0);
        XDrawLine(D, pm, G, x0, y0, x0, y1);
        XSetForeground(D, G, bot);
        XDrawLine(D, pm, G, x0, y1, x1, y1);
        XDrawLine(D, pm, G, x1, y0, x1, y1);
    } else if (kind >= 2) {                /* hollow subpanel arrow, 2 up 3 down */
        XPoint t[4];
        int w = size - 1, h = size * 2 / 3, y0 = (size - h) / 2;
        if (kind == 2) {
            t[0].x = c;  t[0].y = y0;
            t[1].x = 0;  t[1].y = y0 + h;
            t[2].x = w;  t[2].y = y0 + h;
        } else {
            t[0].x = 0;  t[0].y = y0;
            t[1].x = w;  t[1].y = y0;
            t[2].x = c;  t[2].y = y0 + h;
        }
        t[3] = t[0];
        /* light on the upper/left edges, dark on the lower/right ones */
        XSetForeground(D, G, kind == 2 ? top : bot);
        XDrawLine(D, pm, G, t[0].x, t[0].y, t[1].x, t[1].y);
        XSetForeground(D, G, kind == 2 ? bot : top);
        XDrawLine(D, pm, G, t[1].x, t[1].y, t[2].x, t[2].y);
        XSetForeground(D, G, bot);
        XDrawLine(D, pm, G, t[2].x, t[2].y, t[3].x, t[3].y);
    } else {                               /* minimize: small raised square */
        int x0 = c - 2, x1 = c + 1;
        XSetForeground(D, G, top);
        XDrawLine(D, pm, G, x0, x0, x1, x0);
        XDrawLine(D, pm, G, x0, x0, x0, x1);
        XSetForeground(D, G, bot);
        XDrawLine(D, pm, G, x0, x1, x1, x1);
        XDrawLine(D, pm, G, x1, x0, x1, x1);
    }
    return pm;
}

/* text drawn CDE style: light letters with a dark drop shadow, on the
 * widget's background; used for the workspace buttons */
Pixmap label_render(Widget w, const char *fontname, const char *txt, int minw,
                    Pixel fg, Pixel shadow, Pixmap reuse)
{
    static XFontStruct *f;
    static char *loaded;
    Screen *scr = XtScreen(w);
    XCharStruct ov;
    int dir, a, d, n = (int)strlen(txt), tw, th, pw, ph;
    Pixel bg;
    Pixmap pm;

    if (!f || !loaded || strcmp(loaded, fontname)) {
        f = XLoadQueryFont(D, fontname);
        if (!f)
            f = XLoadQueryFont(D, "fixed");
        free(loaded);
        loaded = strdup(fontname);
    }
    XTextExtents(f, txt, n, &dir, &a, &d, &ov);
    tw = ov.width > 0 ? ov.width : 1;
    th = f->ascent + f->descent;
    pw = tw + 14 > minw ? tw + 14 : minw;
    ph = th + 1;
    if (reuse)
        XFreePixmap(D, reuse);
    pm = XCreatePixmap(D, RootWindowOfScreen(scr), pw, ph, DefaultDepthOfScreen(scr));
    XtVaGetValues(w, XmNbackground, &bg, NULL);
    if (!G)
        G = XCreateGC(D, pm, 0, NULL);
    XSetForeground(D, G, bg);
    XFillRectangle(D, pm, G, 0, 0, pw, ph);
    XSetFont(D, G, f->fid);
    XSetForeground(D, G, shadow);
    XDrawString(D, pm, G, 7, f->ascent + 1, txt, n);
    XSetForeground(D, G, fg);
    XDrawString(D, pm, G, 6, f->ascent, txt, n);
    return pm;
}

/* width a label would need, so all workspace buttons can share one size */
int label_width(const char *fontname, const char *txt)
{
    XFontStruct *f = XLoadQueryFont(D, fontname);
    int w;
    if (!f)
        return 8 * (int)strlen(txt);
    w = XTextWidth(f, txt, (int)strlen(txt));
    XFreeFont(D, f);
    return w;
}
