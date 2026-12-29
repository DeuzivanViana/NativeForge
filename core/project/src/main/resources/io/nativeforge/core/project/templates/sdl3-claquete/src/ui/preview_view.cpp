#include "ui/preview_view.h"

#include <cmath>
#include <numbers>

namespace claquete::ui {
namespace {

constexpr int kSharpest = 1080, kSharpestPlaying = 720;  // pixels of the short side: more only costs battery
constexpr float kStickMove = 0.012f, kStickTurn = 3, kSmallest = 0.05f, kLargest = 12;
constexpr float kHandle = 22;

float degrees(float radians) { return radians * 180 / std::numbers::pi_v<float>; }

Point turned(Point p, float degrees) {
    const float angle = degrees * std::numbers::pi_v<float> / 180, c = std::cos(angle), s = std::sin(angle);
    return {p.x * c - p.y * s, p.x * s + p.y * c};
}

float stickToQuarters(float rotation) {
    const float quarter = std::round(rotation / 90) * 90;
    return std::abs(rotation - quarter) < kStickTurn ? quarter : rotation;
}

}  // namespace

void PreviewView::draw(Painter& p, const Rect& rect, bool editable) {
    p.canvas.fill(rect, color::stage, 0);
    const float aspect = session_.project().canvas.aspect();
    const float height = std::min(rect.h, rect.w / aspect), width = height * aspect;
    movie_ = {std::round(rect.center().x - width / 2), std::round(rect.center().y - height / 2), std::round(width), std::round(height)};
    if (movie_.w < 2 || movie_.h < 2) return;
    paint(p);
    p.canvas.movie(texture_, movie_);
    if (!editable || session_.playing()) return;

    const Painter::Clipped clipped = p.clip(rect);
    noteTouches(p, rect);
    if (const render::Outline* outline = outlineOf(session_.selection())) drawSelection(p, *outline);
    if (guideX_) p.canvas.line({movie_.center().x, movie_.y}, {movie_.center().x, movie_.bottom()}, color::accent, p.u(1));
    if (guideY_) p.canvas.line({movie_.x, movie_.center().y}, {movie_.right(), movie_.center().y}, color::accent, p.u(1));
}

void PreviewView::paint(Painter& p) {
    const auto sharpest = static_cast<float>(session_.playing() ? kSharpestPlaying : kSharpest);
    const float scale = std::min(1.0f, sharpest / std::min(movie_.w, movie_.h));
    const Moment now{session_.revision(), session_.shownTime(), std::max(2, static_cast<int>(movie_.w * scale)), std::max(2, static_cast<int>(movie_.h * scale))};
    studio::Stage& stage = session_.stage();
    // Asked before painting: a picture that comes in between is painted with the next frame.
    const bool settled = stage.settled();
    if (texture_ == 0 || now != painted_ || !complete_) {
        texture_ = stage.paint(session_.project(), std::get<1>(now), std::get<2>(now), std::get<3>(now));
        complete_ = settled && now == painted_;
        painted_ = now;
    }
    if (session_.playing() || (!complete_ && stage.settled())) p.keepMoving();
}

// ---------------------------------------------------------------- layers

Point PreviewView::toScreen(float x, float y) const { return {movie_.center().x + x * movie_.h, movie_.center().y + y * movie_.h}; }

const render::Outline* PreviewView::outlineOf(timeline::ClipId clip) const {
    for (const render::Outline& outline : session_.stage().outlines()) {
        if (outline.clip == clip && clip != timeline::ClipId::None) return &outline;
    }
    return nullptr;
}

const render::Outline* PreviewView::hit(Point at) const {
    const auto contains = [&](const render::Outline& outline) {
        const Point middle = toScreen(outline.x, outline.y);
        const Point inside = turned({at.x - middle.x, at.y - middle.y}, -outline.rotation);
        return std::abs(inside.x) <= outline.width * movie_.h / 2 && std::abs(inside.y) <= outline.height * movie_.h / 2;
    };
    const render::Outline* selected = outlineOf(session_.selection());
    if (selected != nullptr && contains(*selected)) return selected;
    const std::vector<render::Outline>& all = session_.stage().outlines();
    const auto top = std::find_if(all.rbegin(), all.rend(), contains);
    return top == all.rend() ? nullptr : &*top;
}

void PreviewView::drawSelection(Painter& p, const render::Outline& outline) {
    const Point middle = toScreen(outline.x, outline.y);
    const float w = outline.width * movie_.h / 2, h = outline.height * movie_.h / 2;
    Point corners[4] = {{-w, -h}, {w, -h}, {w, h}, {-w, h}};
    for (Point& corner : corners) {
        corner = turned(corner, outline.rotation);
        corner = {corner.x + middle.x, corner.y + middle.y};
    }
    for (int i = 0; i < 4; i++) p.canvas.line(corners[i], corners[(i + 1) % 4], color::bright, p.u(1.4f));

    // The corner that makes it larger and turns it stays within reach.
    const float side = p.u(kHandle);
    const Point at{std::clamp(corners[2].x, movie_.x + side / 2, movie_.right() - side / 2), std::clamp(corners[2].y, movie_.y + side / 2, movie_.bottom() - side / 2)};
    const Rect handle{at.x - side / 2, at.y - side / 2, side, side};
    p.canvas.fill(handle, color::bright, side / 2);
    p.icon(handle, Icon::Transform, color::background, 14);
    p.onDrag(handle.inset(-p.u(9), -p.u(9)), {.begin = [this, middle](Point) {
                                                   transform({});
                                                   start_.middle = middle;
                                               },
                                               .move = [this](Point to, Point delta) { turn({to.x - delta.x, to.y - delta.y}, to); },
                                               .end = [this](Point) { session_.release(); }});
}

// ---------------------------------------------------------------- fingers

void PreviewView::noteTouches(Painter& p, const Rect& rect) {
    p.onTouch(rect, [this](Point at) {
        const render::Outline* layer = hit(at);
        const timeline::ClipId clip = layer == nullptr ? timeline::ClipId::None : layer->clip;
        const bool again = clip != timeline::ClipId::None && clip == session_.selection();
        session_.select(clip);
        if (again && session_.selected()->as<timeline::TextContent>() != nullptr) edit_();
    });
    p.onDrag(rect, {.begin = [this](Point at) {
                        const render::Outline* layer = hit(at);
                        session_.select(layer == nullptr ? timeline::ClipId::None : layer->clip);
                        transform({});
                    },
                    .move = [this](Point, Point delta) { move(delta); },
                    .end = [this](Point) {
                        guideX_ = guideY_ = false;
                        session_.release();
                    }});
    p.touch.onPinch(rect, {.move = [this](const Pinch& pinch) {
                               if (session_.selected() == nullptr) {
                                   if (const render::Outline* layer = hit(pinch.from)) session_.select(layer->clip);
                               }
                               session_.tweak("pinch", [&](timeline::Clip& clip, Micros local) {
                                   timeline::Transform& t = clip.look.transform;
                                   t.scale.set(local, std::clamp(t.scale.at(local) * pinch.scale, kSmallest, kLargest));
                                   t.rotation.set(local, t.rotation.at(local) + pinch.turn);
                                   t.x.set(local, t.x.at(local) + (pinch.to.x - pinch.from.x) / movie_.h);
                                   t.y.set(local, t.y.at(local) + (pinch.to.y - pinch.from.y) / movie_.h);
                               });
                           },
                           .end = [this] {
                               session_.tweak("pinch", [](timeline::Clip& clip, Micros local) {
                                   timeline::Animated& rotation = clip.look.transform.rotation;
                                   if (const float straight = stickToQuarters(rotation.at(local)); straight != rotation.at(local)) rotation.set(local, straight);
                               });
                               session_.release();
                           }});
}

void PreviewView::transform(const std::function<void(timeline::Transform&, Micros)>& change) {
    const timeline::Clip* clip = session_.selected();
    if (clip == nullptr || clip->as<timeline::EffectContent>() != nullptr) return;
    const Micros local = session_.localTime(*clip);
    if (!change) {  // a finger came down
        const timeline::Transform& t = clip->look.transform;
        start_ = {t.x.at(local), t.y.at(local), t.scale.at(local), t.rotation.at(local), {}};
        return;
    }
    session_.drag([&, id = clip->id](timeline::Project& project) {
        change(project.clip(id)->look.transform, local);
        return Status::success();
    });
}

void PreviewView::move(Point delta) {
    float x = start_.x + delta.x / movie_.h, y = start_.y + delta.y / movie_.h;
    const bool middleX = std::abs(x) < kStickMove, middleY = std::abs(y) < kStickMove;
    if ((middleX && !guideX_) || (middleY && !guideY_)) session_.tools().phone.tick();
    guideX_ = middleX && session_.selected() != nullptr;
    guideY_ = middleY && session_.selected() != nullptr;
    if (middleX) x = 0;
    if (middleY) y = 0;
    transform([x, y](timeline::Transform& t, Micros local) {
        t.x.set(local, x);
        t.y.set(local, y);
    });
}

void PreviewView::turn(Point from, Point to) {
    const Point a{from.x - start_.middle.x, from.y - start_.middle.y}, b{to.x - start_.middle.x, to.y - start_.middle.y};
    const float before = std::max(std::hypot(a.x, a.y), 1.0f);
    const float scale = std::clamp(start_.scale * std::hypot(b.x, b.y) / before, kSmallest, kLargest);
    const float rotation = stickToQuarters(start_.rotation + degrees(std::remainder(std::atan2(b.y, b.x) - std::atan2(a.y, a.x), 2 * std::numbers::pi_v<float>)));
    transform([scale, rotation](timeline::Transform& t, Micros local) {
        t.scale.set(local, scale);
        t.rotation.set(local, rotation);
    });
}

}  // namespace claquete::ui
