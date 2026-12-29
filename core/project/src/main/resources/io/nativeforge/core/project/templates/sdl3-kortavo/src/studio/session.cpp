#include "studio/session.h"

#include <algorithm>

#include "render/catalog.h"

namespace kortavo::studio {
namespace {

constexpr auto kSaveAfter = std::chrono::milliseconds(1200);

// Projects of earlier versions do not have all that effects can be set to.
timeline::Project complete(timeline::Project project) {
    for (timeline::Track& track : project.tracks) {
        for (timeline::Clip& clip : track.clips) {
            for (timeline::EffectUse& use : clip.look.effects) render::setStarts(use);
        }
    }
    return project;
}

}  // namespace

Session::Session(Tools& tools, std::string id, timeline::Project project)
    : tools_(tools), id_(std::move(id)), editor_(complete(std::move(project))), stage_(tools, tools.store.previewFolder(id_)), previews_(tools.library, tools.graphics, tools.store.previewFolder(id_), tools.wake),
      player_(tools.library, tools.output), saver_(tools.store, id_), savedRevision_(editor_.revision()), seenRevision_(0), lastChange_(Clock::now()) {
    tools_.store.removeUnusedMedia(id_, editor_.project());
    changed();
}

Session::~Session() {
    pause();
    save();
}

// ---------------------------------------------------------------- time

void Session::seek(Micros time) {
    const Micros to = std::clamp<Micros>(time, 0, project().duration());
    if (to == playhead_) return;
    pause();
    playhead_ = to;
}

void Session::play() {
    if (project().duration() == 0) return;
    look_.reset();
    if (playhead_ >= project().duration() - kSecond / 30) playhead_ = 0;
    player_.play(playhead_);
    stage_.setPlaying(true);
    tools_.phone.keepAwake(true);
}

void Session::pause() {
    if (!player_.playing()) return;
    player_.pause();
    stage_.setPlaying(false);
    playhead_ = std::clamp<Micros>(player_.position(), 0, project().duration());
    tools_.phone.keepAwake(false);
}

Micros Session::localTime(const timeline::Clip& clip) const { return std::clamp<Micros>(playhead_ - clip.start, 0, clip.duration); }

// ---------------------------------------------------------------- editing

void Session::changed() {
    if (editor_.revision() == seenRevision_) return;
    seenRevision_ = editor_.revision();
    lastChange_ = Clock::now();
    player_.setProject(std::make_shared<timeline::Project>(project()));
    if (project().clip(selection_) == nullptr) selection_ = timeline::ClipId::None;
    if (!player_.playing()) playhead_ = std::min(playhead_, project().duration());
}

bool Session::change(const edit::Editor::Change& change) {
    const Status status = editor_.change(change);
    changed();
    say(status);
    return status.ok();
}

bool Session::change(const std::function<void(timeline::Project&)>& change) {
    return this->change(edit::Editor::Change([&](timeline::Project& project) {
        change(project);
        return Status::success();
    }));
}

void Session::tweak(const std::string& what, const std::function<void(timeline::Clip&, Micros)>& change) {
    tweakProject(what, [&](timeline::Project& project) {
        if (timeline::Clip* clip = project.clip(selection_)) change(*clip, localTime(*clip));
    });
}

void Session::tweakProject(const std::string& what, const std::function<void(timeline::Project&)>& change) {
    const Status status = editor_.adjust(what + ' ' + std::to_string(static_cast<uint32_t>(selection_)), [&](timeline::Project& project) {
        change(project);
        return Status::success();
    });
    changed();
    say(status);
}

void Session::drag(const edit::Editor::Change& change) {
    // A place where a clip cannot go is no news to a finger that is still moving.
    if (const Status status = editor_.drag(change); status.ok()) changed();
}

void Session::release() {
    editor_.release();
    changed();
}

void Session::undo() {
    pause();
    editor_.undo();
    changed();
}

void Session::redo() {
    pause();
    editor_.redo();
    changed();
}

// ---------------------------------------------------------------- messages and life

void Session::say(const Status& status) {
    if (!status.ok() && !status.wasCancelled()) message_ = status.message();
}

void Session::update() {
    if (player_.playing()) {
        playhead_ = std::max<Micros>(player_.position(), 0);
        if (playhead_ >= project().duration()) pause();
    }
    if (editor_.revision() != savedRevision_ && Clock::now() - lastChange_ > kSaveAfter) {
        savedRevision_ = editor_.revision();
        saver_.save(project());
    }
    say(saver_.takeProblem());
}

void Session::save() {
    if (editor_.revision() != savedRevision_) {
        savedRevision_ = editor_.revision();
        saver_.save(project());
    }
    saver_.finish();
    say(saver_.takeProblem());
}

}  // namespace kortavo::studio
