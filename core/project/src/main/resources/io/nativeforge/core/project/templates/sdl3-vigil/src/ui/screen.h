#pragma once

#include "station/station.h"
#include "ui/gui.h"
#include "ui/owner_lock.h"
#include "ui/phone.h"

namespace vigil::ui {

// What every screen may use.
struct Context {
    station::Station& station;
    Phone& phone;
    OwnerLock& owner;
};

// One tab. draw() runs on every frame while it is open.
class Screen {
public:
    explicit Screen(Context context) : context_(context) {}
    virtual ~Screen() = default;
    virtual const char* title() const = 0;
    virtual void draw(Gui& gui, const Rect& area) = 0;

protected:
    Context context_;
};

}  // namespace vigil::ui
