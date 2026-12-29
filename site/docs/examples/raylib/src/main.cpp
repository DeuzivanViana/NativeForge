#include "raylib.h"

#include <algorithm>

// raylib keeps this small file in the app's private storage, so the record survives a restart.
constexpr const char* kSaveFile = "catch-best.txt";

static int loadBest() {
    char* text = LoadFileText(kSaveFile);  // null the first time; raylib logs a warning
    const int best = text != nullptr ? TextToInteger(text) : 0;
    UnloadFileText(text);
    return best;
}

int main() {
    InitWindow(0, 0, "Catch");  // 0 x 0: the whole screen
    SetTargetFPS(60);

    // Optional picture: when assets/star.png is missing, the program draws a circle instead.
    const Texture2D star = LoadTexture("assets/star.png");
    int score = 0;
    int best = loadBest();
    float fall = 0.0f;
    Vector2 target = {GetScreenWidth() / 2.0f, 0.0f};

    while (!WindowShouldClose()) {
        if (IsKeyPressed(KEY_BACK)) break;  // Android's Back; raylib does nothing with it by itself

        // Sizes come from the screen: phones differ a lot in pixels.
        const float width = static_cast<float>(GetScreenWidth());
        const float height = static_cast<float>(GetScreenHeight());
        const float unit = std::min(width, height) / 360.0f;
        const float radius = 32 * unit;

        fall += GetFrameTime() * (0.25f + 0.02f * static_cast<float>(score));
        target.y = fall * height;
        const bool caught = IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&  // a tap counts as a click
                            CheckCollisionPointCircle(GetMousePosition(), target, radius * 1.4f);
        if (caught) score++;
        if (score > best) {
            best = score;
            SaveFileText(kSaveFile, TextFormat("%d", best));
        }
        if (caught || fall > 1.0f) {
            if (!caught) score = 0;
            fall = 0.0f;
            target.x = static_cast<float>(GetRandomValue(static_cast<int>(radius), static_cast<int>(width - radius)));
        }

        BeginDrawing();
        ClearBackground({24, 26, 33, 255});
        if (IsTextureValid(star)) {
            DrawTexturePro(star, {0, 0, static_cast<float>(star.width), static_cast<float>(star.height)},
                           {target.x - radius, target.y - radius, radius * 2, radius * 2}, {0, 0}, 0, WHITE);
        } else {
            DrawCircleV(target, radius, GOLD);
        }
        DrawText(TextFormat("Score %d   Best %d", score, best), static_cast<int>(16 * unit), static_cast<int>(40 * unit),
                 static_cast<int>(24 * unit), RAYWHITE);
        EndDrawing();
    }

    UnloadTexture(star);
    CloseWindow();
    return 0;
}
