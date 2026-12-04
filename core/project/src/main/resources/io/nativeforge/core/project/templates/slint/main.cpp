// A Slint app: the screen is described in app.slint, the logic lives here in C++.
//
// NativeForge runs the Slint compiler on app.slint before building, which writes app.h with an
// App class: properties become get_/set_ functions and callbacks become on_ functions.
// slint_nativeforge.h shows Slint full screen in NativeForge's SDL3 host.
#include "app.h"

#include <slint_nativeforge.h>

#include <string>

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    if (!slint_nativeforge::init()) return 1;

    auto ui = App::create();

    // A callback declared in app.slint and implemented in C++.
    ui->on_greet([](slint::SharedString name) -> slint::SharedString {
        std::string text(name);
        if (text.empty()) return "Type your name first.";
        return slint::SharedString("Hello, " + text + "! Nice to meet you.");
    });

    // Slint tells which text field has the focus; Android's keyboard is shown by the host.
    ui->on_show_keyboard([](bool show) { slint_nativeforge::show_keyboard(show); });

    ui->run();  // returns when the app is closed
    return 0;
}
