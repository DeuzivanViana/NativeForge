/*
 * NativeForge web curses: the ncurses panel library (stacked, overlapping windows).
 * zlib license (NativeForge runtime exception, see LICENSE.runtime in the NativeForge sources).
 */
#ifndef NATIVEFORGE_WEB_PANEL_H
#define NATIVEFORGE_WEB_PANEL_H

#include <curses.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nf_panel PANEL;

PANEL *new_panel(WINDOW *win);
int del_panel(PANEL *pan);
int show_panel(PANEL *pan);
int hide_panel(PANEL *pan);
int top_panel(PANEL *pan);
int bottom_panel(PANEL *pan);
void update_panels(void);
WINDOW *panel_window(const PANEL *pan);
int replace_panel(PANEL *pan, WINDOW *win);
int move_panel(PANEL *pan, int starty, int startx);
int panel_hidden(const PANEL *pan);
PANEL *panel_above(const PANEL *pan);
PANEL *panel_below(const PANEL *pan);
int set_panel_userptr(PANEL *pan, const void *ptr);
const void *panel_userptr(const PANEL *pan);
PANEL *ground_panel(SCREEN *sp);
PANEL *ceiling_panel(SCREEN *sp);

#ifdef __cplusplus
}
#endif

#endif /* NATIVEFORGE_WEB_PANEL_H */
