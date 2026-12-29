#pragma once

#include <memory>
#include <vector>

#include "base/pixels.h"
#include "media/frame_provider.h"
#include "render/frame_plan.h"

namespace kortavo::render {

// Where a layer was drawn, in canvas heights from the middle: for fingers to find it.
struct Outline {
    timeline::ClipId clip;
    float x, y, width, height, rotation;
};

// Carries out frame plans on the GPU. Belongs to the thread and the OpenGL context it was made in.
class FramePainter {
public:
    virtual ~FramePainter() = default;

    virtual void paint(const FramePlan& plan, media::FrameProvider& frames, int width, int height) = 0;
    // The last picture painted: a texture whose first row is the top one.
    virtual unsigned texture() const = 0;
    // The same into a framebuffer, the way OpenGL counts its rows: from the bottom.
    virtual void copyTo(unsigned framebuffer, int width, int height) = 0;
    // The same in memory, which takes the chip a moment: for small ones.
    virtual Pixels copy(int width, int height) = 0;
    virtual const std::vector<Outline>& outlines() const = 0;
};

// The place of a word or a letter in the picture of its text, in pixels. The places of all together are the whole
// picture, so what sticks out of a letter belongs to one of them.
struct TextPiece {
    int word, letter;  // counted from 0 without spaces; letter -1: the whole word
    float left, top, right, bottom;
    float x, y;  // the middle of the letters themselves
};

// Makes pictures of text. The same source gives the same object while it is in use, so it is not uploaded again.
class TextPainter {
public:
    virtual ~TextPainter() = default;
    // As large as the text needs on a canvas of this height, times the detail of the source.
    virtual std::shared_ptr<const Pixels> paint(const TextSource& source, int canvasHeight) = 0;
    virtual std::vector<TextPiece> pieces(const TextSource& source, int canvasHeight, bool letters) = 0;
};

}  // namespace kortavo::render
