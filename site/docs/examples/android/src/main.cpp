#include "raylib.h"

#include <nf/android.hpp>

#include <algorithm>
#include <string>

// Numbers of our own choice: each answer comes back with the number of its request.
enum Request { kAllow = 1, kText = 2, kNote = 3 };

int main() {
    InitWindow(0, 0, "Reminder");
    SetTargetFPS(60);

    std::string status = "Tap to write a reminder";
    while (!WindowShouldClose()) {
        if (IsKeyPressed(KEY_BACK)) break;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            // Requests never wait: the program keeps drawing while the user decides.
            if (nf::notify::status() == NF_OK) nf::dialog::input(kText, "Remind me of", "Buy bread");
            else nf::notify::request(kAllow);
        }
        while (const auto event = nf::poll()) {
            if (event->type == NF_EVENT_PERMISSION && event->id == kAllow) {
                status = event->ok() ? "Allowed. Tap again" : "Notifications are off";
            } else if (event->type == NF_EVENT_DIALOG && event->id == kText && event->ok()) {
                nf::notify::show(kNote, "Reminder", event->text);
                nf::haptics::play(NF_HAPTIC_CLICK);
                status = "Saved: " + event->text;
            } else if (event->type == NF_EVENT_NOTIFICATION) {
                status = "Opened from the notification";
            }
        }

        const int size = std::max(20, std::min(GetScreenWidth(), GetScreenHeight()) / 18);
        BeginDrawing();
        ClearBackground({24, 26, 33, 255});
        DrawText(status.c_str(), size, size * 3, size, RAYWHITE);
        EndDrawing();
    }
    CloseWindow();
    return 0;
}
