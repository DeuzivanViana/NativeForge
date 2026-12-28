// Pictures: pinch or double tap to zoom, swipe to the next one in the folder.
#include <algorithm>

#include "base/format.h"
#include "files/kind.h"
#include "files/listing.h"
#include "ui/dialog.h"
#include "viewers/image_view.h"
#include "viewers/viewer.h"
#include "viewers/viewers.h"

namespace inode::viewers {
namespace {

using ui::Icon;

constexpr float kShowsPixels = 3;  // from this scale on pixels stay sharp, to be inspected

class ImageViewer final : public Viewer {
public:
    ImageViewer(ui::Workbench& bench, const ui::OpenRequest& request) : Viewer(bench, request.path), all_(request.neighbors) {
        const auto at = std::find(all_.begin(), all_.end(), request.path);
        if (at == all_.end()) all_ = {request.path};
        else index_ = static_cast<size_t>(at - all_.begin());
        load();
    }

    void onPan(ui::Point by) override { view_.pan(by); }
    void onZoom(const ui::Zoom& zoom) override { view_.zoom(zoom.from, zoom.to, zoom.scale); }
    void onDoubleTap(ui::Point at) override { view_.toggleZoom(at); }
    void onKey(ui::Key key) override {
        if (key == ui::Key::Left) step(-1);
        if (key == ui::Key::Right) step(1);
    }

protected:
    void drawContents(ui::Painter& p, const ui::Rect& area) override {
        if (view_.isFitted()) {
            p.touch().onSwipe(area, [this](int direction) { step(-direction); });
        }
        if (picture_ == nullptr) {
            const ui::Rect text = area.inset(p.u(20), p.u(24));
            p.paragraph(ui::Font::Small, status_.message(), {text.x, text.y}, text.w, ui::color::accent);
            return;
        }
        view_.setArea(area);
        const ui::ClipScope clip(p, area);
        picture_->draw(view_.rect(), view_.scale() < kShowsPixels);
    }

    std::string details() const override {
        std::string text = files::badgeOf(path()) + "  " + formatSize(bytes_);
        if (picture_) text = format("%d x %d  %s  %.0f%%", picture_->width, picture_->height, text.c_str(), static_cast<double>(view_.scale()) * 100);
        if (all_.size() > 1) text += format("  %zu/%zu", index_ + 1, all_.size());
        return text;
    }

    std::vector<Tool> tools() override {
        const bool several = all_.size() > 1;
        return {
            {Icon::Previous, "Prev", several ? [this] { step(-1); } : std::function<void()>()},
            openWithTool(),
            shareTool(),
            {Icon::Info, "Info", [this] { showInfo(); }},
            {Icon::Next, "Next", several ? [this] { step(1); } : std::function<void()>()},
        };
    }

private:
    void load() {
        setPath(all_[index_]);
        files::Item item;
        bytes_ = files::stat(path(), item).ok() ? item.size : 0;
        status_ = Status::success();
        picture_.reset();  // before the next one: two large photos may not fit in memory
        picture_ = bench().pictures().load(path(), status_);
        if (picture_) view_.setPicture(static_cast<float>(picture_->width), static_cast<float>(picture_->height));
    }

    void step(int by) {
        const size_t count = all_.size();
        if (count < 2) return;
        index_ = (index_ + (by < 0 ? count - 1 : 1)) % count;
        load();
    }

    void showInfo() {
        browser::Facts facts = {{"File", path()}, {"Bytes", formatSize(bytes_) + "  (" + formatCount(bytes_) + ")"}};
        if (picture_) {
            const double pixels = static_cast<double>(picture_->width) * picture_->height;
            facts.push_back({"Size", format("%d x %d pixels", picture_->width, picture_->height)});
            facts.push_back({"Megapixels", format("%.1f", pixels / 1e6)});
        }
        ui::showFacts(bench(), "Picture", std::move(facts));
    }

    std::vector<std::string> all_;
    size_t index_ = 0;
    uint64_t bytes_ = 0;
    Status status_;
    std::unique_ptr<ui::Picture> picture_;
    ImageView view_;
};

}  // namespace

ui::FileHandler imageViewer() {
    return {"Picture", Icon::Picture, [](files::Kind kind) { return kind == files::Kind::Image; },
            [](ui::Workbench& bench, const ui::OpenRequest& request) { bench.show(std::make_unique<ImageViewer>(bench, request)); }};
}

}  // namespace inode::viewers
