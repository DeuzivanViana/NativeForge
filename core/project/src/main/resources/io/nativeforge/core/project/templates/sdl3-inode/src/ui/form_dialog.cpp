#include "ui/form_dialog.h"

#include <algorithm>

#include "base/utf8.h"

namespace inode::ui {
namespace {

constexpr float kFieldHeight = 44, kSwitchHeight = 40, kGap = 10;
constexpr float kTrackWidth = 40, kTrackHeight = 22;
constexpr size_t kLongestText = 1024;

}  // namespace

FormDialog::FormDialog(Workbench& bench, std::string title, std::string submitLabel, std::vector<Field> fields, std::vector<Switch> switches,
                       Submit submit)
    : Dialog(bench, std::move(title), {{"Cancel"}, {std::move(submitLabel), ButtonStyle::Primary}}),
      fields_(std::move(fields)),
      switches_(std::move(switches)),
      submit_(std::move(submit)) {}

void FormDialog::onKey(Key key) {
    if (key == Key::Backspace) {
        popUtf8(fields_[focus_].text);
        error_.clear();
    } else if (key == Key::Tab) {
        focus_ = (focus_ + 1) % fields_.size();
    } else if (key == Key::Enter) {
        submit();
    }
}

void FormDialog::onText(std::string_view text) {
    if (fields_[focus_].text.size() + text.size() <= kLongestText) fields_[focus_].text += text;
    error_.clear();
}

void FormDialog::press(const Button& button) {
    if (button.style != ButtonStyle::Primary) Dialog::press(button);
    else submit();
}

FormDialog::Answer FormDialog::answer() const {
    Answer answer;
    for (const Field& field : fields_) answer.texts.push_back(field.text);
    for (const Switch& item : switches_) answer.switches.push_back(item.on);
    return answer;
}

std::string FormDialog::note() const {
    if (!error_.empty()) return error_;
    return preview_ ? preview_(answer()) : std::string();
}

void FormDialog::submit() {
    const Status status = submit_(answer());
    if (status.ok()) bench().close(*this);
    else error_ = status.message();
}

float FormDialog::fieldHeight(const Painter& p) const {
    const bool labelled = fields_.size() > 1;
    return p.u(kFieldHeight + kGap) + (labelled ? p.height(Font::Small) + p.u(4) : 0);
}

float FormDialog::bodyHeight(Painter& p, float width) {
    const std::string note = this->note();
    return fieldHeight(p) * static_cast<float>(fields_.size()) + p.u(kSwitchHeight) * static_cast<float>(switches_.size()) +
           (note.empty() ? 0 : p.paragraphHeight(Font::Small, note, width));
}

void FormDialog::drawBody(Painter& p, const Rect& body) {
    Rect content = body;
    for (size_t i = 0; i < fields_.size(); i++) drawField(p, i, content.cutTop(fieldHeight(p)));
    for (Switch& item : switches_) drawSwitch(p, item, content.cutTop(p.u(kSwitchHeight)));
    if (const std::string note = this->note(); !note.empty()) {
        p.paragraph(Font::Small, note, {content.x, content.y}, content.w, error_.empty() ? color::muted : color::accent);
    }
}

void FormDialog::drawField(Painter& p, size_t index, Rect rect) {
    const Field& field = fields_[index];
    const bool focused = index == focus_;
    if (fields_.size() > 1) {
        p.label(Font::Small, field.label, {rect.x, rect.y}, color::muted, rect.w);
        rect.cutTop(p.height(Font::Small) + p.u(4));
    }
    const Rect box = rect.cutTop(p.u(kFieldHeight));
    p.fill(box, color::background, radius::medium);
    p.outline(box, focused ? color::accent : color::line, radius::medium);
    Rect inside = box.inset(p.u(12), 0);
    const float caret = p.u(8);
    inside.w -= caret + p.u(2);
    const float width = p.labelLeft(inside, Font::Body, field.text, color::bright, Elide::Middle);
    // A block cursor, like a terminal.
    if (focused) p.fill({inside.x + width + p.u(1), box.y + p.u(12), caret, box.h - p.u(24)}, color::accent, 1.5f);
    p.touch().onTap(box, [this, index] { focus_ = index; });
}

void FormDialog::drawSwitch(Painter& p, Switch& item, const Rect& rect) {
    Rect content = rect;
    const Rect side = content.cutRight(p.u(kTrackWidth));
    p.labelLeft(content, Font::Body, item.label, color::text);
    const Rect track{side.x, side.center().y - p.u(kTrackHeight) / 2, side.w, p.u(kTrackHeight)};
    p.fill(track, item.on ? color::accent : color::line, kTrackHeight / 2);
    const float knob = track.h - p.u(6);
    p.fill({item.on ? track.right() - knob - p.u(3) : track.x + p.u(3), track.y + p.u(3), knob, knob}, item.on ? color::background : color::muted,
           (kTrackHeight - 6) / 2);
    p.touch().onTap(rect, [&item] { item.on = !item.on; });
}

void askText(Workbench& bench, std::string title, std::string initial, std::function<Status(const std::string&)> submit) {
    bench.show(std::make_unique<FormDialog>(
        bench, std::move(title), "OK", std::vector<FormDialog::Field>{{"", std::move(initial)}}, std::vector<FormDialog::Switch>{},
        [submit = std::move(submit)](const FormDialog::Answer& answer) { return submit(answer.texts.front()); }));
}

}  // namespace inode::ui
