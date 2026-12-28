// Text files, wrapped, with line numbers.
#include <algorithm>
#include <cmath>

#include "base/format.h"
#include "files/kind.h"
#include "viewers/text_buffer.h"
#include "viewers/text_document.h"
#include "viewers/viewer.h"
#include "viewers/viewers.h"

namespace inode::viewers {
namespace {

using ui::Font;
using ui::Icon;
namespace color = ui::color;

constexpr float kLineSpacing = 1.3f;
constexpr size_t kFewestColumns = 8;

class TextViewer final : public Viewer {
public:
    TextViewer(ui::Workbench& bench, std::string path, TextDocument document) : Viewer(bench, std::move(path)), document_(std::move(document)) {}

    void onKey(ui::Key key) override { scrollWithKey(key, scroll_, lineHeight_, pageHeight_ * 0.9f); }

protected:
    void drawContents(ui::Painter& p, const ui::Rect& area) override {
        const float pad = p.u(12), character = std::max(1.0f, p.width(Font::Small, "0"));
        const float numbers = character * static_cast<float>(std::to_string(document_.sourceLines()).size());
        const float textX = area.x + pad + numbers + pad;
        const auto columns = std::max(kFewestColumns, static_cast<size_t>(std::max(0.0f, (area.right() - pad - textX) / character)));
        if (columns != columns_) document_.wrap(columns_ = columns);
        lineHeight_ = std::round(p.height(Font::Small) * kLineSpacing);
        pageHeight_ = area.h;

        const float contentHeight = static_cast<float>(document_.lines().size()) * lineHeight_ + 2 * pad;
        scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, contentHeight - area.h));
        p.touch().onScroll(area, &scroll_, contentHeight - area.h);
        const ui::ClipScope clip(p, area);
        for (auto i = static_cast<size_t>(std::max(0.0f, (scroll_ - pad) / lineHeight_)); i < document_.lines().size(); i++) {
            const float y = area.y + pad + static_cast<float>(i) * lineHeight_ - scroll_;
            if (y > area.bottom()) break;
            const TextDocument::Line& line = document_.lines()[i];
            if (line.number != 0) {
                const std::string number = std::to_string(line.number);
                p.label(Font::Small, number, {area.x + pad + numbers - p.width(Font::Small, number), y}, color::faint, numbers + 1);
            }
            p.label(Font::Small, document_.text(line), {textX, y}, color::text, area.right() - textX);
        }
        p.scrollBar(area, scroll_, contentHeight);
    }

    std::string details() const override {
        std::string text = formatCount(document_.sourceLines()) + " lines  " + formatSize(document_.fileSize());
        text += document_.isLatin1() ? "  Latin-1" : "  UTF-8";
        if (document_.isBinary()) text += "  binary";
        if (document_.isCut()) text += "  first " + formatSize(TextDocument::kMostBytes);
        return text;
    }

    std::vector<Tool> tools() override {
        return {{Icon::Rename, "Edit", canEdit() ? [this] { switchTo(textEditor()); } : std::function<void()>()},
                {Icon::Top, "Top", [this] { onKey(ui::Key::Home); }},
                {Icon::Bottom, "End", [this] { onKey(ui::Key::End); }},
                {Icon::Hex, "Hex", [this] { switchTo(hexViewer()); }},
                shareTool()};
    }

private:
    bool canEdit() const { return !document_.isBinary() && !document_.isLatin1() && document_.fileSize() <= TextBuffer::kMostBytes; }

    TextDocument document_;
    size_t columns_ = 0;
    float scroll_ = 0, lineHeight_ = 1, pageHeight_ = 1;
};

}  // namespace

ui::FileHandler textViewer() {
    return {"Text", Icon::Text, [](files::Kind kind) { return kind == files::Kind::Text || kind == files::Kind::Code; },
            [](ui::Workbench& bench, const ui::OpenRequest& request) {
                TextDocument document;
                if (const Status status = document.load(request.path); !status.ok()) ui::notifyFailure(bench, status);
                else bench.show(std::make_unique<TextViewer>(bench, request.path, std::move(document)));
            }};
}

}  // namespace inode::viewers
