#include <cmath>
#include <numbers>

#include "render/catalog.h"
#include "render/find_entry.h"

namespace claquete::render {
namespace {

constexpr float kTurn = 2 * std::numbers::pi_v<float>;

// Fast first, then settling.
float settle(float away) { return away * away * away; }

void fade(float away, Pose& pose) { pose.opacity *= 1 - away; }

constexpr EntranceEntry kEntrances[] = {
    {"fade", "Fade", fade},
    {"slide-up", "Slide up", [](float a, Pose& p) { p.y += settle(a) * 0.35f; fade(a, p); }},
    {"slide-down", "Slide down", [](float a, Pose& p) { p.y -= settle(a) * 0.35f; fade(a, p); }},
    {"slide-left", "Slide left", [](float a, Pose& p) { p.x += settle(a) * 0.45f; fade(a, p); }},
    {"slide-right", "Slide right", [](float a, Pose& p) { p.x -= settle(a) * 0.45f; fade(a, p); }},
    {"grow", "Grow", [](float a, Pose& p) { p.scale *= 1 - settle(a); fade(a * a, p); }},
    {"shrink", "Shrink", [](float a, Pose& p) { p.scale *= 1 + settle(a) * 1.4f; fade(a, p); }},
    // Goes past its size and comes back.
    {"pop", "Pop", [](float a, Pose& p) { p.scale *= std::max(0.0f, 1 - a * a * (2.7f * a - 1.7f)); fade(a * a * a, p); }},
    {"bounce", "Bounce", [](float a, Pose& p) { p.y -= std::fabs(std::cos((1 - a) * 2.5f * kTurn / 2)) * a * a * 0.5f; fade(a * a * a * a, p); }},
    {"spin", "Spin", [](float a, Pose& p) { p.rotation -= settle(a) * 270; p.scale *= 1 - 0.7f * settle(a); fade(a, p); }},
    {"focus", "Focus", [](float a, Pose& p) { p.blur = a; fade(a * a, p); }},
    {"reveal", "Reveal", [](float a, Pose& p) { p.shown = 1 - a * a; }},
    {"type", "Typewriter", [](float a, Pose& p) { p.letters = 1 - a; }, true},
};

constexpr LoopEntry kLoops[] = {
    {"pulse", "Pulse", [](float s, Pose& p) { p.scale *= 1 + 0.05f * std::sin(s * kTurn * 1.2f); }},
    {"swing", "Swing", [](float s, Pose& p) { p.rotation += 6 * std::sin(s * kTurn * 0.6f); }},
    {"float", "Float", [](float s, Pose& p) { p.y += 0.012f * std::sin(s * kTurn * 0.5f); p.x += 0.006f * std::cos(s * kTurn * 0.35f); }},
    {"tremble", "Tremble", [](float s, Pose& p) { p.x += 0.004f * std::sin(s * 71); p.y += 0.004f * std::sin(s * 97); }},
    {"turn", "Turn", [](float s, Pose& p) { p.rotation += std::fmod(s * 90, 360.0f); }},
    {"blink", "Blink", [](float s, Pose& p) { p.opacity *= std::fmod(s, 0.8f) < 0.5f ? 1.0f : 0.15f; }},
    {"zoom-in", "Slow zoom in", [](float s, Pose& p) { p.scale *= 1 + 0.03f * s; }},
    {"zoom-out", "Slow zoom out", [](float s, Pose& p) { p.scale *= 1 + 0.3f * std::exp(-s * 0.15f); }},
};

}  // namespace

std::span<const EntranceEntry> entrances() { return kEntrances; }
const EntranceEntry* findEntrance(std::string_view id) { return findEntry(entrances(), id); }
std::span<const LoopEntry> loops() { return kLoops; }
const LoopEntry* findLoop(std::string_view id) { return findEntry(loops(), id); }

}  // namespace claquete::render
