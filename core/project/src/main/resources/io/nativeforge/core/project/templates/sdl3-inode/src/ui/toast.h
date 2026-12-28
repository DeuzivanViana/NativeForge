#pragma once

#include <cstdint>
#include <string>

#include "ui/painter.h"
#include "ui/workbench.h"

namespace inode::ui {

// A message near the bottom that goes away by itself.
class Toast {
public:
    void show(std::string message, Tone tone);
    void draw(Painter& painter);
    bool isShown() const { return !message_.empty(); }

private:
    std::string message_;
    Tone tone_ = Tone::Info;
    uint64_t until_ = 0;  // 0: counts from the first frame that shows it
};

}  // namespace inode::ui
