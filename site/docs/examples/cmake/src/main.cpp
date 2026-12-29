#include "raylib.h"
#include "score.h"

int main() {
    InitWindow(0, 0, "CMake game");
    SetTargetFPS(60);
    int score = 0;
    double last = -10.0;
    while (!WindowShouldClose() && !IsKeyPressed(KEY_BACK)) {
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            score += pointsFor(GetTime() - last);
            last = GetTime();
        }
        BeginDrawing();
        ClearBackground(BLACK);
        DrawText(TextFormat("%d", score), 60, 120, GetScreenWidth() / 6, RAYWHITE);
        EndDrawing();
    }
    CloseWindow();
    return 0;
}
