#pragma once

#include <functional>
#include <optional>

#include "studio/session.h"
#include "ui/painter.h"

namespace kortavo::ui {

// The tracks under a playhead that stands still in the middle: the finger moves the time, not the line.
class TimelineView {
public:
    struct Actions {
        std::function<void()> addMedia;
        std::function<void(timeline::ClipId)> openTransition;  // of the cut after this clip
        std::function<void()> openClip;                        // the selected one was tapped again
    };

    TimelineView(studio::Session& session, Actions actions) : session_(session), actions_(std::move(actions)) {}

    void draw(Painter& p, const Rect& rect);

private:
    // A clip that is held and moved about.
    struct Carried {
        timeline::ClipId clip;
        bool onMain;
        Micros grab;  // from its start to the finger
        float startY;
        Point finger;
    };
    // An edge that is pulled.
    struct Trimmed {
        timeline::ClipId clip;
        bool atStart;
        Micros edge, end;  // as they were: the edge, and where the clip ended
        Micros anchor;     // and the time in the middle
    };

    Micros middle() const { return trimmed_ ? trimmed_->anchor : session_.playhead(); }
    float xOf(Micros time) const { return area_.center().x + static_cast<float>(toSeconds(time - middle())) * perSecond_ * unit_; }
    Micros timeAt(float x) const { return middle() + spanOf(x - area_.center().x); }
    Micros spanOf(float pixels) const { return fromSeconds(pixels / (perSecond_ * unit_)); }

    void noteTouches(Painter& p, const Rect& rect);
    void glide(Painter& p);
    void drawMarkers(Painter& p, const Rect& rect);
    void drawPlayhead(Painter& p, const Rect& rect);
    void drawRuler(Painter& p, const Rect& rect);
    void drawTracks(Painter& p, const Rect& rect);
    void drawClip(Painter& p, const Rect& rect, const timeline::Clip& clip, const timeline::Track& track);
    void drawPictures(Painter& p, const Rect& rect, const timeline::Clip& clip, const timeline::Asset& asset);
    void drawWaveform(Painter& p, const Rect& rect, const timeline::Clip& clip, const timeline::Asset& asset, Color color);
    void drawKeyframes(Painter& p, const Rect& rect, const timeline::Clip& clip);
    void drawHandles(Painter& p, const Rect& rect, const timeline::Clip& clip);
    void drawCuts(Painter& p, const Rect& lane, const timeline::Track& main);

    void carry(Painter& p);
    void moveCarried();
    void trim(Micros at);
    void endTrim();
    // The time or something near it worth stopping at, which the finger feels.
    Micros snapReach() const;
    void showGuide(std::optional<Micros> target);

    studio::Session& session_;
    Actions actions_;
    Rect area_;
    float unit_ = 1;
    float perSecond_ = 56;  // units: the zoom
    float glide_ = 0;       // seconds per second, after a throw
    Micros scrubStart_ = 0;
    Scroll lanes_;
    std::optional<Carried> carried_;
    std::optional<Trimmed> trimmed_;
    std::optional<Micros> guide_;
};

}  // namespace kortavo::ui
