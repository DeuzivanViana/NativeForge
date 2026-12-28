#pragma once

#include <array>
#include <string>

#include "browser/pane.h"
#include "browser/settings.h"

namespace inode::browser {

// The two panes and what they share. It knows nothing of screens, so tests can walk through folders without one.
class Browser {
public:
    // `fallbacks`: where the panes start when the remembered folders are gone.
    Browser(Settings settings, const std::array<std::string, 2>& fallbacks);

    Pane& pane(int index) { return panes_[static_cast<size_t>(index)]; }
    const Pane& pane(int index) const { return panes_[static_cast<size_t>(index)]; }
    int activeIndex() const { return active_; }
    void activate(int index) { active_ = index; }
    void switchPane() { active_ = 1 - active_; }
    Pane& active() { return pane(active_); }
    const Pane& active() const { return pane(active_); }
    Pane& other() { return pane(1 - active_); }
    const Pane& other() const { return pane(1 - active_); }

    void open(PlacePtr place) { active().go(std::move(place), settings_.view); }
    bool goUp() { return active().goUp(settings_.view); }
    void goBack() { active().goBack(settings_.view); }
    void goForward() { active().goForward(settings_.view); }
    void swapPanes() { std::swap(panes_[0], panes_[1]); }
    void openHereInOther() { other().go(active().placePtr(), settings_.view); }

    // Changed files on disk: both panes read their places again.
    void reload();
    // Reads again the panes whose place changes by itself.
    void lookAgain();
    // Scrolls to `name` in every pane that shows `folder`.
    void reveal(const std::string& folder, const std::string& name);

    const ViewOptions& view() const { return settings_.view; }
    void setView(const ViewOptions& view);

    bool alwaysTwoPanes() const { return settings_.alwaysTwoPanes; }
    void setAlwaysTwoPanes(bool on) { settings_.alwaysTwoPanes = on; }

    const std::vector<std::string>& bookmarks() const { return settings_.bookmarks; }
    bool isBookmarked(const std::string& folder) const;
    void toggleBookmark(const std::string& folder);

    // The settings to remember, with the folders the panes are in.
    Settings settings() const;

private:
    Settings settings_;
    std::array<Pane, 2> panes_;
    int active_ = 0;
};

}  // namespace inode::browser
