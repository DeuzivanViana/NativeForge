// Drawing on SDL's renderer: smooth shapes, wrapped text, touch input and a few icons.
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

namespace ui {

enum class Font { Small, Body, Strong, Title, Mono };
enum class Align { Left, Center, Right };
enum class Icon { Pencil, Microphone, Camera, Torch, Menu, Back, Lock, Pin, Place, Speaker, Stop, Copy, Share, Trash, Battery };

// Two sets of colors, chosen by the phone's own theme (nf::device::darkTheme()).
struct Theme {
    SDL_Color page, card, ink, faint, line, header, headerInk, headerLine, accent, accentInk, water, danger;
};
extern Theme theme;
void setTheme(bool dark);

extern float dp;  // pixels per density-independent pixel

bool init(SDL_Renderer* renderer, float density);
void quit();
void beginFrame();
void endFrame();

// Fingers, turned into taps and scrolling. Screens ask `tapped(area)` while they draw.
void handle(const SDL_Event& event);
bool tapped(const SDL_FRect& area);
bool pressed(const SDL_FRect& area);
bool moving();                 // true while a list is still sliding
float takeScroll(float limit, float offset);  // the new offset of a list, from 0 to `limit`

void rect(const SDL_FRect& area, SDL_Color color);
void rounded(const SDL_FRect& area, float radius, SDL_Color color);
void circle(float x, float y, float radius, SDL_Color color);
void line(float x1, float y1, float x2, float y2, float width, SDL_Color color);
void icon(Icon what, float x, float y, float size, SDL_Color color);  // centered at x, y

float lineHeight(Font font);
float textWidth(Font font, const std::string& text);
void text(Font font, const std::string& text, float x, float y, SDL_Color color, Align align = Align::Left);
// Text broken into lines of `width`; returns its height. An alpha of 0 only measures it.
float paragraph(Font font, const std::string& text, float x, float y, float width, SDL_Color color);

void clip(const SDL_FRect* area);  // nullptr: the whole window
// The header's background: height lines of a map, drawn once per size and theme.
void contours(const SDL_FRect& area);

SDL_Color fade(SDL_Color color, float alpha);

}  // namespace ui
