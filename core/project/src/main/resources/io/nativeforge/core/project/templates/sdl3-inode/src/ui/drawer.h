#pragma once

#include <string>
#include <vector>

#include "browser/phone.h"
#include "ui/layer.h"
#include "ui/workbench.h"

namespace inode::ui {

// The side panel: storage with its free space, bookmarks and shortcuts.
class Drawer final : public Layer {
public:
    explicit Drawer(Workbench& bench);

    void draw(Painter& painter) override;
    bool isOverlay() const override { return true; }
    bool isAnimating() const override { return !entrance_.done(); }

private:
    struct Entry {
        std::string label, path;
        Icon icon;
        float used = -1;       // part of a volume in use, or negative for a plain entry
        std::string space;
    };
    struct Section {
        std::string title;
        std::vector<Entry> entries;
    };

    float drawSection(Painter& painter, const Section& section, float x, float y, float width, const Rect& visible);
    float drawEntry(Painter& painter, const Entry& entry, float x, float y, float width, const Rect& visible);
    void open(const Entry& entry);

    Workbench& bench_;
    std::vector<Section> sections_;
    float scroll_ = 0, contentHeight_ = 0;
    Entrance entrance_;
};

}  // namespace inode::ui
