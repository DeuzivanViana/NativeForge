#include "storage/project_json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <nlohmann/json.hpp>
#include <set>
#include <type_traits>

#include "base/text.h"

namespace kortavo::storage {
namespace {

using namespace timeline;
using Json = nlohmann::json;

constexpr int kVersion = 2;
constexpr size_t kMostDrawn = 2000;
constexpr Micros kLongest = 24 * 3600 * kSecond;

// Every struct has one list of its fields, `describe`, that is used in both directions: Writer and Reader take the same
// calls. A new field is one line there.
class Writer {
public:
    explicit Writer(Json& json) : json_(json) {}

    template <typename T>
    void operator()(const char* name, const T& value) {
        json_[name] = write(value);
    }

    template <typename T>
    static Json write(const T& value);

private:

    Json& json_;
};

class Reader {
public:
    explicit Reader(const Json& json) : json_(json) {}

    template <typename T>
    void operator()(const char* name, T& value) {
        if (!json_.is_object()) return;
        if (const auto found = json_.find(name); found != json_.end()) read(*found, value);
    }

    template <typename T>
    static void read(const Json& json, T& value);

private:
    const Json& json_;
};

template <typename Fields, typename T>
concept Is = std::is_same_v<std::remove_const_t<Fields>, T>;

// ---------------------------------------------------------------- the fields

template <typename V> void describe(V& v, Is<Keyframe> auto& k) { v("at", k.at); v("value", k.value); v("easing", k.easing); }
template <typename V> void describe(V& v, Is<Easing> auto& e) { v("kind", e.kind); v("x1", e.x1); v("y1", e.y1); v("x2", e.x2); v("y2", e.y2); }
template <typename V> void describe(V& v, Is<Point> auto& p) { v("x", p.x); v("y", p.y); }
template <typename V> void describe(V& v, Is<Crop> auto& c) { v("left", c.left); v("top", c.top); v("right", c.right); v("bottom", c.bottom); }
template <typename V> void describe(V& v, Is<Styled> auto& s) { v("id", s.id); v("amount", s.amount); }
template <typename V> void describe(V& v, Is<StyledOf<Animated>> auto& s) { v("id", s.id); v("amount", s.amount); }
template <typename V> void describe(V& v, Is<TimedWord> auto& w) { v("text", w.text); v("start", w.start); v("end", w.end); }
template <typename V> void describe(V& v, Is<EffectContent> auto&) { (void)v; }

template <typename V>
void describe(V& v, Is<Transform> auto& t) {
    v("x", t.x); v("y", t.y); v("scale", t.scale); v("rotation", t.rotation); v("opacity", t.opacity);
    v("tiltX", t.tiltX); v("tiltY", t.tiltY); v("blur", t.blur); v("flipX", t.flipX); v("flipY", t.flipY);
}

template <typename V>
void describe(V& v, Is<AdjustmentsOf<Animated>> auto& a) {
    v("exposure", a.exposure); v("contrast", a.contrast); v("saturation", a.saturation); v("temperature", a.temperature);
    v("tint", a.tint); v("highlights", a.highlights); v("shadows", a.shadows); v("fade", a.fade);
    v("vignette", a.vignette); v("sharpness", a.sharpness); v("grain", a.grain);
}

template <typename V>
void describe(V& v, Is<MaskOf<Animated>> auto& m) {
    v("shape", m.shape); v("x", m.x); v("y", m.y); v("size", m.size); v("rotation", m.rotation); v("feather", m.feather); v("inverted", m.inverted);
}

template <typename V>
void describe(V& v, Is<ChromaKey> auto& c) { v("on", c.on); v("color", c.color); v("reach", c.reach); v("softness", c.softness); }

template <typename V>
void describe(V& v, Is<Motion> auto& m) { v("in", m.in); v("out", m.out); v("loop", m.loop); v("inTime", m.inTime); v("outTime", m.outTime); }

template <typename V>
void describe(V& v, Is<EffectUse> auto& e) {
    v("id", e.id); v("on", e.on); v("amount", e.amount); v("dials", e.dials); v("color", e.color); v("from", e.from); v("to", e.to);
}

template <typename V>
void describe(V& v, Is<Look> auto& l) {
    v("transform", l.transform); v("crop", l.crop); v("adjust", l.adjust); v("filter", l.filter); v("effects", l.effects);
    v("mask", l.mask); v("chroma", l.chroma); v("blend", l.blend); v("motion", l.motion);
}

template <typename V>
void describe(V& v, Is<MediaContent> auto& m) {
    v("asset", m.asset); v("sourceStart", m.sourceStart); v("speed", m.speed); v("keepPitch", m.keepPitch); v("frozen", m.frozen); v("steady", m.steady);
}

template <typename V>
void describe(V& v, Is<TextStyle> auto& s) {
    v("font", s.font); v("size", s.size); v("bold", s.bold); v("italic", s.italic); v("uppercase", s.uppercase); v("color", s.color);
    v("outline", s.outline); v("outlineColor", s.outlineColor); v("shadow", s.shadow); v("box", s.box); v("highlight", s.highlight);
    v("align", s.align); v("lineSpacing", s.lineSpacing);
}

template <typename V>
void describe(V& v, Is<TextContent> auto& t) { v("text", t.text); v("style", t.style); v("karaoke", t.karaoke); v("words", t.words); }

template <typename V>
void describe(V& v, Is<Contour> auto& c) { v("closed", c.closed); v("nodes", c.nodes); }

template <typename V>
void describe(V& v, Is<ShapeContent> auto& s) {
    v("outline", s.outline); v("dials", s.dials); v("drawn", s.drawn); v("path", s.path); v("width", s.width); v("height", s.height); v("corner", s.corner);
    v("fill", s.fill); v("color", s.color); v("second", s.second); v("gradient", s.gradient);
    v("stroke", s.stroke); v("strokeColor", s.strokeColor); v("trimFrom", s.trimFrom); v("trimTo", s.trimTo); v("trimShift", s.trimShift); v("dash", s.dash);
    v("glow", s.glow); v("copies", s.copies); v("stepX", s.stepX); v("stepY", s.stepY); v("stepTurn", s.stepTurn); v("stepScale", s.stepScale);
    v("stepOpacity", s.stepOpacity); v("around", s.around);
}

template <typename V>
void describe(V& v, Is<BackdropContent> auto& b) { v("pattern", b.pattern); v("first", b.first); v("second", b.second); }

template <typename V>
void describe(V& v, Is<Sound> auto& s) { v("volume", s.volume); v("fadeIn", s.fadeIn); v("fadeOut", s.fadeOut); v("muted", s.muted); v("beats", s.beats); }

template <typename V>
void describe(V& v, Is<Clip> auto& c) {
    v("id", c.id); v("start", c.start); v("duration", c.duration); v("content", c.content); v("look", c.look); v("sound", c.sound);
    v("transition", c.transition); v("transitionTime", c.transitionTime);
}

template <typename V>
void describe(V& v, Is<Asset> auto& a) {
    v("id", a.id); v("kind", a.kind); v("path", a.path); v("name", a.name); v("duration", a.duration); v("width", a.width);
    v("height", a.height); v("hasAudio", a.hasAudio); v("reversedOf", a.reversedOf); v("reversedStart", a.reversedStart); v("motion", a.motion);
}

template <typename V>
void describe(V& v, Is<Track> auto& t) { v("id", t.id); v("kind", t.kind); v("hidden", t.hidden); v("muted", t.muted); v("language", t.language); v("clips", t.clips); }

template <typename V>
void describe(V& v, Is<Canvas> auto& c) { v("ratioWidth", c.ratioWidth); v("ratioHeight", c.ratioHeight); v("background", c.background); v("fill", c.fill); v("blur", c.blur); }

template <typename V>
void describe(V& v, Is<Project> auto& p) {
    v("name", p.name); v("canvas", p.canvas); v("linked", p.linked); v("markers", p.markers); v("nextId", p.nextId); v("assets", p.assets); v("tracks", p.tracks);
}

// ---------------------------------------------------------------- values

template <typename T> struct IsVector : std::false_type {};
template <typename T> struct IsVector<std::vector<T>> : std::true_type {};

// The order of Content's kinds; the names are what the file has.
constexpr const char* kContentNames[] = {"media", "text", "shape", "backdrop", "effect"};
static_assert(std::size(kContentNames) == std::variant_size_v<Content>);

// The last value of each enum that a file may hold: anything over it is not one.
constexpr int lastOf(Easing::Kind) { return static_cast<int>(Easing::Kind::Elastic); }
constexpr int lastOf(Fill) { return static_cast<int>(Fill::Radial); }
constexpr int lastOf(MaskShape) { return static_cast<int>(MaskShape::Star); }
constexpr int lastOf(Blend) { return static_cast<int>(Blend::Lighten); }
constexpr int lastOf(Align) { return static_cast<int>(Align::Right); }
constexpr int lastOf(Karaoke) { return static_cast<int>(Karaoke::Grow); }
constexpr int lastOf(AssetKind) { return static_cast<int>(AssetKind::Audio); }
constexpr int lastOf(TrackKind) { return static_cast<int>(TrackKind::Audio); }

template <typename T>
constexpr bool kIsId = std::is_same_v<T, ClipId> || std::is_same_v<T, AssetId> || std::is_same_v<T, TrackId>;

// Thousands of numbers, so they are written short: three whole ones for each point.
constexpr float kPathScale = 100'000;

Json writePath(const SharedPath& motion) {
    if (!motion) return nullptr;
    Json points = Json::array();
    for (const Shift& shift : motion->points) {
        for (const float value : {shift.x, shift.y, shift.turn}) points.push_back(std::lround(value * kPathScale));
    }
    return {{"from", motion->from}, {"step", motion->step}, {"points", std::move(points)}};
}

void readPath(const Json& json, SharedPath& motion) {
    if (!json.is_object() || !json.contains("points") || !json["points"].is_array()) return;
    MotionPath path;
    path.from = json.value("from", Micros{0});
    path.step = json.value("step", path.step);
    const Json& points = json["points"];
    if (path.step <= 0 || !std::all_of(points.begin(), points.end(), [](const Json& number) { return number.is_number(); })) return;
    const auto at = [&](size_t i) { return points[i].get<float>() / kPathScale; };
    for (size_t i = 0; i + 2 < points.size(); i += 3) path.points.push_back({at(i), at(i + 1), at(i + 2)});
    if (!path.points.empty()) motion.path = std::make_shared<const MotionPath>(std::move(path));
}

// Hundreds of these too: a list, in the order of forEachNumber(), with 1 at the end when it is smooth.
Json writeNode(const Node& node) {
    Json list = Json::array();
    timeline::forEachNumber(const_cast<Node&>(node), [&](const Animated& value) { list.push_back(Writer::write(value)); });
    list.push_back(node.smooth ? 1 : 0);
    return list;
}

template <typename T>
Json Writer::write(const T& value) {
    if constexpr (std::is_arithmetic_v<T> || std::is_same_v<T, std::string>) {
        return value;
    } else if constexpr (std::is_enum_v<T>) {
        return static_cast<std::underlying_type_t<T>>(value);
    } else if constexpr (std::is_same_v<T, SharedPath>) {
        return writePath(value);
    } else if constexpr (std::is_same_v<T, Node>) {
        return writeNode(value);
    } else if constexpr (std::is_same_v<T, Color>) {
        return value.packed();
    } else if constexpr (std::is_same_v<T, Animated>) {
        if (!value.isAnimated()) return value.base();
        return write(value.keys());
    } else if constexpr (IsVector<T>::value || std::is_same_v<T, std::array<Animated, 3>>) {
        Json list = Json::array();
        for (const auto& item : value) list.push_back(write(item));
        return list;
    } else if constexpr (std::is_same_v<T, Content>) {
        Json json = std::visit([](const auto& kind) { return write(kind); }, value);
        json["kind"] = kContentNames[value.index()];
        return json;
    } else {
        Json json = Json::object();
        Writer writer(json);
        describe(writer, value);
        return json;
    }
}

// Shapes of the first version had a name and a color.
struct FirstShape {
    std::string_view name, outline;
    float dials[3];
    float corner, stroke;  // with a stroke there is no fill
};
constexpr FirstShape kFirstShapes[] = {
    {"heart", "heart", {}, 0, 0},           {"star", "star", {5, 0.55f, 0}, 0, 0},     {"circle", "ellipse", {1}, 0, 0},        {"ring", "ellipse", {1}, 0, 0.12f},
    {"square", "rectangle", {}, 0.2f, 0},   {"frame", "rectangle", {}, 0.15f, 0.07f},  {"arrow", "arrow", {0.8f, 0.36f}, 0, 0}, {"line", "line", {}, 0, 0.08f},
    {"bubble", "bubble", {-0.35f}, 0.3f, 0}, {"burst", "star", {14, 0.25f, 0}, 0.1f, 0}, {"bolt", "bolt", {}, 0, 0},              {"check", "check", {}, 0, 0.16f},
};

void readFirstShape(const Json& json, ShapeContent& shape) {
    const auto name = json.find("shape");
    if (name == json.end() || !name->is_string()) return;
    for (const FirstShape& first : kFirstShapes) {
        if (first.name != name->get<std::string>()) continue;
        shape.outline = first.outline;
        std::copy(std::begin(first.dials), std::end(first.dials), shape.dials.begin());
        shape.corner = first.corner;
        shape.stroke = first.stroke;
        if (first.stroke > 0) shape.fill = Fill::None;
        shape.strokeColor = shape.color;
    }
}

// A clip had only one effect once.
void readFirstEffect(const Json& json, Look& look) {
    if (!json.is_object() || !json.contains("effect")) return;
    StyledOf<Animated> first;
    Reader::read(json["effect"], first);
    if (!first.id.empty()) look.effects.push_back({.id = first.id, .on = true, .amount = first.amount});
}

template <size_t I = 0>
void readContent(const Json& json, const std::string& kind, Content& content) {
    if constexpr (I < std::variant_size_v<Content>) {
        if (kind == kContentNames[I]) Reader::read(json, content.emplace<I>());
        else readContent<I + 1>(json, kind, content);
    }
}

template <typename T>
void Reader::read(const Json& json, T& value) {
    if constexpr (std::is_same_v<T, bool>) {
        if (json.is_boolean()) value = json.get<bool>();
    } else if constexpr (std::is_arithmetic_v<T>) {
        if (json.is_number()) value = json.get<T>();
        if constexpr (std::is_floating_point_v<T>) {
            if (!std::isfinite(value)) value = 0;
        }
    } else if constexpr (std::is_same_v<T, std::string>) {
        if (json.is_string()) value = json.get<std::string>();
    } else if constexpr (kIsId<T>) {
        if (json.is_number_unsigned()) value = static_cast<T>(json.get<uint32_t>());
    } else if constexpr (std::is_enum_v<T>) {
        if (json.is_number_integer() && json.get<int64_t>() >= 0 && json.get<int64_t>() <= lastOf(T{})) value = static_cast<T>(json.get<int>());
    } else if constexpr (std::is_same_v<T, Color>) {
        if (json.is_number_unsigned()) value = Color::fromPacked(json.get<uint32_t>());
    } else if constexpr (std::is_same_v<T, Animated>) {
        if (json.is_number()) value = Animated(json.get<float>());
        std::vector<Keyframe> keys;
        if (json.is_array()) read(json, keys);
        for (const Keyframe& key : keys) value.addKey(key);
    } else if constexpr (std::is_same_v<T, std::array<Animated, 3>>) {
        for (size_t i = 0; json.is_array() && i < std::min(value.size(), json.size()); i++) read(json[i], value[i]);
    } else if constexpr (std::is_same_v<T, Easing>) {
        // Projects of the first version had three easings, by number.
        static constexpr std::string_view kFirstNames[] = {"smooth", "linear", "hold"};
        if (json.is_number_unsigned() && json.get<unsigned>() < 3) value = easingNamed(kFirstNames[json.get<unsigned>()]);
        Reader reader(json);
        describe(reader, value);
    } else if constexpr (IsVector<T>::value) {
        if (!json.is_array()) return;
        value.clear();
        for (const Json& item : json) read(item, value.emplace_back());
    } else if constexpr (std::is_same_v<T, SharedPath>) {
        readPath(json, value);
    } else if constexpr (std::is_same_v<T, Node>) {
        size_t i = 0;
        timeline::forEachNumber(value, [&](Animated& number) {
            if (json.is_array() && i < json.size()) read(json[i], number);
            i++;
        });
        value.smooth = json.is_array() && json.size() > i && json[i] == 1;
    } else if constexpr (std::is_same_v<T, Content>) {
        if (json.is_object()) {
            const auto kind = json.find("kind");
            readContent(json, kind != json.end() && kind->is_string() ? kind->get<std::string>() : "", value);
            if (auto* shape = std::get_if<ShapeContent>(&value)) readFirstShape(json, *shape);
        }
    } else {
        Reader reader(json);
        describe(reader, value);
        if constexpr (std::is_same_v<T, Look>) readFirstEffect(json, value);
    }
}

// ---------------------------------------------------------------- what the rest of the program relies on

bool isUsable(const Project& project, const Clip& clip) {
    if (clip.start < 0 || clip.start > kLongest || clip.duration < 1 || clip.duration > kLongest) return false;
    const auto* media = clip.as<MediaContent>();
    return media == nullptr || (project.asset(media->asset) != nullptr && media->speed >= 0.01 && media->speed <= 100 && media->sourceStart >= 0);
}

bool fitsTrack(const Clip& clip, TrackKind kind) {
    switch (kind) {
        case TrackKind::Main:
        case TrackKind::Overlay: return clip.as<EffectContent>() == nullptr && clip.as<TextContent>() == nullptr;
        case TrackKind::Effect: return clip.as<EffectContent>() != nullptr;
        case TrackKind::Text:
        case TrackKind::Caption: return clip.as<TextContent>() != nullptr;
        case TrackKind::Audio: return clip.as<MediaContent>() != nullptr;
    }
    return false;
}

void repair(Project& project) {
    project.canvas.ratioWidth = std::clamp(project.canvas.ratioWidth, 1, 100);
    project.canvas.ratioHeight = std::clamp(project.canvas.ratioHeight, 1, 100);
    std::stable_sort(project.tracks.begin(), project.tracks.end(), [](const Track& a, const Track& b) { return a.kind < b.kind; });
    if (project.tracks.empty() || project.tracks.front().kind != TrackKind::Main) project.tracks.insert(project.tracks.begin(), Track{});

    std::erase_if(project.markers, [](Micros time) { return time < 0; });
    std::sort(project.markers.begin(), project.markers.end());
    project.markers.erase(std::unique(project.markers.begin(), project.markers.end()), project.markers.end());

    // Ids must be unique, and new ones larger than all.
    std::set<uint32_t> ids;
    uint32_t most = project.nextId;
    for (const Asset& asset : project.assets) most = std::max(most, static_cast<uint32_t>(asset.id) + 1);
    for (const Track& track : project.tracks) {
        most = std::max(most, static_cast<uint32_t>(track.id) + 1);
        for (const Clip& clip : track.clips) most = std::max(most, static_cast<uint32_t>(clip.id) + 1);
    }
    project.nextId = most;
    const auto unique = [&](auto& id) {
        if (static_cast<uint32_t>(id) == 0 || !ids.insert(static_cast<uint32_t>(id)).second) id = project.newId<std::remove_reference_t<decltype(id)>>();
    };
    for (Track& track : project.tracks) {
        unique(track.id);
        std::erase_if(track.clips, [&](const Clip& clip) { return !isUsable(project, clip) || !fitsTrack(clip, track.kind); });
        std::stable_sort(track.clips.begin(), track.clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
        Micros end = 0;
        for (Clip& clip : track.clips) {
            unique(clip.id);
            clip.start = track.kind == TrackKind::Main ? end : std::max(clip.start, end);
            end = clip.end();
            if (auto* shape = clip.as<ShapeContent>(); shape != nullptr && shape->drawn.size() > kMostDrawn) shape->drawn.resize(kMostDrawn);
            if (auto* shape = clip.as<ShapeContent>()) {
                std::erase_if(shape->path, [nodes = size_t{0}](const Contour& contour) mutable { return contour.nodes.size() < 2 || (nodes += contour.nodes.size()) > kMostNodes; });
            }
            if (clip.look.effects.size() > kMostEffects) clip.look.effects.resize(kMostEffects);
            for (EffectUse& use : clip.look.effects) {
                use.from = std::clamp<Micros>(use.from, 0, kLongest);
                use.to = std::clamp<Micros>(use.to, 0, kLongest);
            }
            if (auto* text = clip.as<TextContent>()) text->text = validUtf8(text->text);
        }
    }
}

}  // namespace

std::string toJson(const Project& project) {
    Json json;
    Writer writer(json);
    writer("version", kVersion);
    describe(writer, project);
    return json.dump(1, ' ', false, Json::error_handler_t::replace);
}

Status fromJson(std::string_view text, Project& project) {
    const Json json = Json::parse(text, nullptr, false);
    if (!json.is_object() || !json.contains("tracks")) return Status::failure("This is not a project file, or it is damaged");
    Project read;
    Reader reader(json);
    describe(reader, read);
    repair(read);
    project = std::move(read);
    return Status::success();
}

}  // namespace kortavo::storage
