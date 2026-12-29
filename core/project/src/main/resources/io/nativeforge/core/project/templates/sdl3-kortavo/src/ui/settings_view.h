#pragma once

#include "ui/screen.h"

namespace kortavo::ui {

// What is set once for all projects. The home screen shows it as a tab, the editor over itself.
class SettingsView {
public:
    explicit SettingsView(Host& host) : host_(host) {}

    void draw(Painter& p, const Rect& rect);

private:
    Host& host_;
    Scroll scroll_, looks_, previews_, formats_, sizes_, rates_, codecs_;
    float length_ = 0;
};

}  // namespace kortavo::ui
