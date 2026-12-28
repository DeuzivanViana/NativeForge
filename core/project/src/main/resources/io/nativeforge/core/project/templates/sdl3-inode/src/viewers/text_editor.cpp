// Changing text files: a cursor, undo, and saving without ever leaving half a file.
#include <algorithm>
#include <cmath>
#include <optional>

#include "base/format.h"
#include "ui/dialog.h"
#include "viewers/text_buffer.h"
#include "viewers/text_layout.h"
#include "viewers/viewer.h"
#include "viewers/viewers.h"

namespace inode::viewers {
namespace {

using ui::Font;
using ui::Icon;
namespace color = ui::color;

constexpr float kLineSpacing = 1.3f, kCaretWidth = 2;
constexpr size_t kFewestColumns = 8;

class TextEditor final : public Viewer {
public:
    TextEditor(ui::Workbench& bench, std::string path, TextBuffer buffer) : Viewer(bench, std::move(path)), buffer_(std::move(buffer)) {}

    bool wantsKeyboard() const override { return true; }

    void onText(std::string_view text) override {
        buffer_.insert(text);
        follow();
    }

    // Letters are measured while drawing, so the next frame finds the one that was touched.
    void onTap(ui::Point at) override { tapped_ = at; }

    void onKey(ui::Key key) override {
        switch (key) {
            case ui::Key::Enter: buffer_.insertLineBreak(); break;
            case ui::Key::Backspace: buffer_.eraseBefore(); break;
            case ui::Key::Delete: buffer_.eraseAfter(); break;
            case ui::Key::Tab: buffer_.insert("\t"); break;
            case ui::Key::Left: buffer_.moveLeft(); break;
            case ui::Key::Right: buffer_.moveRight(); break;
            case ui::Key::Up: moveLines(-1); break;
            case ui::Key::Down: moveLines(1); break;
            case ui::Key::PageUp: moveLines(-linesPerPage()); break;
            case ui::Key::PageDown: moveLines(linesPerPage()); break;
            case ui::Key::Home: buffer_.moveTo(currentLine().start); break;
            case ui::Key::End: buffer_.moveTo(currentLine().end); break;
            default: return;
        }
        follow();
    }

    bool onBack() override {
        if (!buffer_.isModified()) return false;
        bench().show(std::make_unique<ui::MessageDialog>(
            bench(), "Save the changes?", "The file on disk is still the old one.",
            std::vector<ui::Dialog::Button>{{"Discard", ui::ButtonStyle::Danger, [this] { bench().close(*this); }},
                                            {"Save", ui::ButtonStyle::Primary, [this] {
                                                 if (save()) bench().close(*this);
                                             }}}));
        return true;
    }

protected:
    void drawContents(ui::Painter& p, const ui::Rect& area) override {
        const float pad = p.u(12), character = std::max(1.0f, p.width(Font::Small, "0"));
        const float numbers = character * static_cast<float>(std::to_string(std::max<size_t>(1, sourceLines_)).size());
        const float textX = area.x + pad + numbers + pad;
        updateLayout(std::max(kFewestColumns, static_cast<size_t>(std::max(0.0f, (area.right() - pad - textX) / character))));
        lineHeight_ = std::round(p.height(Font::Small) * kLineSpacing);
        pageHeight_ = area.h;

        if (tapped_) moveToPoint(p, {tapped_->x - textX, tapped_->y - area.y - pad + scroll_});
        const size_t current = layout_.lineOf(buffer_.cursor());
        if (following_) scrollTo(static_cast<float>(current) * lineHeight_);
        const float contentHeight = static_cast<float>(layout_.lines().size()) * lineHeight_ + 2 * pad;
        p.touch().onScroll(area, &scroll_, contentHeight - area.h);
        const ui::ClipScope clip(p, area);
        for (auto i = static_cast<size_t>(std::max(0.0f, (scroll_ - pad) / lineHeight_)); i < layout_.lines().size(); i++) {
            const ui::Rect line{textX, area.y + pad + static_cast<float>(i) * lineHeight_ - scroll_, area.right() - textX, lineHeight_};
            if (line.y > area.bottom()) break;
            if (i == current) p.fill({area.x, line.y, area.w, line.h}, color::surface);
            drawNumber(p, layout_.lines()[i].number, area.x + pad + numbers, line.y);
            drawLine(p, i, line, i == current);
        }
        p.scrollBar(area, scroll_, contentHeight);
    }

    std::string details() const override {
        const size_t line = numberAt(layout_.lineOf(buffer_.cursor()));
        return (buffer_.isModified() ? "Changed  " : "Saved  ") + format("line %zu of %zu", line, sourceLines_);
    }

    std::vector<Tool> tools() override {
        return {{Icon::Undo, "Undo", when(buffer_.canUndo(), [this] { buffer_.undo(); })},
                {Icon::Redo, "Redo", when(buffer_.canRedo(), [this] { buffer_.redo(); })},
                {Icon::Paste, "Paste", [this] { onText(withoutReturns(bench().services().apps.copiedText())); }},
                {Icon::Save, "Save", when(buffer_.isModified(), [this] { save(); })}};
    }

private:
    static std::string withoutReturns(std::string text) {
        std::erase(text, '\r');
        return text;
    }

    std::function<void()> when(bool possible, std::function<void()> action) {
        if (!possible) return nullptr;
        return [this, action = std::move(action)] {
            action();
            follow();
        };
    }

    bool save() {
        const Status status = buffer_.save(path());
        if (status.ok()) {
            bench().services().storage.announceChanges({path()});
            bench().browser().reload();
            bench().notify("Saved");
        }
        ui::notifyFailure(bench(), status);
        return status.ok();
    }

    // ---------------------------------------------------------------- lines

    void updateLayout(size_t columns) {
        if (columns == columns_ && buffer_.revision() == laidOut_) return;
        columns_ = columns;
        laidOut_ = buffer_.revision();
        layout_.wrap(buffer_.text(), columns);
        sourceLines_ = numberAt(layout_.lines().size() - 1);
    }

    // The line of the file that screen line `index` belongs to.
    size_t numberAt(size_t index) const {
        if (layout_.lines().empty()) return 1;
        while (layout_.lines()[index].number == 0) index--;
        return layout_.lines()[index].number;
    }

    TextLayout::Line currentLine() {
        updateLayout(std::max(columns_, kFewestColumns));
        return layout_.lines()[layout_.lineOf(buffer_.cursor())];
    }

    int linesPerPage() const { return std::max(1, static_cast<int>(pageHeight_ / lineHeight_) - 1); }

    void moveLines(int by) {
        const TextLayout::Line from = currentLine();
        const auto count = static_cast<long>(layout_.lines().size());
        const long to = std::clamp(static_cast<long>(layout_.lineOf(buffer_.cursor())) + by, 0L, count - 1);
        const size_t column = TextLayout::shown(partOf(from.start, buffer_.cursor())).size();
        buffer_.moveTo(TextLayout::positionAt(buffer_.text(), layout_.lines()[static_cast<size_t>(to)], column));
    }

    std::string_view partOf(size_t start, size_t end) const { return std::string_view(buffer_.text()).substr(start, end - start); }

    // `at` counts from the start of the text.
    void moveToPoint(ui::Painter& p, ui::Point at) {
        const auto index = static_cast<size_t>(std::max(0.0f, at.y / lineHeight_));
        const TextLayout::Line line = layout_.lines()[std::min(index, layout_.lines().size() - 1)];
        // A tap on the right half of a letter puts the cursor after it.
        const float x = at.x + p.width(Font::Small, "0") / 2;
        const size_t shown = p.canvas().fitLength(Font::Small, TextLayout::shown(partOf(line.start, line.end)), std::max(0.0f, x));
        buffer_.moveTo(TextLayout::positionAt(buffer_.text(), line, shown));
        tapped_.reset();
    }

    // ---------------------------------------------------------------- the view

    // Keeps the cursor on the screen with the next frame.
    void follow() { following_ = true; }

    void scrollTo(float lineTop) {
        // At least one line above the cursor and two below it.
        const float highest = std::max(0.0f, lineTop - lineHeight_);
        scroll_ = std::clamp(scroll_, std::min(highest, lineTop + 4 * lineHeight_ - pageHeight_), highest);
        following_ = false;
    }

    void drawNumber(ui::Painter& p, size_t number, float right, float y) {
        if (number == 0) return;
        const std::string text = std::to_string(number);
        const float width = p.width(Font::Small, text);
        p.label(Font::Small, text, {right - width, y}, color::faint, width + 1);
    }

    void drawLine(ui::Painter& p, size_t index, const ui::Rect& rect, bool current) {
        const TextLayout::Line line = layout_.lines()[index];
        const std::string shown = TextLayout::shown(partOf(line.start, line.end));
        p.canvas().text(Font::Small, shown, {rect.x, rect.y}, color::text);
        if (current) {
            const float x = rect.x + p.width(Font::Small, TextLayout::shown(partOf(line.start, buffer_.cursor())));
            p.fill({x, rect.y, p.u(kCaretWidth), p.height(Font::Small)}, color::accent);
        }
    }

    TextBuffer buffer_;
    TextLayout layout_;
    size_t columns_ = 0, laidOut_ = 0, sourceLines_ = 1;
    float scroll_ = 0, lineHeight_ = 1, pageHeight_ = 1;
    bool following_ = false;
    std::optional<ui::Point> tapped_;
};

}  // namespace

ui::FileHandler textEditor() {
    return {"Text editor", Icon::Rename, nullptr, [](ui::Workbench& bench, const ui::OpenRequest& request) {
                TextBuffer buffer;
                if (const Status status = buffer.load(request.path); !status.ok()) ui::notifyFailure(bench, status);
                else bench.show(std::make_unique<TextEditor>(bench, request.path, std::move(buffer)));
            }};
}

}  // namespace inode::viewers
