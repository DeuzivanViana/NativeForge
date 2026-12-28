#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/features.h"
#include "ui/layer.h"
#include "ui/workbench.h"

namespace inode::viewers {

// The frame every viewer shares: the name and details of the file above, tools below, and the contents between.
class Viewer : public ui::Layer {
public:
    void draw(ui::Painter& painter) final;

protected:
    struct Tool {
        ui::Icon icon;
        std::string label;
        std::function<void()> action;  // none: drawn disabled
    };

    Viewer(ui::Workbench& bench, std::string path) : bench_(bench), path_(std::move(path)) {}

    virtual void drawContents(ui::Painter& painter, const ui::Rect& area) = 0;
    // Read after the contents were drawn, so it can say how they are shown.
    virtual std::string details() const = 0;
    virtual std::vector<Tool> tools() = 0;

    ui::Workbench& bench() { return bench_; }
    const std::string& path() const { return path_; }
    void setPath(std::string path) { path_ = std::move(path); }

    // Tools that several viewers offer.
    Tool openWithTool();
    Tool shareTool();
    // Closes this viewer and opens the file in the one that `handler` describes.
    void switchTo(const ui::FileHandler& handler);

private:
    ui::Workbench& bench_;
    std::string path_;
};

// Moves a list of lines with the keyboard.
void scrollWithKey(ui::Key key, float& scroll, float line, float page);

}  // namespace inode::viewers
