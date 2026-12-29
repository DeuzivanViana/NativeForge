#include "render/catalog.h"
#include "render/find_entry.h"

namespace claquete::render {
namespace {

//                                        lift                  gamma                 gain              contrast  saturation
constexpr FilterEntry kFilters[] = {
    {"clear", "Clear", {{0, 0, 0}, {1.04f, 1.04f, 1.04f}, {1.04f, 1.04f, 1.05f}, 1.10f, 1.15f}},
    {"golden", "Golden hour", {{0.02f, 0.01f, -0.02f}, {1.08f, 1.0f, 0.90f}, {1.10f, 1.0f, 0.86f}, 1.05f, 1.12f}},
    {"teal", "Teal & orange", {{-0.03f, 0.01f, 0.05f}, {1.04f, 1.0f, 0.98f}, {1.14f, 1.0f, 0.88f}, 1.14f, 1.10f}},
    {"film", "Film", {{0.05f, 0.045f, 0.05f}, {1.0f, 1.0f, 0.97f}, {0.96f, 0.94f, 0.88f}, 0.94f, 0.86f}},
    {"nordic", "Nordic", {{0.0f, 0.01f, 0.03f}, {0.98f, 1.0f, 1.05f}, {0.92f, 0.99f, 1.08f}, 1.06f, 0.78f}},
    {"rose", "Rose", {{0.04f, 0.0f, 0.03f}, {1.06f, 1.0f, 1.04f}, {1.05f, 0.95f, 1.0f}, 0.98f, 1.0f}},
    {"forest", "Forest", {{0.0f, 0.02f, 0.0f}, {0.96f, 1.05f, 0.96f}, {0.96f, 1.04f, 0.90f}, 1.08f, 0.95f}},
    {"neon", "Neon city", {{0.03f, -0.03f, 0.08f}, {1.0f, 0.94f, 1.10f}, {1.08f, 0.96f, 1.14f}, 1.18f, 1.30f}},
    {"faded", "Faded", {{0.10f, 0.10f, 0.11f}, {1.0f, 1.0f, 1.0f}, {0.84f, 0.83f, 0.80f}, 0.88f, 0.72f}},
    {"sepia", "Sepia", {{0.05f, 0.02f, -0.03f}, {1.10f, 1.0f, 0.86f}, {1.05f, 0.96f, 0.78f}, 1.0f, 0.25f}},
    {"mono", "Black & white", {{0, 0, 0}, {1, 1, 1}, {1, 1, 1}, 1.08f, 0}},
    {"noir", "Noir", {{-0.04f, -0.04f, -0.04f}, {0.92f, 0.92f, 0.92f}, {1.08f, 1.08f, 1.08f}, 1.45f, 0}},
    {"bleach", "Bleach bypass", {{0, 0, 0}, {0.95f, 0.95f, 0.95f}, {1.05f, 1.05f, 1.05f}, 1.32f, 0.55f}},
    {"pop", "Pop", {{0, 0, 0}, {1.02f, 1.02f, 1.02f}, {1.03f, 1.03f, 1.03f}, 1.15f, 1.55f}},
};

}  // namespace

std::span<const FilterEntry> filters() { return kFilters; }
const FilterEntry* findFilter(std::string_view id) { return findEntry(filters(), id); }

}  // namespace claquete::render
