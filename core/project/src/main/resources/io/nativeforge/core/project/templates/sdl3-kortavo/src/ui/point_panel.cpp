#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>

#include "edit/points.h"
#include "render/shape_source.h"
#include "studio/outlining.h"
#include "ui/panels.h"

namespace kortavo::ui::panels {
namespace {

using edit::Handle;
using edit::NodePlace;
using timeline::Clip;
using timeline::Contour;
using timeline::Node;
using timeline::ShapeContent;

constexpr float kReach = 24;       // of a finger, in units
constexpr float kOnTheWay = 16;    // so near to the outline, a new point lies on it
constexpr float kFine = 0.3f;      // how much slower than the finger the pad moves a point
constexpr float kMagnified = 4;
constexpr Color kShade{0, 0, 0, 150}, kUnderLine{40, 40, 40, 255};  // behind points and lines, which may lie on any picture
constexpr float kRoomy = 15;       // with less room for each point, those of the other contours are drawn small

float distance(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

// The points of a path, on the preview: to choose, move, add and take away; with a pad for small steps and a magnifier.
class PointPanel final : public ClipPanel {
public:
    explicit PointPanel(Desk& desk) : ClipPanel(desk) {
        session().pause();
        if (edit::exists(shape(), {0, 0})) chosen_ = {{0, 0}};
    }

    std::string_view title() const override { return contours_ ? "Contours" : adds_ ? "Tap where a new point goes" : "Edit points"; }
    float height() const override { return 330; }
    bool stillFits() const override { return ClipPanel::stillFits() && clip().as<ShapeContent>() != nullptr && shape().outline == "path"; }

    bool looksClosely() const override { return true; }

    bool onKey(Key key) override {
        if (key == Key::Back && (contours_ || adds_)) {
            contours_ = adds_ = false;
            return true;
        }
        if ((key == Key::Delete || key == Key::Backspace) && !chosen_.empty()) {
            remove();
            return true;
        }
        return false;
    }

    void draw(Painter& p, Rect rect) override {
        forget();
        drawTools(p, rect.cutTop(p.u(40)));
        rect.cutTop(p.u(4));
        if (contours_) return drawContours(p, rect);
        drawEasings(p, rect);
        if (!chosen_.empty()) drawRound(p, rect.cutBottom(p.u(Column::kRow)));
        rect.cutBottom(p.u(4));
        const Rect lens = rect.cutRight(std::min(rect.h, rect.w * 0.45f));
        rect.cutRight(p.u(8));
        drawPad(p, rect);
        drawLens(p, lens);
    }

    void drawOver(Painter& p, const Rect& movie) override {
        forget();
        if (!look(p, movie)) return;
        drawPath(p, view_, false);
        p.onTouch(movie, [this](Point at) { tap(at); });
        p.onDrag(movie, {.begin = [this](Point at) { take(at); }, .move = [this](Point at, Point delta) { drag(at, delta); }, .end = [this](Point) { letGo(); }});
        if (box_) {
            const Rect box = *box_;
            p.canvas.fill(box, color::accent.withAlpha(0.18f), 0);
            p.canvas.outline(box, color::accent, 0, p.u(1));
        }
    }

private:
    // From places of the shape to the screen: turned, scaled and mirrored as the clip is.
    struct View {
        Point middle;
        float acrossX = 1, acrossY = 0, downX = 0, downY = 1;  // where one canvas height to the right and down leads
        Point half;                                             // half the size of the shape

        Point heights(Point p) const { return {middle.x + p.x * acrossX + p.y * downX, middle.y + p.x * acrossY + p.y * downY}; }
        Point place(float x, float y) const { return heights({x * half.x, y * half.y}); }
        // A way on the screen as one of the shape.
        Point inverse(Point way) const {
            const float d = acrossX * downY - downX * acrossY;
            if (std::fabs(d) < 1e-9f) return {};
            return {(way.x * downY - way.y * downX) / d / half.x, (way.y * acrossX - way.x * acrossY) / d / half.y};
        }
        View magnified(float times, Point from, Point to) const {
            View view = *this;
            view.middle = {to.x + (middle.x - from.x) * times, to.y + (middle.y - from.y) * times};
            for (float* way : {&view.acrossX, &view.acrossY, &view.downX, &view.downY}) *way *= times;
            return view;
        }
    };

    const ShapeContent& shape() const { return *clip().as<ShapeContent>(); }
    const Node& nodeAt(NodePlace place) const { return shape().path[place.contour].nodes[place.node]; }
    timeline::Point half() const { return {std::max(shape().width.at(local()), 0.002f) / 2, std::max(shape().height.at(local()), 0.002f) / 2}; }
    std::vector<NodePlace> chosen() const { return {chosen_.begin(), chosen_.end()}; }

    void change(const std::string& what, const std::function<void(ShapeContent&, Micros)>& change) const {
        session().tweak(what, [&](Clip& c, Micros at) { change(*c.as<ShapeContent>(), at); });
    }
    void changeOnce(const std::function<void(ShapeContent&, Micros)>& change) const {
        this->change("points", change);
        session().release();
    }

    // Points that undo has taken away.
    void forget() {
        std::erase_if(chosen_, [this](NodePlace place) { return !edit::exists(shape(), place); });
        if (contour_ >= shape().path.size()) contour_ = 0;
    }

    void choose(NodePlace place) {
        chosen_ = {place};
        contour_ = place.contour;
    }

    // ---------------------------------------------------------------- the tools

    void drawTools(Painter& p, Rect bar) {
        const float width = bar.w / 9;
        const bool any = !chosen_.empty();
        const auto tool = [&](Icon icon, bool enabled, Painter::Action action, bool on = false, Color ink = color::text) {
            const Rect place = bar.cutLeft(width);
            if (on) p.canvas.fill(place.centered(p.u(34)), color::raised, p.u(radius::medium));
            p.iconButton(place, icon, std::move(action), on ? color::accent : ink, enabled);
        };
        const bool smooth = any && std::all_of(chosen_.begin(), chosen_.end(), [this](NodePlace place) { return nodeAt(place).smooth; });
        tool(Icon::Contour, true, [this] { contours_ = !contours_; }, contours_);
        tool(Icon::Add, true, [this] {
            adds_ = !adds_;
            contours_ = false;
        }, adds_);
        tool(Icon::Delete, any, [this] { remove(); }, false, any ? color::danger : color::faint);
        tool(smooth ? Icon::Corner : Icon::Smooth, any, [this, smooth] { changeOnce([&](ShapeContent& s, Micros) { edit::setSmooth(s, chosen(), !smooth, half()); }); });
        tool(Icon::Select, true, [this] { chooseContour(); });
        tool(Icon::Back, true, [this] { step(-1); });
        tool(Icon::Previous, true, [this] { goToKey(-1); });
        const bool isKey = edit::hasKey(shape(), local());
        tool(isKey ? Icon::KeyframeOn : Icon::Keyframe, true, [this, isKey] { changeOnce([isKey](ShapeContent& s, Micros at) { edit::setKey(s, at, !isKey); }); }, false,
             edit::isMoving(shape()) ? color::key : color::text);
        tool(Icon::Next, true, [this] { goToKey(1); });
    }

    void remove() {
        changeOnce([this](ShapeContent& s, Micros) {
            ShapeContent left = s;
            edit::removeNodes(left, chosen());
            if (!left.path.empty()) s = std::move(left);
        });
        chosen_.clear();
    }

    // All points of the contour, or everything when they are chosen already.
    void chooseContour() {
        const auto add = [this](size_t contour) {
            for (size_t i = 0; i < shape().path[contour].nodes.size(); i++) chosen_.insert({contour, i});
        };
        const size_t before = chosen_.size();
        chosen_.clear();
        add(contour_);
        if (chosen_.size() != before) return;
        for (size_t i = 0; i < shape().path.size(); i++) add(i);
        if (chosen_.size() == before) chosen_.clear();
    }

    void step(int by) {
        const size_t count = shape().path[contour_].nodes.size();
        const size_t now = chosen_.empty() ? 0 : chosen_.begin()->node;
        choose({contour_, (now + count + static_cast<size_t>(by + static_cast<int>(count))) % count});
    }

    void goToKey(int direction) const {
        const std::vector<Micros> times = edit::keyTimes(shape());
        std::optional<Micros> to;
        for (const Micros time : times) {
            if (direction < 0 && time < local() - timeline::kKeyframeReach) to = time;
            if (direction > 0 && time > local() + timeline::kKeyframeReach && !to) to = time;
        }
        if (to) session().seek(clip().start + std::min(*to, clip().duration - 1));
        else if (times.empty()) session().say("Tap the diamond, go to another moment and move points: the form changes from one to the other");
    }

    // How the form changes from one keyframe to the next, while the playhead is between two.
    void drawEasings(Painter& p, Rect& rect) {
        const timeline::Keyframe* key = shape().path.empty() ? nullptr : shape().path.front().nodes.front().x.segmentAt(local());
        if (key == nullptr) return;
        std::vector<std::string_view> names;
        int current = -1;
        for (const timeline::EasingEntry& entry : timeline::easings()) {
            if (entry.easing == key->easing) current = static_cast<int>(names.size());
            names.push_back(entry.label);
        }
        p.chips(rect.cutTop(p.u(32)), names, current, easings_, [this](int i) {
            changeOnce([i](ShapeContent& s, Micros at) { edit::setEasing(s, at, timeline::easings()[static_cast<size_t>(i)].easing); });
        });
        rect.cutTop(p.u(4));
    }

    void drawRound(Painter& p, const Rect& rect) {
        const Node& node = nodeAt(*chosen_.begin());
        const float value = node.round.at(local());
        if (node.smooth) p.label(rect, "A curved point. Move its two handles on the picture", Font::Small, color::muted);
        else tune(p, rect, "Round", value, {0, 0.5f, 0}, percent(value * 2), [this](Clip& c, Micros at, float to) { edit::setRound(*c.as<ShapeContent>(), chosen(), at, to); });
    }

    // ---------------------------------------------------------------- the contours

    void drawContours(Painter& p, Rect rect) {
        p.button(rect.cutBottom(p.u(40)).inset(0, p.u(2)), "Add contour", [this] {
            std::optional<size_t> added;
            changeOnce([&](ShapeContent& s, Micros) { added = edit::addContour(s, half()); });
            if (added) takeContour(*added);
        }, ButtonStyle::Accent, Icon::Add);
        Column rows(p, rect, list_, listLength_);
        for (size_t i = 0; i < shape().path.size(); i++) {
            const Contour& contour = shape().path[i];
            Rect row = rows.row(42).inset(0, p.u(2));
            if (!p.visible(row)) continue;
            p.canvas.fill(row, color::raised, p.u(radius::medium));
            if (i == contour_) p.canvas.outline(row, color::accent, p.u(radius::medium), p.u(1.5f));
            p.onTap(row, [this, i] { takeContour(i); });
            row.cutLeft(p.u(12));
            const auto button = [&](Icon icon, Painter::Action action, Color ink = color::text) { p.iconButton(row.cutRight(p.u(38)), icon, std::move(action), ink); };
            button(Icon::Delete, [this, i] {
                if (shape().path.size() == 1) return session().say("A form needs one contour");
                changeOnce([i](ShapeContent& s, Micros) { edit::removeContour(s, i); });
                chosen_.clear();
            }, color::danger);
            button(Icon::Duplicate, [this, i] {
                std::optional<size_t> copy;
                changeOnce([&](ShapeContent& s, Micros) { copy = edit::duplicateContour(s, i); });
                if (copy) takeContour(*copy);
            });
            button(contour.closed ? Icon::Link : Icon::Unlink, [this, i] { changeOnce([i](ShapeContent& s, Micros) { s.path[i].closed = !s.path[i].closed; }); });
            p.label(row, "Contour " + std::to_string(i + 1) + "  ·  " + std::to_string(contour.nodes.size()) + " points" + (contour.closed ? "" : ", open"));
        }
    }

    void takeContour(size_t contour) {
        chosen_.clear();
        contour_ = contour;
        for (size_t i = 0; i < shape().path[contour].nodes.size(); i++) chosen_.insert({contour, i});
    }

    // ---------------------------------------------------------------- pad and magnifier

    void drawPad(Painter& p, const Rect& rect) {
        p.canvas.fill(rect, color::raised, p.u(radius::large));
        const std::string_view hint = chosen_.empty() ? "Tap a point on the picture, or draw a box around some" : chosen_.size() == 1 ? "Swipe here to move the point in small steps" : "Swipe here to move the points in small steps";
        p.paragraph(rect.inset(p.u(14), p.u(14)), hint, Font::Small, color::muted);
        p.onDrag(rect, {.begin = [this](Point) { gone_ = {}; },
                        .move = [this](Point, Point delta) {
                            const Point way = view_.inverse({(delta.x - gone_.x) * kFine, (delta.y - gone_.y) * kFine});
                            gone_ = delta;
                            change("move points", [&](ShapeContent& s, Micros at) { edit::moveNodes(s, chosen(), at, {way.x, way.y}); });
                        },
                        .end = [this](Point) { session().release(); }});
    }

    void drawLens(Painter& p, const Rect& rect) {
        const Painter::Clipped clipped = p.clip(rect);
        p.canvas.fill(rect, color::stage, 0);
        const Point from = focus(), to = rect.center();
        const Rect large{to.x + (movie_.x - from.x) * kMagnified, to.y + (movie_.y - from.y) * kMagnified, movie_.w * kMagnified, movie_.h * kMagnified};
        if (const unsigned texture = session().stage().texture(); texture != 0) p.canvas.movie(texture, large);
        drawPath(p, view_.magnified(kMagnified, from, to), true, rect);
        p.canvas.outline(rect, color::line, 0, p.u(1));
    }

    // What the magnifier looks at.
    Point focus() const {
        if (held_ && heldHandle_) return handlePlace(view_, *held_, *heldHandle_);
        if (held_) return nodePlace(view_, *held_);
        return chosen_.empty() ? view_.middle : nodePlace(view_, *chosen_.begin());
    }

    // ---------------------------------------------------------------- on the preview

    // Notes where the shape is now. False when it is not on the picture.
    bool look(Painter& p, const Rect& movie) {
        movie_ = movie;
        unit_ = p.u(1);
        const render::FramePlan plan = render::planFrame(session().project(), session().shownTime());
        for (const render::Step& step : plan.steps) {
            const auto* drawn = std::get_if<render::DrawLayer>(&step);
            if (drawn == nullptr || drawn->layer.clip != clip().id) continue;
            const render::Layer& layer = drawn->layer;
            const float angle = layer.rotation * std::numbers::pi_v<float> / 180, size = layer.scale * movie.h, x = layer.flipX ? -size : size, y = layer.flipY ? -size : size;
            view_ = {{movie.center().x + layer.x * movie.h, movie.center().y + layer.y * movie.h}, std::cos(angle) * x, std::sin(angle) * x, -std::sin(angle) * y, std::cos(angle) * y, {half().x, half().y}};
            return true;
        }
        return false;
    }

    Point nodePlace(const View& view, NodePlace place) const { return view.place(nodeAt(place).x.at(local()), nodeAt(place).y.at(local())); }
    Point handlePlace(const View& view, NodePlace place, Handle handle) const {
        const Node& node = nodeAt(place);
        const bool isOut = handle == Handle::Out;
        return view.place(node.x.at(local()) + (isOut ? node.outX : node.inX).at(local()), node.y.at(local()) + (isOut ? node.outY : node.inY).at(local()));
    }
    bool hasHandle(NodePlace place, Handle handle) const {
        const Point at = handlePlace(view_, place, handle);
        return distance(at, nodePlace(view_, place)) > 0.5f;
    }

    void drawPath(Painter& p, const View& view, bool isLens, std::optional<Rect> window = std::nullopt) const {
        const auto seen = [&](Point a, Point b) {
            return !window || (std::max(a.x, b.x) >= window->x && std::min(a.x, b.x) <= window->right() && std::max(a.y, b.y) >= window->y && std::min(a.y, b.y) <= window->bottom());
        };
        const auto drawLines = [&](float thickness, const std::function<Color(size_t contour)>& ink) {
            for (size_t c = 0; c < shape().path.size(); c++) {
                const render::Way way = render::wayOf(shape().path[c], local(), half().x * 2, half().y * 2);
                for (size_t i = 1; i < way.points.size(); i++) {
                    const Point a = view.heights({way.points[i - 1].x, way.points[i - 1].y}), b = view.heights({way.points[i].x, way.points[i].y});
                    if (seen(a, b)) p.canvas.line(a, b, ink(c), p.u(thickness));
                }
            }
        };
        drawLines(3, [](size_t) { return kUnderLine; });
        drawLines(1.4f, [this](size_t contour) { return contour == contour_ ? color::accent : color::onPicture; });
        const bool many = !isLens && tight();
        for (size_t c = 0; c < shape().path.size(); c++) {
            const Contour& contour = shape().path[c];
            for (size_t i = 0; i < contour.nodes.size(); i++) {
                const NodePlace place{c, i};
                const Point at = nodePlace(view, place);
                if (!seen(at, at)) continue;
                const bool on = chosen_.contains(place);
                if (on && chosen_.size() <= 2) {
                    for (const Handle handle : {Handle::In, Handle::Out}) {
                        if (!hasHandle(place, handle)) continue;
                        const Point end = handlePlace(view, place, handle);
                        p.canvas.line(at, end, color::key, p.u(1.2f));
                        p.canvas.fill({end.x - p.u(4), end.y - p.u(4), p.u(8), p.u(8)}, color::key, p.u(4));
                    }
                }
                const float side = p.u(on ? 10 : many && c != contour_ ? 2.5f : 6.5f);
                const Rect mark{at.x - side / 2, at.y - side / 2, side, side};
                const float edge = p.u(many ? 0.8f : 1.2f);
                p.canvas.fill(mark.inset(-edge, -edge), kShade, contour.nodes[i].smooth ? side / 2 + edge : p.u(2.5f));
                p.canvas.fill(mark, on ? color::accent : color::onPicture, contour.nodes[i].smooth ? side / 2 : p.u(1.5f));
            }
        }
    }

    // Whether the points lie so close on the preview that they would cover the form.
    bool tight() const {
        float length = 0;
        for (const Contour& contour : shape().path) {
            const render::Way way = render::wayOf(contour, local(), half().x * 2, half().y * 2);
            for (size_t i = 1; i < way.points.size(); i++) length += distance(view_.heights({way.points[i - 1].x, way.points[i - 1].y}), view_.heights({way.points[i].x, way.points[i].y}));
        }
        return length < kRoomy * unit_ * static_cast<float>(edit::nodeCount(shape()));
    }

    std::optional<NodePlace> nearestNode(Point at) const {
        std::optional<NodePlace> best;
        float nearest = kReach * unit_;
        for (size_t c = 0; c < shape().path.size(); c++) {
            for (size_t i = 0; i < shape().path[c].nodes.size(); i++) {
                const NodePlace place{c, i};
                // One that is chosen already is meant rather than its neighbour.
                const float d = distance(at, nodePlace(view_, place)) * (chosen_.contains(place) ? 0.6f : 1);
                if (d < nearest) {
                    nearest = d;
                    best = place;
                }
            }
        }
        return best;
    }

    void tap(Point at) {
        if (adds_) return add(at);
        if (const auto place = nearestNode(at)) choose(*place);
        else chosen_.clear();
    }

    // On the outline when the finger is near it; or a new end of the way.
    void add(Point at) {
        struct Found {
            NodePlace after;
            float part, distance;
        };
        std::optional<Found> found;
        for (size_t c = 0; c < shape().path.size(); c++) {
            const render::Way way = render::wayOf(shape().path[c], local(), half().x * 2, half().y * 2);
            for (size_t i = 1; i < way.points.size(); i++) {
                if (way.from[i] != way.from[i - 1]) continue;
                const Point a = view_.heights({way.points[i - 1].x, way.points[i - 1].y}), b = view_.heights({way.points[i].x, way.points[i].y});
                const Point edge{b.x - a.x, b.y - a.y};
                const float t = std::clamp(((at.x - a.x) * edge.x + (at.y - a.y) * edge.y) / std::max(edge.x * edge.x + edge.y * edge.y, 1e-6f), 0.0f, 1.0f);
                const float d = distance(at, {a.x + edge.x * t, a.y + edge.y * t});
                if (d > kOnTheWay * unit_ || (found && d >= found->distance)) continue;
                const auto first = std::find(way.from.begin(), way.from.end(), way.from[i]) - way.from.begin(), steps = std::count(way.from.begin(), way.from.end(), way.from[i]) - 1;
                found = Found{{c, way.from[i]}, (static_cast<float>(static_cast<std::ptrdiff_t>(i) - 1 - first) + t) / static_cast<float>(steps), d};
            }
        }
        std::optional<NodePlace> added;
        changeOnce([&](ShapeContent& s, Micros) {
            if (found) {
                added = edit::insertNode(s, found->after, std::clamp(found->part, 0.02f, 0.98f));
                return;
            }
            const Point way = view_.inverse({at.x - view_.middle.x, at.y - view_.middle.y});
            const NodePlace after = chosen_.empty() ? NodePlace{contour_, s.path[contour_].nodes.size() - 1} : *chosen_.begin();
            added = edit::addNode(s, after, {way.x, way.y});
        });
        if (added) choose(*added);
        else session().say("This form cannot have more points");
    }

    // ---------------------------------------------------------------- a finger that moves

    void take(Point at) {
        gone_ = {};
        held_.reset();
        heldHandle_.reset();
        box_.reset();
        if (adds_) return;
        if (chosen_.size() <= 2) {
            float nearest = kReach * unit_;
            for (const NodePlace place : chosen_) {
                for (const Handle handle : {Handle::In, Handle::Out}) {
                    const float d = distance(at, handlePlace(view_, place, handle));
                    if (!hasHandle(place, handle) || d >= nearest) continue;
                    nearest = d;
                    held_ = place;
                    heldHandle_ = handle;
                }
                if (heldHandle_ && distance(at, nodePlace(view_, place)) < nearest) {
                    held_ = place;
                    heldHandle_.reset();
                    nearest = distance(at, nodePlace(view_, place));
                }
            }
        }
        if (held_) {
            if (heldHandle_) {
                const Node& node = nodeAt(*held_);
                const bool isOut = *heldHandle_ == Handle::Out;
                start_ = {(isOut ? node.outX : node.inX).at(local()), (isOut ? node.outY : node.inY).at(local())};
            }
            return;
        }
        held_ = nearestNode(at);
        if (held_) {
            if (!chosen_.contains(*held_)) choose(*held_);
        } else {
            box_ = Rect{at.x, at.y, 0, 0};
            corner_ = at;
        }
    }

    void drag(Point at, Point delta) {
        if (box_) {
            box_ = Rect{std::min(at.x, corner_.x), std::min(at.y, corner_.y), std::fabs(at.x - corner_.x), std::fabs(at.y - corner_.y)};
            return;
        }
        if (!held_ || !edit::exists(shape(), *held_)) return;
        if (heldHandle_) {
            const Point way = view_.inverse(delta);
            change("move handle", [&](ShapeContent& s, Micros time) { edit::moveHandle(s, *held_, *heldHandle_, time, {start_.x + way.x, start_.y + way.y}, half()); });
            return;
        }
        const Point way = view_.inverse({delta.x - gone_.x, delta.y - gone_.y});
        gone_ = delta;
        change("move points", [&](ShapeContent& s, Micros time) { edit::moveNodes(s, chosen(), time, {way.x, way.y}); });
    }

    void letGo() {
        if (box_) {
            chosen_.clear();
            for (size_t c = 0; c < shape().path.size(); c++) {
                for (size_t i = 0; i < shape().path[c].nodes.size(); i++) {
                    if (box_->contains(nodePlace(view_, {c, i}))) chosen_.insert({c, i});
                }
            }
            if (!chosen_.empty()) contour_ = chosen_.begin()->contour;
        }
        box_.reset();
        held_.reset();
        heldHandle_.reset();
        session().release();
    }

    std::set<NodePlace> chosen_;
    size_t contour_ = 0;  // the one being worked on
    bool adds_ = false, contours_ = false;
    Scroll easings_, list_;
    float listLength_ = 0;
    View view_;
    Rect movie_;
    float unit_ = 1;
    // While a finger moves.
    std::optional<NodePlace> held_;
    std::optional<Handle> heldHandle_;
    std::optional<Rect> box_;
    Point corner_, gone_;
    timeline::Point start_;
};

}  // namespace

void editPoints(Desk& desk) {
    const auto open = [&desk, life = desk.session().life()] {
        if (life.expired()) return;
        if (const Status status = studio::toPath(desk.session()); !status.ok()) desk.session().say(status);
        else desk.open(std::make_unique<PointPanel>(desk));
    };
    const Clip* clip = desk.session().selected();
    if (clip == nullptr) return;
    if (clip->as<timeline::TextContent>() == nullptr) return open();
    desk.host().ask(Dialog::confirm("Convert to outline?", "The letters become a form with points to move. The text can then no longer be written. Undo brings it back.", "Convert", open));
}

}  // namespace kortavo::ui::panels
