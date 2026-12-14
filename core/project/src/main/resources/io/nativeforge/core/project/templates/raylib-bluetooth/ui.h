// Drawing for Halo (raylib): palette, fonts, layout units, touch input and a few widgets.
#pragma once

#include <raylib.h>

#include <string>
#include <vector>

// ---------------------------------------------------------------- palette: graphite + electric blue

namespace pal {
const Color bg{9, 11, 16, 255};
const Color surface{17, 20, 27, 255};
const Color raised{24, 28, 37, 255};
const Color line{36, 42, 54, 255};
const Color text{231, 235, 243, 255};
const Color dim{139, 148, 166, 255};
const Color faint{88, 97, 115, 255};
const Color accent{79, 140, 255, 255};
const Color teal{54, 214, 195, 255};
const Color green{61, 220, 151, 255};
const Color amber{255, 181, 71, 255};
const Color red{255, 92, 122, 255};
const Color violet{167, 139, 250, 255};
}  // namespace pal

Color alpha(Color c, float a);
Color mix(Color a, Color b, float t);
Color rssiColor(float rssi);  // green near, blue, amber, red far

// ---------------------------------------------------------------- frame, input, layout

struct Ui {
    float unit = 1;  // pixels per layout unit; the short side is 360+ units
    float width = 0, height = 0;
    float time = 0, dt = 0;
    // raylib reports the first finger as the mouse.
    Vector2 pointer{0, 0}, pressAt{0, 0}, delta{0, 0};
    bool down = false, pressed = false, released = false, dragging = false;
    bool consumed = false;  // a widget took this release
    std::string sansName, monoName;
};
extern Ui ui;

inline float U(float units) { return units * ui.unit; }

void uiInit();
void uiQuit();
void uiFrame();  // once per frame, before drawing: size, fonts after a rotation, input

// ---------------------------------------------------------------- text

enum class Face { Sans, Bold, Mono };

float textWidth(const std::string& text, float size, Face face = Face::Sans);
void drawText(const std::string& text, float x, float y, float size, Color color, Face face = Face::Sans);
void drawTextRight(const std::string& text, float right, float y, float size, Color color, Face face = Face::Sans);
void drawTextCenter(const std::string& text, float cx, float y, float size, Color color, Face face = Face::Sans);
// Cuts the text with an ellipsis to fit `maxWidth`; returns the width drawn.
float drawTextFit(const std::string& text, float x, float y, float size, Color color, float maxWidth, Face face = Face::Sans);
// Wraps on spaces (or anywhere for long hex); returns the height used. draw = false only measures.
float drawWrapped(const std::string& text, float x, float y, float size, Color color, float maxWidth, Face face = Face::Sans,
                  bool draw = true);

// ---------------------------------------------------------------- shapes and widgets

void roundRect(Rectangle area, float radius, Color color);
void roundRectLines(Rectangle area, float radius, float thickness, Color color);
void card(Rectangle area);
void signalArcs(Vector2 center, float radius, float rssi, bool fresh);
void sparkline(Rectangle area, const std::vector<float>& values, float low, float high, Color color, bool fill = true);
float pill(float x, float y, const std::string& text, Color color, float size = 9.5f);  // returns its width
float pillWidth(const std::string& text, float size = 9.5f);

bool tapped(Rectangle area);  // a short touch that started and ended inside, without dragging
bool button(Rectangle area, const std::string& label, bool primary = false, bool enabled = true);
bool chip(Rectangle area, const std::string& label, bool active);
bool toggle(Rectangle area, const std::string& label, const std::string& detail, bool& value);
void checkMark(Vector2 center, float radius, int state);  // 1 yes, 0 no, -1 unknown
void chevron(Vector2 center, float size, bool left, Color color);

struct Scroll {
    float offset = 0, velocity = 0, content = 0;
    // Drag to scroll inside `area`, with a fling; call before drawing the content.
    void update(Rectangle area);
};
void beginClip(Rectangle area);
void endClip();
