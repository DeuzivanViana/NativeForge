#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/dialog.h"

namespace inode::ui {

// Text fields and switches with one answer. A submit that fails keeps the dialog open and shows why.
class FormDialog final : public Dialog {
public:
    struct Field {
        std::string label;
        std::string text;  // what it starts with
    };
    struct Switch {
        std::string label;
        bool on = false;
    };
    struct Answer {
        std::vector<std::string> texts;
        std::vector<bool> switches;
    };
    using Submit = std::function<Status(const Answer&)>;
    using Preview = std::function<std::string(const Answer&)>;

    FormDialog(Workbench& bench, std::string title, std::string submitLabel, std::vector<Field> fields, std::vector<Switch> switches, Submit submit);

    // Text below the fields that follows what is typed: what the answer would do.
    void setPreview(Preview preview) { preview_ = std::move(preview); }

    void onKey(Key key) override;
    void onText(std::string_view text) override;
    bool wantsKeyboard() const override { return true; }

protected:
    float bodyHeight(Painter& painter, float width) override;
    void drawBody(Painter& painter, const Rect& body) override;
    void press(const Button& button) override;
    bool closesOutside() const override { return false; }

private:
    float fieldHeight(const Painter& painter) const;
    void drawField(Painter& painter, size_t index, Rect rect);
    void drawSwitch(Painter& painter, Switch& item, const Rect& rect);
    Answer answer() const;
    std::string note() const;  // the error, or else the preview
    void submit();

    std::vector<Field> fields_;
    std::vector<Switch> switches_;
    Submit submit_;
    Preview preview_;
    size_t focus_ = 0;
    std::string error_;
};

// One text field.
void askText(Workbench& bench, std::string title, std::string initial, std::function<Status(const std::string&)> submit);

}  // namespace inode::ui
