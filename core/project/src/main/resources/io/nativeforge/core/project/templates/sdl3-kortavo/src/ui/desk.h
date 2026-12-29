#pragma once

#include <memory>

#include "studio/session.h"
#include "ui/screen.h"

namespace kortavo::ui {

class Panel;

// What the parts of the editor work with: the open project, and the place where a panel can be opened.
class Desk {
public:
    virtual ~Desk() = default;

    virtual studio::Session& session() = 0;
    virtual Host& host() = 0;
    virtual void open(std::unique_ptr<Panel> panel) = 0;
    virtual void closePanel() = 0;
    virtual void showSettings() = 0;
};

}  // namespace kortavo::ui
