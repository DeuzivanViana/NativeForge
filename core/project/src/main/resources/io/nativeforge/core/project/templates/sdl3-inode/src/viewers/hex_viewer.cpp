// Any file as bytes. Only what shows is read, so a file of many gigabytes opens at once.
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "base/format.h"
#include "files/file.h"
#include "ui/form_dialog.h"
#include "viewers/viewer.h"
#include "viewers/viewers.h"

namespace inode::viewers {
namespace {

using ui::Font;
using ui::Icon;
namespace color = ui::color;

constexpr float kLineSpacing = 1.35f;
constexpr float kWideRow = 75;  // characters: "00000000  00 11 ... FF  0123456789abcdef"
// Scroll positions are floats, too coarse for the pixels of a large file: they only cover this many rows, a window
// that moves along with what is shown.
constexpr uint64_t kWindowRows = 1u << 15;

class HexViewer final : public Viewer {
public:
    HexViewer(ui::Workbench& bench, std::string path, files::File file)
        : Viewer(bench, std::move(path)), file_(std::move(file)), size_(file_.size()) {}

    void onKey(ui::Key key) override {
        if (key == ui::Key::Home) goToRow(0);
        else if (key == ui::Key::End) goToRow(rows());
        else scrollWithKey(key, scroll_, lineHeight_, pageHeight_ * 0.9f);
    }

protected:
    void drawContents(ui::Painter& p, const ui::Rect& area) override {
        const float pad = p.u(12), character = std::max(1.0f, p.width(Font::Small, "0"));
        setBytesPerRow((area.w - 2 * pad) / character >= kWideRow ? 16 : 8);
        lineHeight_ = std::round(p.height(Font::Small) * kLineSpacing);
        pageHeight_ = area.h;
        moveWindow();
        const float contentHeight = static_cast<float>(windowRows()) * lineHeight_ + 2 * pad;
        scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, contentHeight - area.h));
        p.touch().onScroll(area, &scroll_, contentHeight - area.h);

        const uint64_t first = windowStart_ + static_cast<uint64_t>(std::max(0.0f, (scroll_ - pad) / lineHeight_));
        const auto visible = static_cast<uint64_t>(area.h / lineHeight_) + 2;
        std::vector<uint8_t> bytes(static_cast<size_t>(visible * bytesPerRow_));
        const long count = file_.readAt(first * bytesPerRow_, bytes.data(), bytes.size());
        bytes.resize(count > 0 ? static_cast<size_t>(count) : 0);

        const ui::ClipScope clip(p, area);
        for (size_t row = 0; row * bytesPerRow_ < bytes.size(); row++) {
            const float y = area.y + pad + static_cast<float>(first - windowStart_ + row) * lineHeight_ - scroll_;
            const size_t start = row * static_cast<size_t>(bytesPerRow_), end = std::min(bytes.size(), start + static_cast<size_t>(bytesPerRow_));
            drawRow(p, {area.x + pad, y}, character, (first + row) * bytesPerRow_, bytes.data() + start, end - start);
        }
        p.scrollBar(area, static_cast<float>(windowStart_) * lineHeight_ + scroll_, static_cast<float>(rows()) * lineHeight_ + 2 * pad);
    }

    std::string details() const override {
        return formatSize(size_) + "  (" + formatCount(size_) + " bytes)  " + std::to_string(bytesPerRow_) + " per row";
    }

    std::vector<Tool> tools() override {
        return {{Icon::Top, "Top", [this] { goToRow(0); }},
                {Icon::Bottom, "End", [this] { goToRow(rows()); }},
                {Icon::GoTo, "Go to", [this] { askOffset(); }},
                {Icon::Text, "Text", [this] { switchTo(textViewer()); }},
                shareTool()};
    }

private:
    uint64_t rows() const { return (size_ + bytesPerRow_ - 1) / bytesPerRow_; }
    uint64_t windowRows() const { return std::min(kWindowRows, rows() - windowStart_); }

    void setBytesPerRow(uint64_t count) {
        if (count == bytesPerRow_) return;
        const uint64_t offset = (windowStart_ + static_cast<uint64_t>(scroll_ / lineHeight_)) * bytesPerRow_;
        bytesPerRow_ = count;
        goToRow(offset / bytesPerRow_);
    }

    void goToRow(uint64_t row) {
        row = std::min(row, rows());
        windowStart_ = row > kWindowRows / 2 ? row - kWindowRows / 2 : 0;
        scroll_ = static_cast<float>(row - windowStart_) * lineHeight_;
    }

    // Close to an end of the window with more of the file beyond it: puts what is shown in the middle again.
    void moveWindow() {
        const auto row = static_cast<uint64_t>(scroll_ / lineHeight_);
        const bool nearStart = row < kWindowRows / 8 && windowStart_ > 0;
        const bool nearEnd = row > kWindowRows / 8 * 7 && windowStart_ + kWindowRows < rows();
        if (!nearStart && !nearEnd) return;
        const float within = scroll_ - static_cast<float>(row) * lineHeight_;
        goToRow(windowStart_ + row);
        scroll_ += within;
    }

    void drawRow(ui::Painter& p, ui::Point at, float character, uint64_t offset, const uint8_t* bytes, size_t count) const {
        std::string hex, ascii;
        for (size_t i = 0; i < count; i++) {
            hex += format("%02X ", bytes[i]);
            ascii += bytes[i] >= 0x20 && bytes[i] < 0x7F ? static_cast<char>(bytes[i]) : '.';
        }
        const std::string address = format("%08llX", static_cast<unsigned long long>(offset));
        const float room = p.viewport().safe.w;
        const float hexX = at.x + p.label(Font::Small, address, at, color::faint, room) + 2 * character;
        p.label(Font::Small, hex, {hexX, at.y}, color::text, room);
        const float asciiX = hexX + character * static_cast<float>(bytesPerRow_ * 3 + 1);
        p.label(Font::Small, ascii, {asciiX, at.y}, color::accent, room);
    }

    void askOffset() {
        ui::askText(bench(), "Go to offset (hexadecimal)", "", [this](const std::string& text) {
            char* end = nullptr;
            const unsigned long long offset = std::strtoull(text.c_str(), &end, 16);
            if (text.empty() || *end != '\0') return Status::failure("Type a hexadecimal offset, such as 1F40");
            if (offset >= size_) return Status::failure("Past the end of the file");
            goToRow(offset / bytesPerRow_);
            return Status::success();
        });
    }

    files::File file_;
    uint64_t size_;
    uint64_t bytesPerRow_ = 8;
    uint64_t windowStart_ = 0;  // the first row that `scroll_` covers
    float scroll_ = 0, lineHeight_ = 1, pageHeight_ = 1;
};

}  // namespace

ui::FileHandler hexViewer() {
    return {"Hex", Icon::Hex, nullptr, [](ui::Workbench& bench, const ui::OpenRequest& request) {
                Status status;
                files::File file = files::File::openRead(request.path, status);
                if (!file.isOpen()) bench.notify(status.message(), ui::Tone::Problem);
                else bench.show(std::make_unique<HexViewer>(bench, request.path, std::move(file)));
            }};
}

}  // namespace inode::viewers
