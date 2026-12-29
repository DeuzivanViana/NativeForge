#pragma once

#include <optional>
#include <string>
#include <vector>

#include "timeline/clip.h"
#include "timeline/motion_path.h"

namespace kortavo::timeline {

enum class AssetKind { Video, Image, Audio };

// A file the project uses. Clips point at it, so many can share one.
struct Asset {
    AssetId id = AssetId::None;
    AssetKind kind = AssetKind::Video;
    std::string path, name;
    Micros duration = 0;  // 0 for pictures
    int width = 0, height = 0;  // as it is seen, after its rotation
    bool hasAudio = false;
    // Of a copy that runs backwards: the file it was made of, and from where in it. See edit/reversal.h.
    AssetId reversedOf = AssetId::None;
    Micros reversedStart = 0;
    SharedPath motion{};  // once it was looked for, to take the trembling out

    bool operator==(const Asset&) const = default;
};

// In drawing order: each kind lies over the ones before it.
enum class TrackKind { Main, Overlay, Effect, Text, Caption, Audio };

struct Track {
    TrackId id = TrackId::None;
    TrackKind kind = TrackKind::Main;
    std::vector<Clip> clips{};  // by start, never over each other
    bool hidden = false, muted = false;
    std::string language{};  // of captions, as in captions/languages.h; empty: nobody said

    bool operator==(const Track&) const = default;
};

struct Canvas {
    int ratioWidth = 9, ratioHeight = 16;
    Color background{0, 0, 0};
    float blur = 0;  // over 0: what the picture leaves free shows the picture itself, blurred
    bool fill = false;  // main pictures cover the canvas, cut at their sides, instead of lying whole inside

    float aspect() const { return static_cast<float>(ratioWidth) / static_cast<float>(ratioHeight); }
    bool operator==(const Canvas&) const = default;
};

// Everything the user made. A plain value: an edit changes a copy, undo goes back to an old one, and the export keeps
// working on its own while the editing goes on.
struct Project {
    std::string name;
    Canvas canvas;
    std::vector<Asset> assets;
    std::vector<Track> tracks{Track{.id = TrackId{1}, .kind = TrackKind::Main}};  // the main one is always there
    bool linked = true;  // what lies over a main clip moves with it
    std::vector<Micros> markers{};  // moments the user marked, in order
    uint32_t nextId = 2;

    Micros duration() const;
    const Asset* asset(AssetId id) const;

    Track& main() { return tracks.front(); }
    const Track& main() const { return tracks.front(); }

    const Clip* clip(ClipId id) const;
    Clip* clip(ClipId id);
    const Track* trackOf(ClipId id) const;
    Track* trackOf(ClipId id);
    // The first clip of a track there.
    const Clip* clipAt(const Track& track, Micros time) const;

    template <typename Id>
    Id newId() { return static_cast<Id>(nextId++); }

    bool operator==(const Project&) const = default;
};

// The longest a clip can be from where it begins in its file; nothing for what has no end, such as pictures.
std::optional<Micros> longestFor(const Project& project, const Clip& clip);
bool makesSound(const Project& project, const Clip& clip);

// A cut shorter than this cannot be touched, and no frame rate shows it.
constexpr Micros kShortestClip = kSecond / 10;

}  // namespace kortavo::timeline
