/*
 * NativeForge web curses: the panel library. Panels are kept bottom to top in a list;
 * update_panels() copies stdscr and then every visible panel, in order, to the virtual
 * screen, so upper panels cover lower ones. doupdate() then shows the result.
 *
 * zlib license (NativeForge runtime exception, see LICENSE.runtime in the NativeForge sources).
 */
/* Library code: the project's warning flags (-Wconversion -Werror...) are not meant for it. */
#pragma clang diagnostic ignored "-Weverything"
#include "panel.h"

#include <stdlib.h>

struct nf_panel {
    WINDOW *win;
    struct nf_panel *below, *above;
    const void *user;
    int hidden;
};

static PANEL *bottom, *top;

static void unlink_panel(PANEL *p)
{
    if (p->below) p->below->above = p->above;
    else if (bottom == p) bottom = p->above;
    if (p->above) p->above->below = p->below;
    else if (top == p) top = p->below;
    p->above = p->below = NULL;
}

static void link_top(PANEL *p)
{
    p->below = top;
    p->above = NULL;
    if (top) top->above = p;
    top = p;
    if (!bottom) bottom = p;
}

PANEL *new_panel(WINDOW *win)
{
    if (!win) return NULL;
    PANEL *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->win = win;
    link_top(p);
    return p;
}

int del_panel(PANEL *p)
{
    if (!p) return ERR;
    if (!p->hidden) unlink_panel(p);
    free(p);
    return OK;
}

int hide_panel(PANEL *p)
{
    if (!p) return ERR;
    if (!p->hidden) {
        unlink_panel(p);
        p->hidden = 1;
    }
    return OK;
}

int show_panel(PANEL *p)
{
    if (!p) return ERR;
    if (!p->hidden) unlink_panel(p);
    p->hidden = 0;
    link_top(p);
    return OK;
}

int top_panel(PANEL *p) { return show_panel(p); }

int bottom_panel(PANEL *p)
{
    if (!p) return ERR;
    if (!p->hidden) unlink_panel(p);
    p->hidden = 0;
    p->above = bottom;
    p->below = NULL;
    if (bottom) bottom->below = p;
    bottom = p;
    if (!top) top = p;
    return OK;
}

void update_panels(void)
{
    if (!stdscr) return;
    touchwin(stdscr);
    wnoutrefresh(stdscr);
    for (PANEL *p = bottom; p; p = p->above) {
        touchwin(p->win);
        wnoutrefresh(p->win);
    }
}

WINDOW *panel_window(const PANEL *p) { return p ? p->win : NULL; }
int replace_panel(PANEL *p, WINDOW *win)
{
    if (!p || !win) return ERR;
    p->win = win;
    return OK;
}
int move_panel(PANEL *p, int y, int x) { return p ? mvwin(p->win, y, x) : ERR; }
int panel_hidden(const PANEL *p) { return p ? p->hidden : ERR; }
PANEL *panel_above(const PANEL *p) { return p ? p->above : bottom; }
PANEL *panel_below(const PANEL *p) { return p ? p->below : top; }
int set_panel_userptr(PANEL *p, const void *ptr)
{
    if (!p) return ERR;
    p->user = ptr;
    return OK;
}
const void *panel_userptr(const PANEL *p) { return p ? p->user : NULL; }
PANEL *ground_panel(SCREEN *sp) { (void)sp; return bottom; }
PANEL *ceiling_panel(SCREEN *sp) { (void)sp; return top; }
