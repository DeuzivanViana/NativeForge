#pragma once

#include <string>
#include <string_view>

#include "render/catalog.h"

namespace claquete::gl {

// Every shader counts rows from the top: (0, 0) is the top left corner of a picture, of textures and targets alike.
extern const std::string_view kQuadVertex;    // a rectangle anywhere on the canvas
extern const std::string_view kCanvasVertex;  // all of the target

std::string importShader(bool external);  // a frame of a file into a plain texture
std::string layerShader();                // colors, mask, green screen, opacity
std::string copyShader();
std::string blurShader();
std::string effectShader(const render::EffectEntry& effect);
std::string transitionShader(const render::TransitionEntry& transition);
std::string shapeShader(const render::ShapeEntry& shape);
std::string patternShader(const render::PatternEntry& pattern);

}  // namespace claquete::gl
