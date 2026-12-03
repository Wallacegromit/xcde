/*
 * config.c - parse ~/.xcderc (or the builtin default configuration).
 *
 * Line oriented syntax, '#' starts a comment:
 *
 *   panel     key=value ...
 *   workspace "Name" [color=#rrggbb]
 *   control   <button|clock|calendar|mail|trash> label=.. icon=.. command=.. title=..
 *   item      label=.. icon=.. command=..      (adds to the previous control's subpanel)
 *   switch                                     (places the workspace switch)
 *
 * Values may be double-quoted; inside quotes \" and \\ are escapes.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "xcde.h"
#include "default_rc.h"

Config cfg;

typedef struct {
    char key[64];
    char val[1024];
    int  hasval;
} Tok;

static const char *read_word(const char *p, char *out, size_t sz, int stop_eq)
{
    size_t i = 0;

    if (*p == '"') {
        p++;
        while (*p && *p != '"') {
            if (*p == '\\' && p[1])
                p++;
            if (i + 1 < sz)
                out[i++] = *p;
            p++;
        }
        if (*p == '"')
            p++;
    } else {
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r' &&
               !(stop_eq && *p == '=')) {
            if (i + 1 < sz)
                out[i++] = *p;
            p++;
        }
    }
    out[i] = '\0';
    return p;
}

static int tokenize(const char *p, Tok *t, int max)
{
    int n = 0;

    while (n < max) {
        while (*p == ' ' || *p == '\t' || *p == '\r')
            p++;
        if (!*p || *p == '#' || *p == '\n')
            break;
        t[n].key[0] = t[n].val[0] = '\0';
        t[n].hasval = 0;
        p = read_word(p, t[n].key, sizeof t[n].key, 1);
        if (*p == '=') {
            p = read_word(p + 1, t[n].val, sizeof t[n].val, 0);
            t[n].hasval = 1;
        }
        n++;
    }
    return n;
}

static Boolean truth(const char *s)
{
    return !strcasecmp(s, "true") || !strcasecmp(s, "yes") ||
           !strcasecmp(s, "on") || !strcmp(s, "1");
}

static char *dup(const char *s) { return strdup(s ? s : ""); }

static void panel_attr(const char *k, const char *v, int lineno)
{
    if      (!strcmp(k, "workspaces"))  cfg.workspaces = strcmp(v, "auto") ? atoi(v) : 0;
    else if (!strcmp(k, "ontop"))       cfg.ontop = truth(v);
    else if (!strcmp(k, "seconds"))     cfg.seconds = truth(v);
    else if (!strcmp(k, "confirmexit")) cfg.confirmexit = truth(v);
    else if (!strcmp(k, "sticky"))      cfg.sticky = truth(v);
    else if (!strcmp(k, "skiptaskbar")) cfg.skiptaskbar = truth(v);
    else if (!strcmp(k, "dock"))        cfg.dock = truth(v);
    else if (!strcmp(k, "position"))    cfg.top = !strcmp(v, "top");
    else if (!strcmp(k, "iconsize"))    cfg.iconsize = atoi(v);
    else if (!strcmp(k, "lock"))        { free(cfg.lock); cfg.lock = dup(v); }
    else if (!strcmp(k, "exit"))        { free(cfg.exitcmd); cfg.exitcmd = dup(v); }
    else if (!strcmp(k, "color"))       { free(cfg.color); cfg.color = dup(v); }
    else if (!strcmp(k, "switchcolor")) { free(cfg.switchcolor); cfg.switchcolor = dup(v); }
    else if (!strcmp(k, "font"))        { free(cfg.font); cfg.font = dup(v); }
    else if (!strcmp(k, "wsfont"))      { free(cfg.wsfont); cfg.wsfont = dup(v); }
    else if (!strcmp(k, "stripcolor"))  { free(cfg.stripcolor); cfg.stripcolor = dup(v); }
    else if (!strcmp(k, "handlecolor")) { free(cfg.handlecolor); cfg.handlecolor = dup(v); }
    else if (!strcmp(k, "titlecolor"))  { free(cfg.titlecolor); cfg.titlecolor = dup(v); }
    else fprintf(stderr, "xcde: line %d: unknown panel attribute '%s'\n", lineno, k);
}

static void parse_line(const char *line, int lineno)
{
    Tok t[24];
    int n = tokenize(line, t, 24), i;
    Control *c;

    if (n == 0)
        return;

    if (!strcmp(t[0].key, "panel")) {
        for (i = 1; i < n; i++)
            panel_attr(t[i].key, t[i].val, lineno);

    } else if (!strcmp(t[0].key, "workspace")) {
        if (cfg.nwsnames >= MAX_WS || n < 2)
            return;
        cfg.wsname[cfg.nwsnames] = dup(t[1].key);
        cfg.wscolor[cfg.nwsnames] = NULL;
        for (i = 2; i < n; i++)
            if (!strcmp(t[i].key, "color"))
                cfg.wscolor[cfg.nwsnames] = dup(t[i].val);
        cfg.nwsnames++;

    } else if (!strcmp(t[0].key, "switch")) {
        if (cfg.ncontrols < MAX_CONTROLS)
            cfg.ctl[cfg.ncontrols++].type = CT_SWITCH;

    } else if (!strcmp(t[0].key, "control")) {
        if (cfg.ncontrols >= MAX_CONTROLS)
            return;
        c = &cfg.ctl[cfg.ncontrols++];
        memset(c, 0, sizeof *c);
        c->type = CT_BUTTON;
        if (n > 1 && !t[1].hasval) {
            const char *ty = t[1].key;
            if      (!strcmp(ty, "clock"))    c->type = CT_CLOCK;
            else if (!strcmp(ty, "calendar")) c->type = CT_CALENDAR;
            else if (!strcmp(ty, "mail"))     c->type = CT_MAIL;
            else if (!strcmp(ty, "trash"))    c->type = CT_TRASH;
            else if (strcmp(ty, "button"))
                fprintf(stderr, "xcde: line %d: unknown control type '%s'\n", lineno, ty);
        }
        for (i = 1; i < n; i++) {
            if (!t[i].hasval) continue;
            if      (!strcmp(t[i].key, "label"))   c->label = dup(t[i].val);
            else if (!strcmp(t[i].key, "icon"))    c->icon = dup(t[i].val);
            else if (!strcmp(t[i].key, "command")) c->command = dup(t[i].val);
            else if (!strcmp(t[i].key, "title"))   c->title = dup(t[i].val);
        }
        if (!c->label) c->label = dup("");
        if (!c->icon) {
            switch (c->type) {
            case CT_CLOCK:    c->icon = dup("clock"); break;
            case CT_CALENDAR: c->icon = dup("calendar"); break;
            case CT_MAIL:     c->icon = dup("mail"); break;
            case CT_TRASH:    c->icon = dup("trash"); break;
            default:          c->icon = dup("generic"); break;
            }
        }
        if (!c->title) c->title = dup(c->label);

    } else if (!strcmp(t[0].key, "item")) {
        Item *it;
        if (cfg.ncontrols == 0 || cfg.ctl[cfg.ncontrols - 1].type == CT_SWITCH) {
            fprintf(stderr, "xcde: line %d: item without control\n", lineno);
            return;
        }
        c = &cfg.ctl[cfg.ncontrols - 1];
        if (c->nitems >= MAX_ITEMS)
            return;
        it = &c->items[c->nitems++];
        it->label = it->icon = it->command = NULL;
        for (i = 1; i < n; i++) {
            if      (!strcmp(t[i].key, "label"))   it->label = dup(t[i].val);
            else if (!strcmp(t[i].key, "icon"))    it->icon = dup(t[i].val);
            else if (!strcmp(t[i].key, "command")) it->command = dup(t[i].val);
        }
        if (!it->label) it->label = dup("");
        if (!it->icon) it->icon = dup("generic");
        if (!it->command) it->command = dup("");
    } else {
        fprintf(stderr, "xcde: line %d: unknown keyword '%s'\n", lineno, t[0].key);
    }
}

static void defaults(void)
{
    memset(&cfg, 0, sizeof cfg);
    cfg.workspaces  = 0;
    cfg.seconds     = True;
    cfg.confirmexit = True;
    cfg.sticky      = True;
    cfg.iconsize    = 48;
    cfg.lock        = dup("xdg-screensaver lock");
    cfg.exitcmd     = dup("");
    cfg.color       = dup("#c6b2a8");     /* CDE "Default" palette */
    cfg.switchcolor = dup("#c6b2a8");
    cfg.stripcolor  = dup("#999999");
    cfg.handlecolor = dup("#d1d1d2");
    cfg.titlecolor  = dup("#8b9cb0");
    cfg.font        = dup("-adobe-new century schoolbook-medium-r-normal--14-*-*-*-p-*-iso8859-1");
    cfg.wsfont      = dup("-adobe-new century schoolbook-medium-r-normal--20-*-*-*-p-*-iso8859-1");
}

static void parse_buffer(const char *buf)
{
    const char *p = buf;
    char line[2048];
    int lineno = 0;

    while (*p) {
        size_t i = 0;
        while (*p && *p != '\n') {
            if (i + 1 < sizeof line)
                line[i++] = *p;
            p++;
        }
        if (*p == '\n')
            p++;
        line[i] = '\0';
        parse_line(line, ++lineno);
    }
}

int config_load(const char *path)
{
    char  def[1024];
    FILE *f;
    char *buf;
    long  len;

    defaults();

    if (!path) {
        const char *env = getenv("XCDERC");
        if (env && *env)
            path = env;
        else {
            snprintf(def, sizeof def, "%s/.xcderc", getenv("HOME") ? getenv("HOME") : ".");
            path = def;
        }
    }

    f = fopen(path, "r");
    if (!f) {
        parse_buffer(default_rc);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc(len + 1);
    len = (long)fread(buf, 1, len, f);
    buf[len] = '\0';
    fclose(f);
    parse_buffer(buf);
    free(buf);

    if (cfg.iconsize < 16)  cfg.iconsize = 16;
    if (cfg.iconsize > 128) cfg.iconsize = 128;
    if (cfg.workspaces > MAX_WS) cfg.workspaces = MAX_WS;
    return 1;
}

const char *xcde_default_rc(void)
{
    return default_rc;
}
