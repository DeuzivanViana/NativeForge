#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "edit/editor.h"
#include "engine/asset_previews.h"
#include "engine/player.h"
#include "studio/saver.h"
#include "studio/stage.h"
#include "studio/tools.h"

namespace kortavo::studio {

// A project while it is open: what is edited, where the playhead is, what is selected, and saving on its own. It knows
// nothing of the screen.
class Session {
public:
    Session(Tools& tools, std::string id, timeline::Project project);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    Tools& tools() { return tools_; }
    const std::string& id() const { return id_; }
    const timeline::Project& project() const { return editor_.project(); }
    uint64_t revision() const { return editor_.revision(); }
    Stage& stage() { return stage_; }
    engine::AssetPreviews& previews() { return previews_; }

    // For answers that may come when the session is over: expired then.
    std::weak_ptr<const void> life() const { return life_; }

    // ---------------------------------------------------------------- time
    Micros playhead() const { return playhead_; }
    void seek(Micros time);
    // Shows another moment without going there, such as the edge being trimmed; nothing ends it.
    void lookAt(std::optional<Micros> time) { look_ = time; }
    Micros shownTime() const { return look_.value_or(playhead_); }
    bool playing() const { return player_.playing(); }
    void play();
    void pause();

    // ---------------------------------------------------------------- the clip being worked on
    timeline::ClipId selection() const { return selection_; }
    void select(timeline::ClipId clip) { selection_ = clip; }
    const timeline::Clip* selected() const { return project().clip(selection_); }
    // The playhead from the start of the clip, inside of it.
    Micros localTime(const timeline::Clip& clip) const;

    // ---------------------------------------------------------------- editing
    // A change that ends at once. What went wrong is told to the user.
    bool change(const edit::Editor::Change& change);
    bool change(const std::function<void(timeline::Project&)>& change);
    // Something of the selected clip that a slider moves: many calls, one step to undo.
    void tweak(const std::string& what, const std::function<void(timeline::Clip&, Micros local)>& change);
    void tweakProject(const std::string& what, const std::function<void(timeline::Project&)>& change);
    // A change that follows a finger and starts from the same project each time.
    void drag(const edit::Editor::Change& change);
    void release();
    void undo();
    void redo();
    bool canUndo() const { return editor_.canUndo(); }
    bool canRedo() const { return editor_.canRedo(); }

    // Effects taken from one clip, for another.
    void copyEffects(std::vector<timeline::EffectUse> effects) { copiedEffects_ = std::move(effects); }
    const std::vector<timeline::EffectUse>& copiedEffects() const { return copiedEffects_; }

    // ---------------------------------------------------------------- messages and life
    void say(std::string message) { message_ = std::move(message); }
    void say(const Status& status);  // when it failed
    std::string takeMessage() { return std::exchange(message_, {}); }

    // With every frame: moves the playhead along with the sound, and saves after a while without changes.
    void update();
    // Now, and waits until it is done.
    void save();

private:
    using Clock = std::chrono::steady_clock;

    void changed();

    Tools& tools_;
    std::string id_;
    edit::Editor editor_;
    Stage stage_;
    engine::AssetPreviews previews_;
    engine::Player player_;
    Saver saver_;
    Micros playhead_ = 0;
    std::optional<Micros> look_;
    timeline::ClipId selection_ = timeline::ClipId::None;
    std::string message_;
    std::vector<timeline::EffectUse> copiedEffects_;
    uint64_t savedRevision_, seenRevision_;
    Clock::time_point lastChange_;
    std::shared_ptr<const int> life_ = std::make_shared<const int>(0);
};

}  // namespace kortavo::studio
