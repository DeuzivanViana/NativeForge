#include "studio/reversal.h"

#include <memory>

#include "base/files.h"
#include "edit/operations.h"
#include "edit/reversal.h"
#include "engine/reverser.h"

namespace kortavo::studio {
namespace {

using timeline::Asset;
using timeline::AssetId;

void turn(Session& session, timeline::ClipId clip, const std::function<AssetId(timeline::Project&)>& other) {
    const bool done = session.change(edit::Editor::Change([&](timeline::Project& project) {
        const AssetId asset = other(project);
        return edit::turnAround(project, clip, asset);
    }));
    if (done) session.say("Reversed");
}

}  // namespace

void reverseClip(Session& session, Worker& worker) {
    const timeline::Clip* clip = session.selected();
    const auto* media = clip == nullptr ? nullptr : clip->as<timeline::MediaContent>();
    const Asset* asset = media == nullptr ? nullptr : session.project().asset(media->asset);
    if (asset == nullptr) return;
    session.pause();
    if (const Asset* other = edit::otherWayAround(session.project(), *clip); other != nullptr && files::exists(other->path)) {
        turn(session, clip->id, [id = other->id](timeline::Project&) { return id; });
        return;
    }
    const bool sound = asset->kind == timeline::AssetKind::Audio;
    const Micros from = media->sourceStart, length = timeline::sourceLength(*media, clip->duration);
    Tools& tools = session.tools();
    const std::string path = files::freePath(tools.store.mediaFolder(session.id()), files::stemOf(asset->name) + (sound ? " reversed.wav" : " reversed.mp4"));
    auto reversed = std::make_shared<Asset>();
    worker.run(
        "Reversing",
        [&tools, original = *asset, from, length, path, reversed](Progress& progress) {
            Status status = engine::reverse(original, from, length, path, {tools.library, tools.writers, tools.graphics}, progress);
            if (status.ok()) status = tools.library.probe(path, *reversed);
            if (!status.ok()) return status;
            reversed->kind = original.kind;
            reversed->path = path;
            reversed->name = original.name;
            reversed->reversedOf = original.id;
            reversed->reversedStart = from + length - reversed->duration;  // the end is where they agree
            return status;
        },
        [&session, reversed, id = clip->id](const Status& status) {
            if (!status.ok()) return session.say(status);
            turn(session, id, [&](timeline::Project& project) { return edit::addAsset(project, *reversed); });
        });
}

}  // namespace kortavo::studio
