/*
 * xcde - a CDE / HP-VUE style front panel built on (Open)Motif only.
 */
#ifndef XCDE_H
#define XCDE_H

#include <Xm/Xm.h>

#define MAX_ITEMS     32
#define MAX_CONTROLS  32
#define MAX_WS        16

typedef struct {
    char *label;
    char *icon;
    char *command;
} Item;

typedef enum {
    CT_BUTTON, CT_CLOCK, CT_CALENDAR, CT_MAIL, CT_TRASH, CT_SWITCH
} CtlType;

typedef struct {
    CtlType type;
    char   *label;          /* tooltip                                   */
    char   *icon;           /* builtin icon name or path to .xpm/.xbm    */
    char   *command;        /* shell command or @builtin                 */
    char   *title;          /* subpanel title (defaults to label)        */
    int     nitems;
    Item    items[MAX_ITEMS];

    /* runtime */
    Widget  col, arrow, button, sub;
    Pixmap  pix[2];
    int     cur;
    long    state;
    Boolean sub_up;
} Control;

typedef struct {
    int     workspaces;             /* 0 = follow the window manager     */
    int     nwsnames;
    char   *wsname[MAX_WS];
    char   *wscolor[MAX_WS];
    Boolean ontop, seconds, confirmexit, sticky, skiptaskbar, dock, top;
    int     iconsize;
    char   *lock, *exitcmd, *color, *switchcolor, *font;
    char   *stripcolor, *handlecolor, *titlecolor, *wsfont;
    int     ncontrols;
    Control ctl[MAX_CONTROLS];
} Config;

extern Config cfg;

/* config.c */
int   config_load(const char *path);     /* returns 0 if builtin default used */

/* icons.c */
void   icons_init(Display *dpy);
void   icons_show_seconds(Boolean on);
Pixmap icon_render(Widget w, const char *name, int size, int state, Pixmap reuse);
Pixmap glyph_render(Widget w, int kind, int size);   /* 0 = menu, 1 = minimize */
Pixmap label_render(Widget w, const char *fontname, const char *txt, int minw,
                    Pixel fg, Pixel shadow, Pixmap reuse);
int    label_width(const char *fontname, const char *txt);
Boolean icon_is_builtin(const char *name);

/* ewmh.c */
extern Boolean ewmh_ok;
void   ewmh_init(Display *dpy);
int    ewmh_num_desktops(void);
int    ewmh_current_desktop(void);
int    ewmh_desktop_names(char **names, int max);
void   ewmh_set_desktop_names(char **names, int n);
void   ewmh_switch_desktop(int idx, Time t);
void   ewmh_set_num_desktops(int n);
void   ewmh_setup_panel(Window w, Boolean sticky, Boolean ontop,
                        Boolean skiptaskbar, Boolean dock);
void   ewmh_toggle_above(Window w);
Boolean ewmh_can_move(void);
void   ewmh_start_move(Window w, int xr, int yr, int button);
int    ewmh_desktop_atom(Atom a);   /* 1 current, 2 names, 3 number, 0 other */

#endif
