#pragma once

#include <functional>
#include <optional>
#include <tuple>

#include "studio/session.h"
#include "ui/frame_pace.h"
#include "ui/painter.h"

namespace freecut::ui {

// The movie at the playhead. Fingers choose a layer, move it, and make it larger or turn it.
class PreviewView {
public:
    // `edit` is called for a text that is tapped again.
    PreviewView(studio::Session& session, std::function<void()> edit) : session_(session), edit_(std::move(edit)) {}

    // `editable` false: only shows.
    void draw(Painter& p, const Rect& rect, bool editable);
    // Where the movie was drawn last.
    const Rect& movie() const { return movie_; }
    void onGraphicsLost() { texture_ = 0; }

private:
    using Moment = std::tuple<uint64_t, Micros, int, int>;  // of the project: its revision and the time

    void paint(Painter& p);
    void measure(Painter& p);
    void drawGuides(Painter& p) const;
    const render::Outline* outlineOf(timeline::ClipId clip) const;
    const render::Outline* hit(Point at) const;
    Point toScreen(float x, float y) const;
    void drawSelection(Painter& p, const render::Outline& outline);
    void noteTouches(Painter& p, const Rect& rect);
    void move(Point delta);
    void turn(Point from, Point to);
    // Changes where the selected clip is, from how it was when the finger came down.
    void transform(const std::function<void(timeline::Transform&, Micros local)>& change);

    studio::Session& session_;
    std::function<void()> edit_;
    Rect movie_;
    unsigned texture_ = 0;
    Moment painted_{};
    FramePace pace_;
    double stillAt_ = 0;     // when the picture gets sharp again
    std::shared_ptr<const Pixels> scopes_;  // while they are wanted
    bool measured_ = false;                 // they are of the picture there is
    double measuredAt_ = 0;
    bool complete_ = false;  // all pictures were there

    // While a finger moves.
    struct Start {
        float x = 0, y = 0, scale = 1, rotation = 0;
        Point middle;
    };
    Start start_;
    bool guideX_ = false, guideY_ = false;
};

}  // namespace freecut::ui
