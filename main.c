/*
 * xcde - a CDE / HP-VUE style front panel, (Open)Motif only.
 *
 *   xcde [-config file] [standard Xt options]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include <locale.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <Xm/Xm.h>
#include <Xm/MwmUtil.h>
#include <Xm/Protocols.h>
#include <Xm/Form.h>
#include <Xm/Frame.h>
#include <Xm/RowColumn.h>
#include <Xm/PushB.h>
#include <Xm/ToggleB.h>
#include <Xm/ArrowB.h>
#include <Xm/Label.h>
#include <Xm/DrawingA.h>
#include <Xm/MessageB.h>
#include <Xm/SelectioB.h>
#include <Xm/Separator.h>
#include "xcde.h"

static XtAppContext app;
static Widget  toplevel;
static Display *dpy;
static Window  root;
static char  **saved_argv;
static Boolean on_top;

/* workspace switch */
static int     nws;
static Widget  ws_btn[MAX_WS];
static char   *ws_name[MAX_WS];
static Widget  ws_menu;
static Pixmap  ws_pix[MAX_WS];
static int     ws_minw;
static int     ws_menu_idx;

/* busy light */
static Widget  busy_da;
static int     busy_count;
static XtIntervalId busy_timer;

static Widget  panel_menu;

static void run_command(const char *cmd);

/* ------------------------------------------------------------ helpers */

/* like Xt's default language proc, but fall back to "C" silently when the
 * user's locale is not installed instead of warning on every start */
static String lang_proc(Display *d, String xnl, XtPointer cd)
{
    (void)d; (void)cd;
    if (!setlocale(LC_ALL, xnl) && !setlocale(LC_ALL, "C.UTF-8"))
        setlocale(LC_ALL, "C");
    if (!XSupportsLocale())
        setlocale(LC_ALL, "C");
    XSetLocaleModifiers("");
    return setlocale(LC_ALL, NULL);
}

static XmString xms(const char *s) { return XmStringCreateLocalized((char *)s); }

static void attach_after(Widget w, Widget prev)
{
    XtVaSetValues(w,
                  XmNtopAttachment, XmATTACH_FORM,
                  XmNbottomAttachment, XmATTACH_FORM,
                  XmNleftAttachment, prev ? XmATTACH_WIDGET : XmATTACH_FORM,
                  XmNleftWidget, prev,
                  NULL);
}

static Pixel color_of(Widget w, const char *name)
{
    XColor sc, ex;
    Colormap cm;

    XtVaGetValues(w, XmNcolormap, &cm, NULL);
    if (!name || !XAllocNamedColor(XtDisplay(w), cm, name, &sc, &ex))
        return WhitePixelOfScreen(XtScreen(w));
    return sc.pixel;
}

/* set background and matching Motif shadow colors on a widget */
static void set_colors(Widget w, Pixel bg)
{
    Pixel fg, top, bot, sel;
    Colormap cm;

    XtVaGetValues(w, XmNcolormap, &cm, NULL);
    XmGetColors(XtScreen(w), cm, bg, &fg, &top, &bot, &sel);
    XtVaSetValues(w, XmNbackground, bg, XmNforeground, fg,
                  XmNtopShadowColor, top, XmNbottomShadowColor, bot,
                  XmNselectColor, sel, XmNarmColor, sel, NULL);
}

/* ------------------------------------------------------------ busy light */

static void busy_draw(void)
{
    Window win;
    Dimension w, h;
    Pixel top, bot, bg;
    GC gc;
    const char *col;

    if (!busy_da || !(win = XtWindow(busy_da)))
        return;
    XtVaGetValues(busy_da, XmNwidth, &w, XmNheight, &h, XmNbackground, &bg,
                  XmNtopShadowColor, &top, XmNbottomShadowColor, &bot, NULL);
    gc = XCreateGC(dpy, win, 0, NULL);
    XSetForeground(dpy, gc, bg);
    XFillRectangle(dpy, win, gc, 0, 0, w, h);
    if (w > 8 && h > 4) {
        int x0 = 4, y0 = 2, x1 = w - 5, y1 = h - 3;
        col = busy_count > 0 ? ((busy_count & 1) ? "#ffff00" : "#a8a800") : "#8c8670";
        XSetForeground(dpy, gc, color_of(busy_da, col));
        XFillRectangle(dpy, win, gc, x0, y0, x1 - x0, y1 - y0);
        XSetForeground(dpy, gc, bot);
        XDrawLine(dpy, win, gc, x0 - 1, y0 - 1, x1, y0 - 1);
        XDrawLine(dpy, win, gc, x0 - 1, y0 - 1, x0 - 1, y1);
        XSetForeground(dpy, gc, top);
        XDrawLine(dpy, win, gc, x0 - 1, y1, x1, y1);
        XDrawLine(dpy, win, gc, x1, y0 - 1, x1, y1);
    }
    XFreeGC(dpy, gc);
}

static void busy_tick(XtPointer cd, XtIntervalId *id)
{
    (void)cd; (void)id;
    if (busy_count > 0)
        busy_count--;
    busy_draw();
    busy_timer = busy_count > 0 ? XtAppAddTimeOut(app, 220, busy_tick, NULL) : 0;
}

static void busy_start(void)
{
    busy_count = 14;
    busy_draw();
    if (!busy_timer)
        busy_timer = XtAppAddTimeOut(app, 220, busy_tick, NULL);
}

static void busy_expose(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    busy_draw();
}

/* ------------------------------------------------------------ launching */

static void launch(const char *cmd)
{
    pid_t p;

    if (!cmd || !*cmd)
        return;
    p = fork();
    if (p < 0) {
        perror("xcde: fork");
        return;
    }
    if (p == 0) {
        signal(SIGCHLD, SIG_DFL);
        setsid();
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    busy_start();
}

static void restart(void)
{
    XCloseDisplay(dpy);
    execv("/proc/self/exe", saved_argv);
    execvp(saved_argv[0], saved_argv);
    perror("xcde: restart");
    exit(1);
}

/* ------------------------------------------------------------ dialogs */

static void about(void)
{
    static Widget dlg;

    if (!dlg) {
        char buf[512];
        XmString s;
        const char *v = XmVERSION_STRING;

        if (!strncmp(v, "@(#)", 4))
            v += 4;
        snprintf(buf, sizeof buf,
                 "xcde - CDE style Front Panel\n\nBuilt with %s\n%s",
                 v, ewmh_ok ? "Window manager: EWMH compliant"
                            : "Window manager: no EWMH support (workspaces inactive)");
        dlg = XmCreateInformationDialog(toplevel, "aboutDialog", NULL, 0);
        s = XmStringCreateLtoR(buf, XmFONTLIST_DEFAULT_TAG);
        XtVaSetValues(dlg, XmNmessageString, s, NULL);
        XtVaSetValues(XtParent(dlg), XmNtitle, "About Front Panel", NULL);
        XmStringFree(s);
        XtUnmanageChild(XmMessageBoxGetChild(dlg, XmDIALOG_CANCEL_BUTTON));
        XtUnmanageChild(XmMessageBoxGetChild(dlg, XmDIALOG_HELP_BUTTON));
    }
    XtManageChild(dlg);
}

static void exit_ok(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    if (cfg.exitcmd && *cfg.exitcmd)
        launch(cfg.exitcmd);
    XFlush(dpy);
    exit(0);
}

static void do_exit(void)
{
    static Widget dlg;

    if (!cfg.confirmexit) {
        exit_ok(NULL, NULL, NULL);
        return;
    }
    if (!dlg) {
        XmString s = xms(cfg.exitcmd && *cfg.exitcmd ? "Exit the desktop session?"
                                                     : "Exit the Front Panel?");
        XmString ok = xms("Exit"), cancel = xms("Cancel");
        dlg = XmCreateQuestionDialog(toplevel, "exitDialog", NULL, 0);
        XtVaSetValues(dlg, XmNmessageString, s, XmNokLabelString, ok,
                      XmNcancelLabelString, cancel,
                      XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL, NULL);
        XtVaSetValues(XtParent(dlg), XmNtitle, "Exit", NULL);
        XmStringFree(s); XmStringFree(ok); XmStringFree(cancel);
        XtUnmanageChild(XmMessageBoxGetChild(dlg, XmDIALOG_HELP_BUTTON));
        XtAddCallback(dlg, XmNokCallback, exit_ok, NULL);
    }
    XtManageChild(dlg);
}

/* --- builtin month calendar --- */

static Widget cal_dlg;
static int    cal_year, cal_mon;

static void cal_refresh(void)
{
    static const char *mname[] = { "January", "February", "March", "April", "May",
        "June", "July", "August", "September", "October", "November", "December" };
    char buf[1024], hdr[64];
    struct tm tm;
    time_t now = time(NULL);
    struct tm *today = localtime(&now);
    int ty = today->tm_year, tmo = today->tm_mon, td = today->tm_mday;
    int first, ndays, d, col, n, pad;
    XmString s;

    memset(&tm, 0, sizeof tm);
    tm.tm_year = cal_year; tm.tm_mon = cal_mon; tm.tm_mday = 1; tm.tm_hour = 12;
    mktime(&tm);
    first = tm.tm_wday;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = cal_year; tm.tm_mon = cal_mon + 1; tm.tm_mday = 0; tm.tm_hour = 12;
    mktime(&tm);
    ndays = tm.tm_mday;

    snprintf(hdr, sizeof hdr, "%s %d", mname[cal_mon], cal_year + 1900);
    pad = (28 - (int)strlen(hdr)) / 2;
    n = snprintf(buf, sizeof buf, "%*s%s\n\n Sun Mon Tue Wed Thu Fri Sat\n", pad, "", hdr);
    for (col = 0; col < first; col++)
        n += snprintf(buf + n, sizeof buf - n, "    ");
    for (d = 1; d <= ndays; d++) {
        if (cal_year == ty && cal_mon == tmo && d == td)
            n += snprintf(buf + n, sizeof buf - n, "[%2d]", d);
        else
            n += snprintf(buf + n, sizeof buf - n, " %2d ", d);
        if (++col == 7 && d < ndays) {
            n += snprintf(buf + n, sizeof buf - n, "\n");
            col = 0;
        }
    }
    s = XmStringCreateLtoR(buf, XmFONTLIST_DEFAULT_TAG);
    XtVaSetValues(cal_dlg, XmNmessageString, s, NULL);
    XmStringFree(s);
}

static void cal_step(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cb;
    cal_mon += (int)(long)cd;
    if (cal_mon < 0)  { cal_mon = 11; cal_year--; }
    if (cal_mon > 11) { cal_mon = 0;  cal_year++; }
    cal_refresh();
}

static void cal_close(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    XtUnmanageChild(cal_dlg);
}

static void show_calendar(void)
{
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);

    if (!cal_dlg) {
        XmString p = xms("< Prev"), c = xms("Close"), n = xms("Next >");
        Arg a[2];
        XtSetArg(a[0], XmNautoUnmanage, False);
        cal_dlg = XmCreateMessageDialog(toplevel, "calDialog", a, 1);
        XtVaSetValues(cal_dlg, XmNokLabelString, p, XmNcancelLabelString, c,
                      XmNhelpLabelString, n,
                      XmNmessageAlignment, XmALIGNMENT_BEGINNING, NULL);
        XtVaSetValues(XtParent(cal_dlg), XmNtitle, "Calendar", NULL);
        XmStringFree(p); XmStringFree(c); XmStringFree(n);
        XtUnmanageChild(XmMessageBoxGetChild(cal_dlg, XmDIALOG_SYMBOL_LABEL));
        XtAddCallback(cal_dlg, XmNokCallback, cal_step, (XtPointer)-1L);
        XtAddCallback(cal_dlg, XmNhelpCallback, cal_step, (XtPointer)1L);
        XtAddCallback(cal_dlg, XmNcancelCallback, cal_close, NULL);
    }
    cal_year = tm->tm_year;
    cal_mon = tm->tm_mon;
    cal_refresh();
    XtManageChild(cal_dlg);
}

static void run_command(const char *cmd)
{
    if (!cmd || !*cmd)
        return;
    if (cmd[0] != '@') {
        launch(cmd);
        return;
    }
    cmd++;
    if      (!strcmp(cmd, "calendar")) show_calendar();
    else if (!strcmp(cmd, "about"))    about();
    else if (!strcmp(cmd, "restart"))  restart();
    else if (!strcmp(cmd, "quit"))     exit(0);
    else if (!strcmp(cmd, "lock"))     launch(cfg.lock);
    else if (!strcmp(cmd, "exit"))     do_exit();
    else fprintf(stderr, "xcde: unknown builtin '@%s'\n", cmd);
}

/* ------------------------------------------------------------ subpanels */

/* the hollow CDE subpanel arrow on a control: points down when 'down' */
static void set_arrow(Widget a, Boolean down)
{
    static Pixmap pix[2];
    int k = down ? 1 : 0;

    if (!pix[k])
        pix[k] = glyph_render(a, 2 + k, 12);
    XtVaSetValues(a, XmNlabelPixmap, pix[k], NULL);
}

/* True when the panel sits in the upper half of the screen (subpanels open downwards) */
static Boolean panel_high(void)
{
    Position x, y;
    Dimension h;

    if (!XtIsRealized(toplevel))
        return cfg.top;
    XtTranslateCoords(toplevel, 0, 0, &x, &y);
    XtVaGetValues(toplevel, XmNheight, &h, NULL);
    return y + (int)h / 2 < DisplayHeight(dpy, DefaultScreen(dpy)) / 2;
}

static void set_arrows(Boolean high)
{
    int i;

    for (i = 0; i < cfg.ncontrols; i++)
        if (cfg.ctl[i].arrow && !cfg.ctl[i].sub_up)
            set_arrow(cfg.ctl[i].arrow, high);
}

static void moved_event(Widget w, XtPointer cd, XEvent *ev, Boolean *cont)
{
    (void)w; (void)cd; (void)cont;
    if (ev->type == ConfigureNotify)
        set_arrows(panel_high());
}

static void sub_down(Control *c)
{
    if (!c->sub_up)
        return;
    XtPopdown(c->sub);
    c->sub_up = False;
    set_arrow(c->arrow, panel_high());
}

static void close_all_subs(void)
{
    int i;
    for (i = 0; i < cfg.ncontrols; i++)
        if (cfg.ctl[i].sub)
            sub_down(&cfg.ctl[i]);
}

static void item_cb(Widget w, XtPointer cd, XtPointer cb)
{
    Control *c;
    Item *it = (Item *)cd;
    (void)cb;
    XtVaGetValues(w, XmNuserData, &c, NULL);
    sub_down(c);
    run_command(it->command);
}

static void sub_close_cb(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cb;
    sub_down((Control *)cd);
}

static void build_sub(Control *c)
{
    Widget fr, rc, title, tl, cl;
    Pixel tbg = color_of(toplevel, cfg.titlecolor);
    int i, isz = cfg.iconsize * 3 / 5;

    c->sub = XtVaCreatePopupShell("subpanel", overrideShellWidgetClass, toplevel,
                                  XmNallowShellResize, True, NULL);
    fr = XtVaCreateManagedWidget("subFrame", xmFrameWidgetClass, c->sub,
                                 XmNshadowType, XmSHADOW_OUT, XmNshadowThickness, 2,
                                 NULL);
    rc = XtVaCreateManagedWidget("subItems", xmRowColumnWidgetClass, fr,
                                 XmNorientation, XmVERTICAL, XmNpacking, XmPACK_TIGHT,
                                 XmNspacing, 1, XmNmarginWidth, 2, XmNmarginHeight, 2,
                                 NULL);

    title = XtVaCreateManagedWidget("subTitle", xmFormWidgetClass, rc, NULL);
    set_colors(title, tbg);
    cl = XtVaCreateManagedWidget("subClose", xmArrowButtonWidgetClass, title,
                                 XmNarrowDirection, cfg.top ? XmARROW_UP : XmARROW_DOWN,
                                 XmNwidth, 18, XmNheight, 18, XmNshadowThickness, 1,
                                 XmNtopAttachment, XmATTACH_FORM, XmNtopOffset, 2,
                                 XmNbottomAttachment, XmATTACH_FORM, XmNbottomOffset, 2,
                                 XmNrightAttachment, XmATTACH_FORM, XmNrightOffset, 2,
                                 NULL);
    set_colors(cl, tbg);
    XtAddCallback(cl, XmNactivateCallback, sub_close_cb, c);
    {
        XmString s = xms(c->title);
        tl = XtVaCreateManagedWidget("subTitleLabel", xmLabelWidgetClass, title,
                                     XmNlabelString, s, XmNalignment, XmALIGNMENT_CENTER,
                                     XmNmarginHeight, 3,
                                     XmNtopAttachment, XmATTACH_FORM,
                                     XmNbottomAttachment, XmATTACH_FORM,
                                     XmNleftAttachment, XmATTACH_FORM,
                                     XmNrightAttachment, XmATTACH_WIDGET,
                                     XmNrightWidget, cl, NULL);
        XmStringFree(s);
        set_colors(tl, tbg);
        XtVaSetValues(tl, XmNforeground, WhitePixelOfScreen(XtScreen(tl)), NULL);
    }

    for (i = 0; i < c->nitems; i++) {
        Item *it = &c->items[i];
        XmString s = xms(it->label);
        Widget b = XtVaCreateManagedWidget("subItem", xmPushButtonWidgetClass, rc,
                                           XmNlabelString, s,
                                           XmNalignment, XmALIGNMENT_BEGINNING,
                                           XmNshadowThickness, 1,
                                           XmNmarginWidth, 6, XmNmarginHeight, 2,
                                           XmNuserData, c, NULL);
        Pixmap pm = icon_render(b, it->icon, isz, 0, None);
        XtVaSetValues(b, XmNlabelType, XmPIXMAP_AND_STRING, XmNlabelPixmap, pm, NULL);
        XmStringFree(s);
        XtAddCallback(b, XmNactivateCallback, item_cb, it);
    }
}

static void sub_up(Control *c)
{
    Dimension sw, sh, cw, ch;
    Position rx, ry;
    int x, y, scrw = DisplayWidth(dpy, DefaultScreen(dpy));
    int scrh = DisplayHeight(dpy, DefaultScreen(dpy));
    Boolean above;

    if (!c->sub)
        build_sub(c);
    XtRealizeWidget(c->sub);
    XtVaGetValues(c->sub, XmNwidth, &sw, XmNheight, &sh, NULL);
    XtVaGetValues(c->col, XmNwidth, &cw, XmNheight, &ch, NULL);
    if (sw < cw) {
        XtVaSetValues(c->sub, XmNwidth, cw, NULL);
        sw = cw;
    }
    XtTranslateCoords(c->col, 0, 0, &rx, &ry);

    x = rx + (int)cw / 2 - (int)sw / 2;
    if (x + (int)sw > scrw) x = scrw - sw;
    if (x < 0) x = 0;
    above = (ry >= (int)sh) && !(panel_high() && ry + (int)ch + (int)sh <= scrh);
    y = above ? ry - (int)sh : ry + (int)ch;
    {
        Widget cl = XtNameToWidget(c->sub, "*subClose");
        if (cl)
            XtVaSetValues(cl, XmNarrowDirection, above ? XmARROW_DOWN : XmARROW_UP, NULL);
    }

    XtVaSetValues(c->sub, XmNx, x, XmNy, y, NULL);
    XtPopup(c->sub, XtGrabNone);
    c->sub_up = True;
    set_arrow(c->arrow, above);
}

static void arrow_cb(Widget w, XtPointer cd, XtPointer cb)
{
    Control *c = (Control *)cd;
    (void)w; (void)cb;
    if (c->sub_up)
        sub_down(c);
    else
        sub_up(c);
}

/* ------------------------------------------------------------ controls */

static long control_state(Control *c)
{
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);

    switch (c->type) {
    case CT_CLOCK:
        return cfg.seconds ? (long)now : (long)(now / 60);
    case CT_CALENDAR:
        return tm->tm_year * 400L + tm->tm_yday;
    case CT_MAIL: {
        struct stat st;
        char path[512];
        const char *m = getenv("MAIL");
        if (!m) {
            const char *u = getenv("USER");
            snprintf(path, sizeof path, "/var/mail/%s", u ? u : "");
            m = path;
        }
        return stat(m, &st) == 0 && st.st_size > 0 && st.st_mtime > st.st_atime;
    }
    case CT_TRASH: {
        char path[512];
        DIR *d;
        struct dirent *e;
        long full = 0;
        snprintf(path, sizeof path, "%s/.local/share/Trash/files",
                 getenv("HOME") ? getenv("HOME") : "");
        if ((d = opendir(path))) {
            while ((e = readdir(d)))
                if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
                    full = 1;
                    break;
                }
            closedir(d);
        }
        return full;
    }
    default:
        return 0;
    }
}

static void control_refresh(Control *c, Boolean force)
{
    long st = control_state(c);
    int nx;

    if (!force && st == c->state)
        return;
    c->state = st;
    nx = !c->cur;
    c->pix[nx] = icon_render(c->button, c->icon, cfg.iconsize,
                             (c->type == CT_MAIL || c->type == CT_TRASH) ? (int)st : 0,
                             c->pix[nx]);
    c->cur = nx;
    XtVaSetValues(c->button, XmNlabelPixmap, c->pix[nx], NULL);
}

static void tick(XtPointer cd, XtIntervalId *id)
{
    static int n;
    int i;
    (void)cd; (void)id;

    n++;
    for (i = 0; i < cfg.ncontrols; i++) {
        Control *c = &cfg.ctl[i];
        if (c->type == CT_CLOCK || c->type == CT_CALENDAR ||
            ((c->type == CT_MAIL || c->type == CT_TRASH) && n % 5 == 0))
            control_refresh(c, False);
    }
    XtAppAddTimeOut(app, 1000, tick, NULL);
}

static void control_cb(Widget w, XtPointer cd, XtPointer cb)
{
    Control *c = (Control *)cd;
    (void)w; (void)cb;
    if (c->type == CT_CALENDAR && (!c->command || !*c->command))
        show_calendar();
    else
        run_command(c->command);
}

static Widget make_control(Widget parent, Widget prev, Control *c)
{
    Widget top;
    XmString tip = xms(c->label);
    int ah = 16;

    c->col = XtVaCreateManagedWidget("control", xmFormWidgetClass, parent, NULL);
    attach_after(c->col, prev);

    Pixel strip = color_of(toplevel, cfg.stripcolor);

    set_colors(c->col, color_of(toplevel, cfg.color));
    if (c->nitems > 0) {
        /* CDE draws a hollow arrow: interior in the strip colour */
        c->arrow = XtVaCreateManagedWidget("arrow", xmPushButtonWidgetClass, c->col,
                        XmNlabelType, XmPIXMAP, XmNrecomputeSize, False,
                        XmNheight, ah, XmNshadowThickness, 1,
                        XmNmarginHeight, 0, XmNmarginWidth, 0, XmNfillOnArm, False,
                        XmNtopAttachment, XmATTACH_FORM,
                        XmNleftAttachment, XmATTACH_FORM,
                        XmNrightAttachment, XmATTACH_FORM, NULL);
        set_colors(c->arrow, strip);
        set_arrow(c->arrow, cfg.top);
        XtAddCallback(c->arrow, XmNactivateCallback, arrow_cb, c);
        top = c->arrow;
    } else {
        top = XtVaCreateManagedWidget("noArrow", xmFrameWidgetClass, c->col,
                        XmNheight, ah, XmNshadowType, XmSHADOW_OUT, XmNshadowThickness, 1,
                        XmNtopAttachment, XmATTACH_FORM,
                        XmNleftAttachment, XmATTACH_FORM,
                        XmNrightAttachment, XmATTACH_FORM, NULL);
        set_colors(top, strip);
    }
    c->button = XtVaCreateManagedWidget("controlButton", xmPushButtonWidgetClass, c->col,
                        XmNlabelType, XmPIXMAP, XmNshadowThickness, 0,
                        XmNfillOnArm, False,
                        XmNmarginWidth, 7, XmNmarginHeight, 5,
                        XmNtoolTipString, tip,
                        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, top,
                        XmNbottomAttachment, XmATTACH_FORM,
                        XmNleftAttachment, XmATTACH_FORM,
                        XmNrightAttachment, XmATTACH_FORM, NULL);
    XmStringFree(tip);
    XtAddCallback(c->button, XmNactivateCallback, control_cb, c);
    c->cur = 1;
    control_refresh(c, True);
    return c->col;
}

/* ------------------------------------------------------------ workspaces */

static const char *default_ws_name(int i)
{
    static const char *n[] = { "One", "Two", "Three", "Four", "Five", "Six",
        "Seven", "Eight", "Nine", "Ten", "Eleven", "Twelve", "Thirteen",
        "Fourteen", "Fifteen", "Sixteen" };
    return n[i % MAX_WS];
}

static void ws_update(void)
{
    int cur = ewmh_current_desktop(), i;
    for (i = 0; i < nws; i++)
        XmToggleButtonSetState(ws_btn[i], i == cur, False);
}

static void ws_set_label(int i)
{
    Pixmap old = None;
    Pixel bg, sh;
    Colormap cm;
    Pixel fg, top, sel;
    int tw = label_width(cfg.wsfont, ws_name[i]) + 36;

    if (tw > ws_minw)            /* a longer name widens every button */
        ws_minw = tw;
    XtVaGetValues(ws_btn[i], XmNbackground, &bg, XmNcolormap, &cm,
                  XmNlabelPixmap, &old, NULL);
    XmGetColors(XtScreen(ws_btn[i]), cm, bg, &fg, &top, &sh, &sel);
    if (old == XmUNSPECIFIED_PIXMAP)
        old = None;
    ws_pix[i] = label_render(ws_btn[i], cfg.wsfont, ws_name[i], ws_minw - 4,
                             WhitePixelOfScreen(XtScreen(ws_btn[i])),
                             BlackPixelOfScreen(XtScreen(ws_btn[i])), None);
    XtVaSetValues(ws_btn[i], XmNlabelPixmap, ws_pix[i], NULL);
    if (old)
        XFreePixmap(dpy, old);
    (void)sh;
}

static void ws_names_changed(void)
{
    char *names[MAX_WS];
    int n = ewmh_desktop_names(names, MAX_WS), i;

    for (i = 0; i < n; i++) {
        if (i < nws && i >= cfg.nwsnames && *names[i] && strcmp(names[i], ws_name[i])) {
            free(ws_name[i]);
            ws_name[i] = strdup(names[i]);
            ws_set_label(i);
        }
        free(names[i]);
    }
}

static void ws_cb(Widget w, XtPointer cd, XtPointer cb)
{
    XmToggleButtonCallbackStruct *t = (XmToggleButtonCallbackStruct *)cb;
    int i = (int)(long)cd;
    Time tm = t->event ? t->event->xbutton.time : CurrentTime;
    (void)w;
    close_all_subs();
    ewmh_switch_desktop(i, tm);
    ws_update();      /* keep current one pressed until the WM confirms */
}

static void ws_rename_ok(Widget w, XtPointer cd, XtPointer cb)
{
    XmSelectionBoxCallbackStruct *s = (XmSelectionBoxCallbackStruct *)cb;
    char *txt = NULL;
    char *names[MAX_WS];
    int n, i, total;
    (void)w; (void)cd;

    if (!XmStringGetLtoR(s->value, XmFONTLIST_DEFAULT_TAG, &txt) || !txt || !*txt)
        return;
    free(ws_name[ws_menu_idx]);
    ws_name[ws_menu_idx] = strdup(txt);
    XtFree(txt);
    ws_set_label(ws_menu_idx);

    if (ewmh_ok) {           /* publish all names so the WM/pagers see them */
        n = ewmh_desktop_names(names, MAX_WS);
        total = n > nws ? n : nws;
        for (i = 0; i < total; i++) {
            if (i < nws) {
                if (i < n) free(names[i]);
                names[i] = strdup(ws_name[i]);
            }
        }
        ewmh_set_desktop_names(names, total);
        for (i = 0; i < total; i++)
            free(names[i]);
    }
}

static void ws_rename(Widget w, XtPointer cd, XtPointer cb)
{
    static Widget dlg;
    XmString s;
    (void)w; (void)cd; (void)cb;

    if (!dlg) {
        XmString l = xms("Workspace name:");
        dlg = XmCreatePromptDialog(toplevel, "renameDialog", NULL, 0);
        XtVaSetValues(dlg, XmNselectionLabelString, l, NULL);
        XtVaSetValues(XtParent(dlg), XmNtitle, "Rename Workspace", NULL);
        XmStringFree(l);
        XtUnmanageChild(XmSelectionBoxGetChild(dlg, XmDIALOG_HELP_BUTTON));
        XtAddCallback(dlg, XmNokCallback, ws_rename_ok, NULL);
    }
    s = xms(ws_name[ws_menu_idx]);
    XtVaSetValues(dlg, XmNtextString, s, NULL);
    XmStringFree(s);
    XtManageChild(dlg);
}

static void ws_go(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    ewmh_switch_desktop(ws_menu_idx, CurrentTime);
}

static void ws_press(Widget w, XtPointer cd, XEvent *ev, Boolean *cont)
{
    (void)w; (void)cont;
    /* post on release: a menu posted on press is unposted by the release */
    if (ev->type != ButtonRelease || ev->xbutton.button != Button3)
        return;
    ws_menu_idx = (int)(long)cd;
    XmMenuPosition(ws_menu, &ev->xbutton);
    XtManageChild(ws_menu);
}

static Widget small_button(Widget parent, const char *name, const char *icon,
                           const char *tipstr, XtCallbackProc cb, XtPointer cd)
{
    XmString tip = xms(tipstr);
    Widget b = XtVaCreateManagedWidget(name, xmPushButtonWidgetClass, parent,
                                       XmNlabelType, XmPIXMAP, XmNshadowThickness, 0,
                                       XmNfillOnArm, False,
                                       XmNmarginWidth, 3, XmNmarginHeight, 1,
                                       XmNtoolTipString, tip, NULL);
    XmStringFree(tip);
    XtVaSetValues(b, XmNlabelPixmap,
                  icon_render(b, icon, cfg.iconsize * 3 / 5, 0, None), NULL);
    XtAddCallback(b, XmNactivateCallback, cb, cd);
    return b;
}

static void lock_cb(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    launch(cfg.lock);
}

static void exit_cb(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    do_exit();
}

static Widget make_switch(Widget parent, Widget prev)
{
    Widget fr, form, left, right, grid, lock, ex, b;
    Pixel sbg = color_of(toplevel, cfg.switchcolor);
    char *wmnames[MAX_WS];
    int wmn = ewmh_num_desktops(), nwm, i, rows;

    fr = XtVaCreateManagedWidget("switchArea", xmFrameWidgetClass, parent,
                                 XmNshadowType, XmSHADOW_ETCHED_IN, XmNshadowThickness, 2,
                                 XmNmarginWidth, 0, XmNmarginHeight, 0, NULL);
    attach_after(fr, prev);
    set_colors(fr, sbg);
    form = XtVaCreateManagedWidget("switchForm", xmFormWidgetClass, fr, NULL);
    set_colors(form, sbg);

    /* left: lock + busy light */
    left = XtVaCreateManagedWidget("switchLeft", xmFormWidgetClass, form,
                                   XmNtopAttachment, XmATTACH_FORM,
                                   XmNbottomAttachment, XmATTACH_FORM,
                                   XmNleftAttachment, XmATTACH_FORM,
                                   XmNleftOffset, 3, NULL);
    set_colors(left, sbg);
    lock = small_button(left, "lock", "lock", "Lock Screen", lock_cb, NULL);
    XtVaSetValues(lock, XmNtopAttachment, XmATTACH_FORM, XmNtopOffset, 4,
                  XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
                  NULL);

    /* right: busy light above the exit button */
    right = XtVaCreateManagedWidget("switchRight", xmFormWidgetClass, form,
                                    XmNtopAttachment, XmATTACH_FORM,
                                    XmNbottomAttachment, XmATTACH_FORM,
                                    XmNrightAttachment, XmATTACH_FORM,
                                    XmNrightOffset, 3, NULL);
    set_colors(right, sbg);
    busy_da = XtVaCreateManagedWidget("busyLight", xmDrawingAreaWidgetClass, right,
                                      XmNheight, 10, XmNwidth, 30,
                                      XmNmarginWidth, 0, XmNmarginHeight, 0,
                                      XmNtopAttachment, XmATTACH_FORM, XmNtopOffset, 8,
                                      XmNleftAttachment, XmATTACH_FORM,
                                      XmNrightAttachment, XmATTACH_FORM, NULL);
    set_colors(busy_da, sbg);
    XtAddCallback(busy_da, XmNexposeCallback, busy_expose, NULL);
    ex = small_button(right, "exit", "exit", "Exit", exit_cb, NULL);
    XtVaSetValues(ex, XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, busy_da,
                  XmNtopOffset, 6,
                  XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
                  NULL);

    /* centre: workspace buttons */
    nws = cfg.workspaces > 0 ? cfg.workspaces : (wmn > 0 ? wmn : 4);
    if (nws > MAX_WS) nws = MAX_WS;
    if (cfg.workspaces > 0 && wmn > 0 && wmn < nws)
        ewmh_set_num_desktops(nws);
    nwm = ewmh_desktop_names(wmnames, MAX_WS);
    rows = nws >= 2 ? 2 : 1;

    grid = XtVaCreateManagedWidget("workspaces", xmRowColumnWidgetClass, form,
                                   XmNorientation, XmHORIZONTAL,
                                   XmNpacking, XmPACK_COLUMN, XmNnumColumns, rows,
                                   XmNspacing, 6, XmNmarginWidth, 8, XmNmarginHeight, 5,
                                   XmNtopAttachment, XmATTACH_FORM,
                                   XmNbottomAttachment, XmATTACH_FORM,
                                   XmNleftAttachment, XmATTACH_WIDGET, XmNleftWidget, left,
                                   XmNrightAttachment, XmATTACH_WIDGET, XmNrightWidget, right,
                                   NULL);
    set_colors(grid, sbg);

    {
        /* CDE "Default" palette workspace colours */
        static const char *defcol[] = { "#8b9cb0", "#c6b2a8", "#4992a7", "#b7878d",
                                        "#8fa58a", "#a99a76", "#958aa8", "#6f8fa0" };
        ws_minw = 0;
        for (i = 0; i < nws; i++) {
            const char *nm = i < cfg.nwsnames ? cfg.wsname[i]
                           : (i < nwm && *wmnames[i]) ? wmnames[i] : default_ws_name(i);
            int tw = label_width(cfg.wsfont, nm);
            if (tw > ws_minw) ws_minw = tw;
        }
        ws_minw += 36;
        if (ws_minw < 96) ws_minw = 96;
        for (i = 0; i < nws; i++) {
            const char *col = (i < cfg.nwsnames && cfg.wscolor[i]) ? cfg.wscolor[i]
                                                                   : defcol[i % 8];
            if (i < cfg.nwsnames)
                ws_name[i] = strdup(cfg.wsname[i]);
            else if (i < nwm && *wmnames[i])
                ws_name[i] = strdup(wmnames[i]);
            else
                ws_name[i] = strdup(default_ws_name(i));

            b = XtVaCreateManagedWidget("workspaceButton", xmToggleButtonWidgetClass, grid,
                                        XmNindicatorOn, XmINDICATOR_NONE,
                                        XmNlabelType, XmPIXMAP,
                                        XmNshadowThickness, 2, XmNfillOnSelect, False,
                                        XmNalignment, XmALIGNMENT_CENTER,
                                        XmNmarginWidth, 2, XmNmarginHeight, 3, NULL);
            set_colors(b, color_of(b, col));
            {   /* pressed-in look only, the colour stays */
                Pixel bg;
                XtVaGetValues(b, XmNbackground, &bg, NULL);
                XtVaSetValues(b, XmNselectColor, bg, NULL);
            }
            ws_btn[i] = b;
            ws_set_label(i);
            XtAddCallback(b, XmNvalueChangedCallback, ws_cb, (XtPointer)(long)i);
            XtAddEventHandler(b, ButtonReleaseMask, False, ws_press, (XtPointer)(long)i);
        }
    }
    for (i = 0; i < nwm; i++)
        free(wmnames[i]);

    {
        Arg a[1];
        XtSetArg(a[0], XmNpopupEnabled, XmPOPUP_DISABLED);
        ws_menu = XmCreatePopupMenu(grid, "wsMenu", a, 1);
    }
    {
        XmString s = xms("Go to Workspace");
        b = XtVaCreateManagedWidget("go", xmPushButtonWidgetClass, ws_menu,
                                    XmNlabelString, s, NULL);
        XmStringFree(s);
        XtAddCallback(b, XmNactivateCallback, ws_go, NULL);
        s = xms("Rename Workspace...");
        b = XtVaCreateManagedWidget("rename", xmPushButtonWidgetClass, ws_menu,
                                    XmNlabelString, s, NULL);
        XmStringFree(s);
        XtAddCallback(b, XmNactivateCallback, ws_rename, NULL);
    }
    ws_update();
    return fr;
}

/* ------------------------------------------------------------ handles */

static Boolean dragging;
static int drag_x, drag_y, drag_sx, drag_sy;

static void grip_expose(Widget w, XtPointer cd, XtPointer cb)
{
    Dimension wd, ht;
    Pixel top, bot;
    GC gc;
    int x, y;
    Window win = XtWindow(w);
    (void)cd; (void)cb;

    XtVaGetValues(w, XmNwidth, &wd, XmNheight, &ht,
                  XmNtopShadowColor, &top, XmNbottomShadowColor, &bot, NULL);
    gc = XCreateGC(dpy, win, 0, NULL);
    (void)x;
    /* CDE grip: a frame with tightly spaced horizontal grooves */
    XSetForeground(dpy, gc, top);
    XDrawLine(dpy, win, gc, 0, 0, wd - 1, 0);
    XDrawLine(dpy, win, gc, 0, 0, 0, ht - 1);
    XSetForeground(dpy, gc, bot);
    XDrawLine(dpy, win, gc, wd - 1, 0, wd - 1, ht - 1);
    XDrawLine(dpy, win, gc, 0, ht - 1, wd - 1, ht - 1);
    for (y = 4; y < (int)ht - 4; y += 3) {
        XSetForeground(dpy, gc, bot);
        XDrawLine(dpy, win, gc, 4, y, wd - 5, y);
        XSetForeground(dpy, gc, top);
        XDrawLine(dpy, win, gc, 4, y + 1, wd - 5, y + 1);
    }
    XFreeGC(dpy, gc);
}

static void grip_event(Widget w, XtPointer cd, XEvent *ev, Boolean *cont)
{
    (void)w; (void)cd; (void)cont;

    switch (ev->type) {
    case ButtonPress:
        if (ev->xbutton.button != Button1)
            return;
        close_all_subs();
        if (ewmh_can_move()) {
            ewmh_start_move(XtWindow(toplevel), ev->xbutton.x_root,
                            ev->xbutton.y_root, 1);
            return;
        }
        {
            Position sx, sy;
            XtTranslateCoords(toplevel, 0, 0, &sx, &sy);
            drag_sx = sx; drag_sy = sy;
        }
        drag_x = ev->xbutton.x_root;
        drag_y = ev->xbutton.y_root;
        dragging = True;
        break;
    case MotionNotify:
        if (dragging)
            XtVaSetValues(toplevel,
                          XmNx, drag_sx + ev->xmotion.x_root - drag_x,
                          XmNy, drag_sy + ev->xmotion.y_root - drag_y, NULL);
        break;
    case ButtonRelease:
        if (ev->xbutton.button == Button3) {
            XmMenuPosition(panel_menu, &ev->xbutton);
            XtManageChild(panel_menu);
            return;
        }
        dragging = False;
        break;
    }
}

static void menu_btn_cb(Widget w, XtPointer cd, XtPointer cb)
{
    XmPushButtonCallbackStruct *p = (XmPushButtonCallbackStruct *)cb;
    Position rx, ry;
    Dimension h;
    (void)cd;

    XtTranslateCoords(w, 0, 0, &rx, &ry);
    XtVaGetValues(w, XmNheight, &h, NULL);
    if (p->event && (p->event->type == ButtonPress || p->event->type == ButtonRelease)) {
        XButtonEvent be = p->event->xbutton;
        be.x_root = rx;
        be.y_root = ry + h;
        XmMenuPosition(panel_menu, &be);
    } else {
        XtVaSetValues(panel_menu, XmNx, rx, XmNy, ry + h, NULL);
    }
    XtManageChild(panel_menu);
}

static void minimize_cb(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    close_all_subs();
    XIconifyWindow(dpy, XtWindow(toplevel), DefaultScreen(dpy));
}

static Widget make_handle(Widget parent, Widget prev, int right)
{
    Widget f, b, g;
    XmString tip = xms(right ? "Minimize Front Panel" : "Front Panel Menu");

    f = XtVaCreateManagedWidget("handle", xmFormWidgetClass, parent, NULL);
    attach_after(f, prev);
    set_colors(f, color_of(toplevel, cfg.handlecolor));
    b = XtVaCreateManagedWidget("handleButton", xmPushButtonWidgetClass, f,
                                XmNlabelType, XmPIXMAP, XmNshadowThickness, 1,
                                XmNmarginWidth, 2, XmNmarginHeight, 0, XmNheight, 16,
                                XmNtoolTipString, tip,
                                XmNtopAttachment, XmATTACH_FORM,
                                XmNleftAttachment, XmATTACH_FORM,
                                XmNrightAttachment, XmATTACH_FORM, NULL);
    XmStringFree(tip);
    set_colors(b, color_of(toplevel, cfg.stripcolor));
    XtVaSetValues(b, XmNlabelPixmap, glyph_render(b, right, 14), NULL);
    XtAddCallback(b, XmNactivateCallback, right ? minimize_cb : menu_btn_cb, NULL);

    g = XtVaCreateManagedWidget("grip", xmDrawingAreaWidgetClass, f,
                                XmNwidth, 20, XmNmarginWidth, 0, XmNmarginHeight, 0,
                                XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, b,
                                XmNbottomAttachment, XmATTACH_FORM,
                                XmNleftAttachment, XmATTACH_FORM,
                                XmNrightAttachment, XmATTACH_FORM, NULL);
    set_colors(g, color_of(toplevel, cfg.handlecolor));
    XtAddCallback(g, XmNexposeCallback, grip_expose, NULL);
    XtAddEventHandler(g, ButtonPressMask | ButtonReleaseMask | Button1MotionMask,
                      False, grip_event, NULL);
    return f;
}

/* ------------------------------------------------------------ panel menu */

static void place_panel(Boolean top)
{
    Dimension w, h;
    int sw = DisplayWidth(dpy, DefaultScreen(dpy));
    int sh = DisplayHeight(dpy, DefaultScreen(dpy));

    XtVaGetValues(toplevel, XmNwidth, &w, XmNheight, &h, NULL);
    cfg.top = top;
    XtVaSetValues(toplevel, XmNx, (sw - (int)w) / 2, XmNy, top ? 0 : sh - (int)h, NULL);
    set_arrows(top);
}

static void pmenu_cb(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cb;
    close_all_subs();
    switch ((int)(long)cd) {
    case 0: minimize_cb(NULL, NULL, NULL); break;
    case 1: XRaiseWindow(dpy, XtWindow(toplevel)); break;
    case 2: XLowerWindow(dpy, XtWindow(toplevel)); break;
    case 3: ewmh_toggle_above(XtWindow(toplevel)); on_top = !on_top; break;
    case 4: place_panel(True); break;
    case 5: place_panel(False); break;
    case 6: restart(); break;
    case 7: about(); break;
    case 8: exit(0); break;
    }
}

static void make_panel_menu(Widget parent)
{
    static const char *lbl[] = { "Minimize", "Raise", "Lower", "Toggle Always on Top",
        "Move to Top of Screen", "Move to Bottom of Screen", "Reload Configuration",
        "About Front Panel...", "Quit Front Panel" };
    int i;

    {
        Arg a[1];
        XtSetArg(a[0], XmNpopupEnabled, XmPOPUP_DISABLED);
        panel_menu = XmCreatePopupMenu(parent, "panelMenu", a, 1);
    }
    for (i = 0; i < 9; i++) {
        XmString s = xms(lbl[i]);
        Widget b;
        if (i == 4 || i == 6 || i == 8)
            XtVaCreateManagedWidget("sep", xmSeparatorWidgetClass, panel_menu, NULL);
        b = XtVaCreateManagedWidget("item", xmPushButtonWidgetClass, panel_menu,
                                    XmNlabelString, s, NULL);
        XmStringFree(s);
        XtAddCallback(b, XmNactivateCallback, pmenu_cb, (XtPointer)(long)i);
    }
}

/* ------------------------------------------------------------ main */

static void quit_cb(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    exit(0);
}

static void usage(void)
{
    fprintf(stderr,
            "usage: xcde [-config file] [Xt options]\n"
            "  -config file   configuration file (default $XCDERC or ~/.xcderc)\n"
            "  -dump          print the builtin default configuration\n");
}

extern const char *xcde_default_rc(void);

int main(int argc, char **argv)
{
    static char res[8][512];
    String fallback[24];
    const char *cfgpath = NULL;
    struct sigaction sa;
    Widget frame, form, prev;
    XWindowAttributes wa;
    char *geom = NULL;
    int i, nf = 0;

    saved_argv = calloc(argc + 1, sizeof(char *));
    for (i = 0; i < argc; i++) {
        saved_argv[i] = argv[i];
        if (!strcmp(argv[i], "-config") && i + 1 < argc)
            cfgpath = argv[i + 1];
        else if (!strcmp(argv[i], "-help") || !strcmp(argv[i], "--help")) {
            usage();
            return 0;
        } else if (!strcmp(argv[i], "-dump")) {
            fputs(xcde_default_rc(), stdout);
            return 0;
        }
    }
    config_load(cfgpath);

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = SIG_IGN;
    sa.sa_flags = SA_NOCLDWAIT;
    sigaction(SIGCHLD, &sa, NULL);

    snprintf(res[0], sizeof res[0], "*background: %s", cfg.color);
    snprintf(res[1], sizeof res[1], "*fontList: %s", cfg.font);
    fallback[nf++] = res[0];
    fallback[nf++] = res[1];
    fallback[nf++] = "*foreground: black";
    fallback[nf++] = "*highlightThickness: 0";
    fallback[nf++] = "*toolTipEnable: True";
    fallback[nf++] = "*toolTipPostDelay: 700";
    fallback[nf++] = "*TipShell*background: #ffffe8";
    fallback[nf++] = "*TipShell*fontList: -adobe-new century schoolbook-medium-r-normal--11-*-*-*-p-*-iso8859-1";
    fallback[nf++] = "*calDialog*Message.fontList: -misc-fixed-medium-r-normal--14-*-*-*-*-*-iso8859-1";
    fallback[nf++] = "*XmText*background: #e8e8e8";
    fallback[nf++] = "*XmTextField*background: #e8e8e8";
    fallback[nf++] = NULL;

    XtSetLanguageProc(NULL, lang_proc, NULL);
    toplevel = XtVaOpenApplication(&app, "XCde", NULL, 0, &argc, argv, fallback,
                                   applicationShellWidgetClass,
                                   XmNtitle, "Front Panel",
                                   XmNiconName, "Front Panel",
                                   XmNallowShellResize, True,
                                   XmNmwmDecorations, 0,
                                   XmNdeleteResponse, XmDO_NOTHING,
                                   NULL);
    dpy = XtDisplay(toplevel);
    root = DefaultRootWindow(dpy);
    fcntl(ConnectionNumber(dpy), F_SETFD, FD_CLOEXEC);

    icons_init(dpy);
    icons_show_seconds(cfg.seconds);
    ewmh_init(dpy);
    on_top = cfg.ontop;

    XmAddWMProtocolCallback(toplevel, XmInternAtom(dpy, "WM_DELETE_WINDOW", False),
                            quit_cb, NULL);

    frame = XtVaCreateManagedWidget("panelFrame", xmFrameWidgetClass, toplevel,
                                    XmNshadowType, XmSHADOW_OUT, XmNshadowThickness, 2,
                                    XmNmarginWidth, 0, XmNmarginHeight, 0, NULL);
    form = XtVaCreateManagedWidget("panel", xmFormWidgetClass, frame, NULL);
    make_panel_menu(form);

    prev = make_handle(form, NULL, 0);
    for (i = 0; i < cfg.ncontrols; i++) {
        if (cfg.ctl[i].type == CT_SWITCH)
            prev = make_switch(form, prev);
        else
            prev = make_control(form, prev, &cfg.ctl[i]);
    }
    prev = make_handle(form, prev, 1);

    /* realize unmapped, set EWMH hints and position, then map */
    XtVaGetValues(toplevel, XmNgeometry, &geom, NULL);
    XtSetMappedWhenManaged(toplevel, False);
    XtRealizeWidget(toplevel);
    XtAddEventHandler(toplevel, StructureNotifyMask, False, moved_event, NULL);
    ewmh_setup_panel(XtWindow(toplevel), cfg.sticky, cfg.ontop,
                     cfg.skiptaskbar, cfg.dock);
    if (!geom) {
        XSizeHints *h = XAllocSizeHints();
        long supplied;
        Dimension w, ht;
        int sw = DisplayWidth(dpy, DefaultScreen(dpy));
        int sh = DisplayHeight(dpy, DefaultScreen(dpy));

        XtVaGetValues(toplevel, XmNwidth, &w, XmNheight, &ht, NULL);
        XtVaSetValues(toplevel, XmNx, (sw - (int)w) / 2,
                      XmNy, cfg.top ? 0 : sh - (int)ht, NULL);
        XGetWMNormalHints(dpy, XtWindow(toplevel), h, &supplied);
        h->flags |= USPosition | PPosition;
        h->x = (sw - (int)w) / 2;
        h->y = cfg.top ? 0 : sh - (int)ht;
        XSetWMNormalHints(dpy, XtWindow(toplevel), h);
        XFree(h);
    }
    XtMapWidget(toplevel);

    /* watch the root window for workspace changes */
    XGetWindowAttributes(dpy, root, &wa);
    XSelectInput(dpy, root, wa.your_event_mask | PropertyChangeMask);

    XtAppAddTimeOut(app, 1000, tick, NULL);

    for (;;) {
        XEvent ev;
        XtAppNextEvent(app, &ev);
        if (ev.type == PropertyNotify && ev.xproperty.window == root && nws > 0) {
            switch (ewmh_desktop_atom(ev.xproperty.atom)) {
            case 1: ws_update(); break;
            case 2: ws_names_changed(); break;
            }
        }
        XtDispatchEvent(&ev);
    }
    return 0;
}
