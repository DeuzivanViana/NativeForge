#include "ui/timeline_view.h"

#include <array>
#include <cmath>
#include <cstdio>

#include "edit/markers.h"
#include "edit/operations.h"
#include "edit/points.h"
#include "edit/snapping.h"
#include "timeline/properties.h"

namespace kortavo::ui {
namespace {

using timeline::Clip;
using timeline::ClipId;
using timeline::Track;
using timeline::TrackKind;

constexpr float kRuler = 26, kLaneGap = 5, kAddButton = 40;
constexpr float kNearest = 600, kFarthest = 3;     // zoom, units per second
constexpr float kSnapReach = 8;                    // units
constexpr float kHandle = 13, kHandleReach = 26;
constexpr float kFriction = 3.2f, kSlowestGlide = 0.05f;
constexpr float kEdge = 44, kEdgeSpeed = 260;      // where a carried clip pushes the time, and how fast at most
constexpr Micros kLastFrame = kSecond / 30;
constexpr std::array<double, 12> kSteps{0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300};

float heightOf(TrackKind kind) {
    switch (kind) {
        case TrackKind::Main: return 54;
        case TrackKind::Overlay: return 38;
        case TrackKind::Audio: return 34;
        default: return 27;
    }
}

std::string nameOf(const timeline::Project& project, const Clip& clip) {
    struct Name {
        const timeline::Project& project;
        const Clip& clip;
        std::string operator()(const timeline::MediaContent& media) const {
            const timeline::Asset* asset = project.asset(media.asset);
            return asset == nullptr ? "Missing file" : asset->name;
        }
        std::string operator()(const timeline::TextContent& text) const { return text.text.empty() ? "(empty)" : text.text.substr(0, text.text.find('\n')); }
        std::string operator()(const timeline::ShapeContent& shape) const {
            const auto* entry = render::findOutline(shape.outline);
            return entry == nullptr ? "Shape" : std::string(entry->label);
        }
        std::string operator()(const timeline::BackdropContent&) const { return "Backdrop"; }
        std::string operator()(const timeline::EffectContent&) const {
            std::string names;
            for (const timeline::EffectUse& use : clip.look.effects) {
                if (const auto* effect = render::findEffect(use.id)) names += (names.empty() ? "" : " + ") + std::string(effect->label);
            }
            if (!names.empty()) return names;
            if (const auto* filter = render::findFilter(clip.look.filter.id)) return std::string(filter->label);
            return "Adjustments";
        }
    };
    return std::visit(Name{project, clip}, clip.content);
}

std::string lengthText(const Clip& clip) {
    char text[32];
    const auto* media = clip.as<timeline::MediaContent>();
    if (media != nullptr && media->speed != 1) std::snprintf(text, sizeof text, "%.1fs  %.2gx", toSeconds(clip.duration), media->speed);
    else std::snprintf(text, sizeof text, "%.1fs", toSeconds(clip.duration));
    return text;
}

}  // namespace

void TimelineView::draw(Painter& p, const Rect& rect) {
    area_ = rect;
    unit_ = p.view.unit;
    carry(p);
    glide(p);
    const Painter::Clipped clipped = p.clip(rect);
    p.canvas.fill(rect, color::surface, 0);
    noteTouches(p, rect);
    Rect rest = rect;
    drawRuler(p, rest.cutTop(p.u(kRuler)));
    drawTracks(p, rest);
    if (guide_) p.canvas.fill({xOf(*guide_) - p.u(0.5f), rect.y, p.u(1), rect.h}, color::accent, 0);
    drawMarkers(p, rect);
    drawPlayhead(p, rect);
}

void TimelineView::drawMarkers(Painter& p, const Rect& rect) {
    const Rect seen{rect.x - p.u(8), rect.y, rect.w + p.u(16), rect.h};
    for (const Micros time : session_.project().markers) {
        const float x = xOf(time);
        if (x < seen.x || x > seen.right()) continue;
        p.canvas.fill({x - p.u(0.6f), rect.y, p.u(1.2f), rect.h}, color::marker, 0);
        p.canvas.fill({x - p.u(3.5f), rect.y, p.u(7), p.u(9)}, color::marker, p.u(2));
        p.onTap({x - p.u(12), rect.y, p.u(24), p.u(kRuler)}, [this, time] {
            session_.pause();
            glide_ = 0;
            session_.seek(time);
        });
    }
}

// Its head is a button that marks this moment, or takes the mark away.
void TimelineView::drawPlayhead(Painter& p, const Rect& rect) {
    const float x = rect.center().x;
    const bool marked = edit::markerNear(session_.project(), session_.playhead(), spanOf(kSnapReach * unit_)).has_value();
    p.canvas.fill({x - p.u(0.8f), rect.y + p.u(10), p.u(1.6f), rect.h - p.u(10)}, color::bright, p.u(0.8f));
    const Rect head{x - p.u(9), rect.y + p.u(2), p.u(18), p.u(18)};
    p.canvas.fill(head, marked ? color::marker : color::bright, head.h / 2);
    p.icon(head, marked ? Icon::Check : Icon::Add, marked ? color::onPicture : color::background, 13);
    p.onTap({x - p.u(22), rect.y, p.u(44), p.u(kRuler)}, [this] {
        session_.tools().tick();
        const Micros reach = spanOf(kSnapReach * unit_);
        session_.change([&](timeline::Project& project) { edit::toggleMarker(project, session_.playhead(), reach); });
    });
}

// ---------------------------------------------------------------- time

void TimelineView::noteTouches(Painter& p, const Rect& rect) {
    p.onTap(rect, [this] {
        glide_ = 0;
        session_.select(ClipId::None);
    });
    p.onDrag(rect,
             {.begin = [this](Point) {
                  session_.pause();
                  glide_ = 0;
                  scrubStart_ = session_.playhead();
              },
              .move = [this](Point, Point delta) { session_.seek(scrubStart_ - spanOf(delta.x)); },
              .end = [this](Point velocity) { glide_ = -velocity.x / (perSecond_ * unit_); }},
             Axis::Across);
    p.touch.onPinch(rect, {.move = [this](const Pinch& pinch) { perSecond_ = std::clamp(perSecond_ * pinch.scale, kFarthest, kNearest); }, .end = {}});
}

void TimelineView::glide(Painter& p) {
    if (glide_ == 0) return;
    const Micros before = session_.playhead();
    session_.seek(before + fromSeconds(glide_ * p.elapsed));
    glide_ *= std::exp(-kFriction * p.elapsed);
    if (std::abs(glide_) < kSlowestGlide * kNearest / perSecond_ / 10 || (p.elapsed > 0 && session_.playhead() == before)) glide_ = 0;
    else p.keepMoving();
}

void TimelineView::drawRuler(Painter& p, const Rect& rect) {
    const auto fits = std::find_if(kSteps.begin(), kSteps.end(), [this](double step) { return step * perSecond_ >= 54; });
    const Micros step = fromSeconds(fits == kSteps.end() ? kSteps.back() : *fits);
    const Micros from = std::max<Micros>(0, timeAt(rect.x) / step - 1) * step, to = timeAt(rect.right());
    for (Micros time = from; time <= to; time += step) {
        const float x = xOf(time);
        const std::string text = step < kSecond ? preciseClockText(time) : clockText(time);
        p.label({x - p.u(30), rect.y, p.u(60), rect.h}, text, Font::Small, color::faint, Side::Center);
        const float middle = x + static_cast<float>(toSeconds(step)) * perSecond_ * unit_ / 2;
        p.canvas.fill({middle - p.u(1), rect.center().y - p.u(1), p.u(2), p.u(2)}, color::line, p.u(1));
    }
}

// ---------------------------------------------------------------- tracks

void TimelineView::drawTracks(Painter& p, const Rect& rect) {
    const timeline::Project& project = session_.project();
    float length = p.u(kLaneGap);
    for (const Track& track : project.tracks) length += p.u(heightOf(track.kind) + kLaneGap);
    const Painter::Clipped clipped = p.clip(rect);
    p.scroll(rect, lanes_, length + p.u(10), Axis::Down);

    float y = rect.y + p.u(kLaneGap) - lanes_.at;
    // The selected clip comes last, so that its handles lie over its neighbours.
    const Clip* selected = nullptr;
    const Track* selectedTrack = nullptr;
    Rect selectedRect;
    for (const Track& track : project.tracks) {
        const Rect lane{rect.x, y, rect.w, p.u(heightOf(track.kind))};
        y = lane.bottom() + p.u(kLaneGap);
        for (const Clip& clip : track.clips) {
            const float left = xOf(clip.start), right = xOf(clip.end());
            const Rect place{left, lane.y, std::max(right - left - p.u(track.kind == TrackKind::Main ? 1.5f : 1.0f), p.u(2)), lane.h};
            if (!p.visible(place)) continue;
            if (clip.id == session_.selection()) {
                selected = &clip;
                selectedTrack = &track;
                selectedRect = place;
            } else {
                drawClip(p, place, clip, track);
            }
        }
        if (track.kind != TrackKind::Main) continue;
        const bool empty = track.clips.empty();
        const float end = xOf(track.clips.empty() ? 0 : track.clips.back().end());
        const Rect add{end + p.u(empty ? 0 : 8), lane.y + (lane.h - p.u(kAddButton)) / 2, p.u(empty ? 150 : kAddButton), p.u(kAddButton)};
        if (empty) {
            p.button(add, "Add media", actions_.addMedia, ButtonStyle::Plain, Icon::Add);
        } else if (p.visible(add)) {
            p.canvas.fill(add, color::text, p.u(radius::medium));
            p.iconButton(add, Icon::Add, actions_.addMedia, color::background);
        }
        drawCuts(p, lane, track);
    }
    if (selected != nullptr) {
        drawClip(p, selectedRect, *selected, *selectedTrack);
        drawHandles(p, selectedRect, *selected);
    }
}

void TimelineView::drawClip(Painter& p, const Rect& rect, const Clip& clip, const Track& track) {
    const Color base = colorOf(track.kind);
    p.canvas.fill(rect, base, p.u(radius::small));
    {
        const Painter::Clipped clipped = p.clip(rect);
        const auto* media = clip.as<timeline::MediaContent>();
        const timeline::Asset* asset = media == nullptr ? nullptr : session_.project().asset(media->asset);
        if (asset != nullptr && track.kind != TrackKind::Audio) drawPictures(p, rect, clip, *asset);
        if (asset != nullptr && track.kind == TrackKind::Audio) drawWaveform(p, rect, clip, *asset, Color::fromHex(0xB9D6CF));
        const Rect inner = rect.inset(p.u(7), 0);
        const float seen = std::max(inner.x, area_.x + p.u(6));  // the name stays while its clip is on the screen
        const bool pictures = track.kind == TrackKind::Main || track.kind == TrackKind::Overlay;
        const Rect line{seen, rect.y, inner.right() - seen, pictures ? p.u(17) : track.kind == TrackKind::Audio ? p.u(15) : rect.h};
        const bool selected = clip.id == session_.selection();
        if (line.w > p.u(14)) {
            const std::string text = asset != nullptr && (pictures || selected) ? lengthText(clip) : nameOf(session_.project(), clip);
            if (pictures) {
                const float width = std::min(p.canvas.textWidth(Font::Small, text) + p.u(8), line.w);
                p.canvas.fill({line.x - p.u(4), line.y + p.u(2), width, p.u(15)}, color::dim, p.u(4));
            }
            p.label(line.movedBy(0, pictures ? p.u(1) : 0), text, Font::Small, color::onPicture);
        }
        if (track.hidden || (track.muted && track.kind == TrackKind::Audio)) p.canvas.fill(rect, color::dim, 0);
    }
    p.onTap(rect, [this, id = clip.id] {
        glide_ = 0;
        const bool again = session_.selection() == id;
        session_.select(id);
        if (again) actions_.openClip();
    });
    p.onHold(rect, {.begin = [this, id = clip.id, onMain = track.kind == TrackKind::Main, start = clip.start](Point at) {
                        session_.pause();
                        session_.select(id);
                        session_.tools().tick();
                        carried_ = Carried{id, onMain, timeAt(at.x) - start, at.y, at};
                    },
                    .move = [this](Point at, Point) {
                        if (!carried_) return;
                        carried_->finger = at;
                        moveCarried();
                    },
                    .end = [this](Point) {
                        carried_.reset();
                        guide_.reset();
                        session_.release();
                    }});
}

void TimelineView::drawPictures(Painter& p, const Rect& rect, const Clip& clip, const timeline::Asset& asset) {
    const float width = std::max(rect.h * static_cast<float>(asset.width) / static_cast<float>(std::max(asset.height, 1)), rect.h * 0.4f);
    const auto& media = *clip.as<timeline::MediaContent>();
    const int first = std::max(0, static_cast<int>((area_.x - rect.x) / width));
    for (int i = first; rect.x + static_cast<float>(i) * width < std::min(rect.right(), area_.right()); i++) {
        const Rect tile{rect.x + static_cast<float>(i) * width, rect.y, width + 1, rect.h};
        const Micros local = spanOf((static_cast<float>(i) + 0.5f) * width);
        const Micros time = asset.kind == timeline::AssetKind::Image ? 0 : timeline::sourceTimeAt(media, std::min(local, clip.duration));
        if (const auto picture = session_.previews().thumbnail(asset, time)) p.canvas.picture(picture, tile, 0);
    }
}

void TimelineView::drawWaveform(Painter& p, const Rect& rect, const Clip& clip, const timeline::Asset& asset, Color color) {
    const auto waveform = session_.previews().waveform(asset);
    if (!waveform) return;
    const auto& media = *clip.as<timeline::MediaContent>();
    const float step = p.u(3), middle = rect.y + rect.h * 0.62f;
    const Rect seen = rect.intersected(area_);
    for (float x = rect.x + std::floor((seen.x - rect.x) / step) * step; x < seen.right(); x += step) {
        const Micros local = spanOf(x - rect.x);
        const Micros from = timeline::sourceTimeAt(media, local), to = timeline::sourceTimeAt(media, local + spanOf(step));
        const float loud = std::sqrt(waveform->peak(from, to)) * std::min(clip.sound.volume.at(local), 1.3f) * (clip.sound.muted ? 0.0f : 1.0f);
        const float height = std::max(p.u(1.4f), loud * rect.h * 0.62f);
        p.canvas.fill({x, middle - height / 2, p.u(1.7f), height}, color, p.u(0.8f));
    }
    for (const Micros beat : clip.sound.beats) {
        const float x = rect.x + static_cast<float>(toSeconds(beat - media.sourceStart) / media.speed) * perSecond_ * unit_;
        if (x >= seen.x && x < seen.right()) p.canvas.fill({x - p.u(2), rect.bottom() - p.u(5), p.u(4), p.u(4)}, color::key, p.u(2));
    }
}

void TimelineView::drawKeyframes(Painter& p, const Rect& rect, const Clip& clip) {
    const auto mark = [&](Micros at) {
        const float x = xOf(clip.start + at);
        if (x >= area_.x && x <= area_.right()) p.icon({x - p.u(6), rect.center().y - p.u(6), p.u(12), p.u(12)}, Icon::KeyframeOn, color::key, 12);
    };
    for (const timeline::Property& property : timeline::properties()) {
        if (!property.fits(clip)) continue;
        for (const timeline::Keyframe& key : property.of(clip)->keys()) mark(key.at);
    }
    if (const auto* shape = clip.as<timeline::ShapeContent>()) {
        for (const Micros at : edit::keyTimes(*shape)) mark(at);
    }
}

void TimelineView::drawHandles(Painter& p, const Rect& rect, const Clip& clip) {
    p.canvas.outline(rect.inset(-p.u(1), -p.u(1)), color::bright, p.u(radius::small), p.u(2));
    drawKeyframes(p, rect, clip);
    for (const bool atStart : {true, false}) {
        const float width = p.u(kHandle), reach = p.u(kHandleReach), edge = atStart ? rect.x : rect.right();
        const Rect handle{atStart ? edge - width : edge, rect.y - p.u(1), width, rect.h + p.u(2)};
        p.canvas.fill(handle, color::bright, p.u(4));
        const float mark = std::min(p.u(14), rect.h * 0.5f);
        p.canvas.fill({handle.center().x - p.u(0.9f), rect.center().y - mark / 2, p.u(1.8f), mark}, color::faint, p.u(0.9f));
        const Rect touch{atStart ? edge - reach : edge - reach * 0.25f, rect.y, reach * 1.25f, rect.h};
        p.onDrag(touch,
                 {.begin = [this, atStart, id = clip.id](Point) {
                      session_.pause();
                      const Clip* c = session_.project().clip(id);
                      if (c == nullptr) return;
                      session_.select(id);
                      trimmed_ = Trimmed{id, atStart, atStart ? c->start : c->end(), c->end(), session_.playhead()};
                  },
                  .move = [this](Point, Point delta) {
                      if (trimmed_) trim(trimmed_->edge + spanOf(delta.x));
                  },
                  .end = [this](Point) { endTrim(); }},
                 Axis::Across);
    }
}

void TimelineView::drawCuts(Painter& p, const Rect& lane, const Track& main) {
    const float side = p.u(20);
    for (size_t i = 0; i + 1 < main.clips.size(); i++) {
        const Clip& clip = main.clips[i];
        const float narrowest = static_cast<float>(toSeconds(std::min(clip.duration, main.clips[i + 1].duration))) * perSecond_;
        const Rect mark{xOf(clip.end()) - side / 2, lane.center().y - side / 2, side, side};
        if (narrowest < 34 || !p.visible(mark)) continue;
        const bool on = !clip.transition.id.empty();
        p.canvas.fill(mark, on ? color::key : color::onPicture, p.u(5));
        p.icon(mark, on ? Icon::Transition : Icon::Add, kDark.background, 13);
        p.onTap(mark.inset(-p.u(5), -p.u(8)), [this, id = clip.id] { actions_.openTransition(id); });
    }
}

// ---------------------------------------------------------------- moving a clip

void TimelineView::carry(Painter& p) {
    if (!carried_) return;
    // Near a side of the screen, the time moves along.
    const float edge = p.u(kEdge), left = carried_->finger.x - area_.x, right = area_.right() - carried_->finger.x;
    float push = 0;
    if (left < edge) push = -(1 - std::max(left, 0.0f) / edge);
    if (right < edge) push = 1 - std::max(right, 0.0f) / edge;
    if (push == 0) return;
    session_.seek(session_.playhead() + spanOf(push * p.u(kEdgeSpeed) * p.elapsed));
    moveCarried();
    p.keepMoving();
}

void TimelineView::moveCarried() {
    const ClipId id = carried_->clip;
    const Micros under = timeAt(carried_->finger.x);
    if (carried_->onMain) {
        session_.drag([&](timeline::Project& project) {
            edit::reorder(project, id, under);
            return Status::success();
        });
        return;
    }
    const Track* track = session_.project().trackOf(id);
    const Clip* clip = session_.project().clip(id);
    if (track == nullptr || clip == nullptr) return;
    const edit::Snap snap = edit::snapClip(edit::snapTargets(session_.project(), id, session_.playhead()), std::max<Micros>(under - carried_->grab, 0), clip->duration, snapReach());
    showGuide(snap.target);
    const int lanes = static_cast<int>(std::lround((carried_->finger.y - carried_->startY) / ((heightOf(track->kind) + kLaneGap) * unit_)));
    session_.drag([&](timeline::Project& project) {
        edit::moveTo(project, id, snap.time, lanes);
        return Status::success();
    });
}

void TimelineView::trim(Micros at) {
    const ClipId id = trimmed_->clip;
    const Track* track = session_.project().trackOf(id);
    if (track == nullptr) return;
    // The start of a main clip never moves on the timeline, so there is nothing for it to stick to.
    const bool closesUp = track->kind == TrackKind::Main && trimmed_->atStart;
    const edit::Snap snap = closesUp ? edit::Snap{at, std::nullopt} : edit::snap(edit::snapTargets(session_.project(), id, session_.playhead()), at, snapReach());
    session_.drag([&](timeline::Project& project) {
        if (trimmed_->atStart) edit::trimStart(project, id, snap.time);
        else edit::trimEnd(project, id, snap.time);
        return Status::success();
    });
    const Clip* clip = session_.project().clip(id);
    if (clip == nullptr) return;
    // On the main track everything after the clip moves up to it. It looks right when the end stays where it was.
    if (closesUp) trimmed_->anchor = std::max<Micros>(session_.playhead() + clip->end() - trimmed_->end, 0);
    showGuide(snap.target);
    session_.lookAt(trimmed_->atStart ? clip->start : std::max(clip->end() - kLastFrame, clip->start));
}

void TimelineView::endTrim() {
    if (!trimmed_) return;
    const Micros anchor = trimmed_->anchor;
    trimmed_.reset();
    guide_.reset();
    session_.release();
    session_.lookAt(std::nullopt);
    session_.seek(anchor);
}

Micros TimelineView::snapReach() const { return session_.tools().preferences.get().snapping ? spanOf(kSnapReach * unit_) : 0; }

void TimelineView::showGuide(std::optional<Micros> target) {
    if (target && guide_ != target) session_.tools().tick();
    guide_ = target;
}

}  // namespace kortavo::ui
