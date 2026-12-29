#include <algorithm>
#include <cmath>
#include <numbers>

#include "render/catalog.h"
#include "render/find_entry.h"

namespace kortavo::render {
namespace {

constexpr float kTurn = 2 * std::numbers::pi_v<float>;

// Fast first, then settling.
float settle(float away) { return away * away * away; }

void fade(float away, Pose& pose) { pose.opacity *= 1 - away; }

constexpr EntranceEntry kEntrances[] = {
    {"fade", "Fade", [](float a, int, Pose& p) { fade(a, p); }},
    {"slide-up", "Slide up", [](float a, int, Pose& p) { p.y += settle(a) * 0.35f; fade(a, p); }},
    {"slide-down", "Slide down", [](float a, int, Pose& p) { p.y -= settle(a) * 0.35f; fade(a, p); }},
    {"slide-left", "Slide left", [](float a, int, Pose& p) { p.x += settle(a) * 0.45f; fade(a, p); }},
    {"slide-right", "Slide right", [](float a, int, Pose& p) { p.x -= settle(a) * 0.45f; fade(a, p); }},
    {"grow", "Grow", [](float a, int, Pose& p) { p.scale *= 1 - settle(a); fade(a * a, p); }},
    {"shrink", "Shrink", [](float a, int, Pose& p) { p.scale *= 1 + settle(a) * 1.4f; fade(a, p); }},
    // Goes past its size and comes back.
    {"pop", "Pop", [](float a, int, Pose& p) { p.scale *= std::max(0.0f, 1 - a * a * (2.7f * a - 1.7f)); fade(a * a * a, p); }},
    {"bounce", "Bounce", [](float a, int, Pose& p) { p.y -= std::fabs(std::cos((1 - a) * 2.5f * kTurn / 2)) * a * a * 0.5f; fade(a * a * a * a, p); }},
    {"spin", "Spin", [](float a, int, Pose& p) { p.rotation -= settle(a) * 270; p.scale *= 1 - 0.7f * settle(a); fade(a, p); }},
    {"focus", "Focus", [](float a, int, Pose& p) { p.blur = a; fade(a * a, p); }},
    {"reveal", "Reveal", [](float a, int, Pose& p) { p.shown = 1 - a * a; }},
    {"type", "Typewriter", [](float a, int, Pose& p) { p.letters = 1 - a; }, Unit::Whole, true},
    {"flip", "Flip", [](float a, int, Pose& p) { p.tiltY += settle(a) * 88; fade(a * a * a, p); }},
    {"fold", "Fold", [](float a, int, Pose& p) { p.tiltX -= settle(a) * 85; p.y += settle(a) * 0.08f; fade(a * a, p); }},
    {"hinge", "Hinge", [](float a, int, Pose& p) { p.rotation += 40 * a * a * std::cos((1 - a) * kTurn * 1.5f); fade(a * a * a, p); }},
    {"fly", "Fly in", [](float a, int, Pose& p) { p.scale *= 1 + settle(a) * 4; p.tiltX += settle(a) * 50; p.blur = std::max(p.blur, a * 0.6f); fade(a, p); }},

    {"words-up", "Words rise", [](float a, int, Pose& p) { p.y += settle(a) * 0.8f; fade(a, p); }, Unit::Words, true},
    {"words-pop", "Words pop", [](float a, int, Pose& p) { p.scale *= std::max(0.0f, 1 - a * a * (2.7f * a - 1.7f)); fade(a * a * a, p); }, Unit::Words, true},
    {"words-focus", "Words focus", [](float a, int, Pose& p) { p.blur = std::max(p.blur, a); p.scale *= 1 + 0.3f * a; fade(a, p); }, Unit::Words, true},
    {"words-slam", "Words slam", [](float a, int, Pose& p) { p.scale *= 1 + settle(a) * 2.2f; fade(a, p); }, Unit::Words, true},
    {"words-flip", "Words flip", [](float a, int, Pose& p) { p.tiltX += settle(a) * 88; fade(a * a, p); }, Unit::Words, true},
    {"letters-up", "Letters rise", [](float a, int, Pose& p) { p.y += settle(a) * 0.9f; fade(a, p); }, Unit::Letters, true},
    {"letters-pop", "Letters pop", [](float a, int, Pose& p) { p.scale *= std::max(0.0f, 1 - a * a * (2.7f * a - 1.7f)); }, Unit::Letters, true},
    {"letters-drop", "Letters drop", [](float a, int, Pose& p) { p.y -= std::fabs(std::cos((1 - a) * 2.5f * kTurn / 2)) * a * a * 1.4f; fade(a * a * a * a, p); }, Unit::Letters, true},
    {"letters-turn", "Letters turn", [](float a, int, Pose& p) { p.rotation -= settle(a) * 120; p.scale *= 1 - 0.6f * settle(a); fade(a, p); }, Unit::Letters, true},
    {"letters-gather", "Letters gather",
     [](float a, int n, Pose& p) {
         const float angle = static_cast<float>(n) * 2.4f;
         p.x += std::cos(angle) * settle(a) * 1.4f;
         p.y += std::sin(angle) * settle(a) * 1.4f;
         p.rotation += std::sin(angle * 3) * settle(a) * 160;
         fade(a, p);
     }, Unit::Letters, true},
};

constexpr LoopEntry kLoops[] = {
    {"pulse", "Pulse", [](float s, int, Pose& p) { p.scale *= 1 + 0.05f * std::sin(s * kTurn * 1.2f); }},
    {"swing", "Swing", [](float s, int, Pose& p) { p.rotation += 6 * std::sin(s * kTurn * 0.6f); }},
    {"float", "Float", [](float s, int, Pose& p) { p.y += 0.012f * std::sin(s * kTurn * 0.5f); p.x += 0.006f * std::cos(s * kTurn * 0.35f); }},
    {"tremble", "Tremble", [](float s, int, Pose& p) { p.x += 0.004f * std::sin(s * 71); p.y += 0.004f * std::sin(s * 97); }},
    {"turn", "Turn", [](float s, int, Pose& p) { p.rotation += std::fmod(s * 90, 360.0f); }},
    {"blink", "Blink", [](float s, int, Pose& p) { p.opacity *= std::fmod(s, 0.8f) < 0.5f ? 1.0f : 0.15f; }},
    {"zoom-in", "Slow zoom in", [](float s, int, Pose& p) { p.scale *= 1 + 0.03f * s; }},
    {"zoom-out", "Slow zoom out", [](float s, int, Pose& p) { p.scale *= 1 + 0.3f * std::exp(-s * 0.15f); }},
    {"sway", "Sway in depth", [](float s, int, Pose& p) { p.tiltY += 22 * std::sin(s * kTurn * 0.35f); p.tiltX += 8 * std::cos(s * kTurn * 0.27f); }},
    {"words-beat", "Words beat", [](float s, int n, Pose& p) { p.scale *= 1 + 0.12f * std::pow(std::max(0.0f, std::sin(s * kTurn * 0.8f - static_cast<float>(n) * 0.9f)), 4.0f); }, Unit::Words},
    {"letters-wave", "Letter wave", [](float s, int n, Pose& p) { p.y += 0.16f * std::sin(s * kTurn * 0.8f - static_cast<float>(n) * 0.55f); }, Unit::Letters},
    {"letters-shiver", "Letters shiver", [](float s, int n, Pose& p) {
         const float tick = std::floor(s * 12) + static_cast<float>(n) * 7;
         p.x += 0.03f * std::sin(tick * 12.9f);
         p.y += 0.03f * std::sin(tick * 78.2f);
         p.rotation += 5 * std::sin(tick * 37.7f);
     }, Unit::Letters},
};

}  // namespace

std::span<const EntranceEntry> entrances() { return kEntrances; }
const EntranceEntry* findEntrance(std::string_view id) { return findEntry(entrances(), id); }
std::span<const LoopEntry> loops() { return kLoops; }
const LoopEntry* findLoop(std::string_view id) { return findEntry(loops(), id); }

}  // namespace kortavo::render
