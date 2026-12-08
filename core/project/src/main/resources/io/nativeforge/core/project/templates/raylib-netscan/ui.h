// Drawing and sound for NetSpecter (raylib). See ui.cpp and sound.cpp.
#pragma once

#include "netspecter.h"

#include <raylib.h>

#include <string>
#include <vector>

// ---------------------------------------------------------------- palette: phosphor terminal

namespace pal {
const Color bg{2, 7, 4, 255};
const Color panel{4, 20, 10, 255};
const Color green{51, 255, 102, 255};
const Color greenDim{29, 143, 62, 255};
const Color greenDark{11, 61, 26, 255};
const Color cyan{34, 227, 255, 255};
const Color amber{255, 176, 0, 255};
const Color red{255, 51, 85, 255};
const Color magenta{255, 43, 214, 255};
const Color white{216, 255, 228, 255};
const Color grey{90, 122, 102, 255};
}  // namespace pal

Color alpha(Color c, float a);
Color typeColor(DeviceType type);

// ---------------------------------------------------------------- frame, input, layout

struct Ui {
    float unit = 1;       // pixels per layout unit; the short side is 360+ units
    float width = 0, height = 0;
    float time = 0;
    float glitch = 0;     // 0..1, decays: tearing and colour split in the CRT shader
    bool fx = true;       // CRT shader on/off (slow phones)
    // Input: raylib reports the first finger as the mouse.
    Vector2 pointer{0, 0}, pressAt{0, 0}, delta{0, 0};
    bool down = false, pressed = false, released = false, dragging = false;
    std::string fontName;
};
extern Ui ui;

inline float U(float units) { return units * ui.unit; }

void uiInit();
void uiQuit();
void uiLayout();     // once per frame: unit size, fonts after a rotation
void uiInput();      // once per frame
void beginFrame();   // draws into an off-screen target...
void endFrame();     // ...then onto the screen through the CRT shader
void glitch(float amount);

// ---------------------------------------------------------------- text (monospace system font)

float textWidth(const char* text, float size);
void drawText(const char* text, float x, float y, float size, Color color);
void drawTextRight(const char* text, float right, float y, float size, Color color);
void drawTextCenter(const char* text, float cx, float y, float size, Color color);
// Cuts the text with "..." to fit `maxWidth`; returns the width drawn.
float drawTextFit(const std::string& text, float x, float y, float size, Color color, float maxWidth);
void drawGlow(const char* text, float x, float y, float size, Color color);
// Random characters that settle into `text` as `progress` goes from 0 to 1.
void drawScramble(const std::string& text, float x, float y, float size, Color color, float progress, float maxWidth);
// Wraps on spaces; returns the height used (draw = false only measures).
float drawWrapped(const std::string& text, float x, float y, float size, Color color, float maxWidth, bool draw = true);

// ---------------------------------------------------------------- widgets

bool tapped(Rectangle area);  // a short touch that started and ended inside, without dragging
bool button(Rectangle area, const char* label, Color color, bool active = false, bool enabled = true);
void frame(Rectangle area, Color color, float alphaFill = 0.55f);
void brackets(Rectangle area, Color color, float size);
void bar(Rectangle area, float value, Color color);
void sparkline(Rectangle area, const std::vector<float>& values, float low, float high, Color color, bool fill = true);
void sectionTitle(const char* text, float x, float y, float width, Color color);

struct Scroll {
    float offset = 0, velocity = 0, content = 0;
    bool follow = false;  // stick to the bottom (log)
    // Drag to scroll inside `area`, with a fling; call before drawing the content.
    void update(Rectangle area);
    void scrollToEnd(Rectangle area) { offset = content > area.height ? content - area.height : 0; }
};
void beginClip(Rectangle area);
void endClip();

// ---------------------------------------------------------------- effects

void drawRain(Rectangle area, float intensity);
void drawScanBand(Rectangle area, Color color);

// ---------------------------------------------------------------- sound (sound.cpp)

enum class Sfx { Click, Tab, Boot, Ping, Found, Chatter, Done, Open, Alert, Glitch, Type };
void soundInit();
void soundQuit();
void soundMute(bool mute);
void sfx(Sfx effect, int variant = 0);
void soundDrone(float mbps);  // 0 stops it
