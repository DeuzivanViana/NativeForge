/* Shows a 3D model with textures: assets/flight_helmet.glb, a pilot's helmet with leather,
   rubber, metal, glass and wood. Drag to turn it, pinch to zoom.

   To show your own model, put a .glb with PNG textures in assets/ and change MODEL_FILE. Tap the
   file in the explorer to examine it in the IDE's model viewer. */
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "shader.h"

#include <math.h>

#define MODEL_FILE "assets/flight_helmet.glb"
#define GLASS_MATERIAL 6 /* the helmet's lenses; raylib's own default material is number 0 */

/* Loads the model, ready for the shader. */
static Model load_model(Shader shader)
{
    Model model = LoadModel(MODEL_FILE);

    /* The normal maps need to know which way the texture runs over each triangle. */
    for (int i = 0; i < model.meshCount; i++) GenMeshTangents(&model.meshes[i]);

    /* A material without some map gets a texture that changes nothing. */
    Image image = GenImageColor(1, 1, WHITE);
    const Texture2D white = LoadTextureFromImage(image);
    ImageClearBackground(&image, BLACK);
    const Texture2D black = LoadTextureFromImage(image);
    ImageClearBackground(&image, (Color){128, 128, 255, 255});
    const Texture2D flat = LoadTextureFromImage(image);
    UnloadImage(image);

    for (int m = 0; m < model.materialCount; m++) {
        model.materials[m].shader = shader;
        MaterialMap *maps = model.materials[m].maps;
        if (maps[MATERIAL_MAP_METALNESS].texture.id == 0) maps[MATERIAL_MAP_METALNESS].texture = black;
        if (maps[MATERIAL_MAP_ROUGHNESS].texture.id == 0) maps[MATERIAL_MAP_ROUGHNESS].texture = white;
        if (maps[MATERIAL_MAP_OCCLUSION].texture.id == 0) maps[MATERIAL_MAP_OCCLUSION].texture = white;
        if (maps[MATERIAL_MAP_NORMAL].texture.id == 0) maps[MATERIAL_MAP_NORMAL].texture = flat;

        const int used[] = {MATERIAL_MAP_ALBEDO, MATERIAL_MAP_METALNESS, MATERIAL_MAP_ROUGHNESS, MATERIAL_MAP_NORMAL, MATERIAL_MAP_OCCLUSION};
        for (int i = 0; i < 5; i++) {
            /* Smaller copies for when the model is far: without them the details flicker. */
            if (maps[used[i]].texture.width <= 1) continue;
            GenTextureMipmaps(&maps[used[i]].texture);
            SetTextureFilter(maps[used[i]].texture, TEXTURE_FILTER_TRILINEAR);
        }
    }
    if (model.materialCount > GLASS_MATERIAL) model.materials[GLASS_MATERIAL].maps[MATERIAL_MAP_ALBEDO].color.a = 70;
    return model;
}

static Shader load_shader(void)
{
    Shader shader = LoadShaderFromMemory(VERTEX_SHADER, FRAGMENT_SHADER);
    shader.locs[SHADER_LOC_MAP_ROUGHNESS] = GetShaderLocation(shader, "roughnessMap");
    shader.locs[SHADER_LOC_MAP_OCCLUSION] = GetShaderLocation(shader, "occlusionMap");
    return shader;
}

/* A strong warm light in front, a soft blue one on the other side and one behind for the outline. */
static void place_lights(Shader shader, float yaw)
{
    const Vector3 from[3] = {{0.5f, 0.7f, 0.7f}, {-0.9f, 0.2f, 0.5f}, {-0.3f, 0.6f, -0.9f}};
    const Vector3 color[3] = {{1.3f, 1.2f, 1.1f}, {0.25f, 0.3f, 0.4f}, {1.0f, 1.05f, 1.2f}};
    Vector3 direction[3];
    /* They go around with the camera, so the side in view is always lit. */
    for (int i = 0; i < 3; i++) direction[i] = Vector3RotateByAxisAngle(Vector3Normalize(from[i]), (Vector3){0, 1, 0}, yaw);
    SetShaderValueV(shader, GetShaderLocation(shader, "lightDirection"), direction, SHADER_UNIFORM_VEC3, 3);
    SetShaderValueV(shader, GetShaderLocation(shader, "lightColor"), color, SHADER_UNIFORM_VEC3, 3);
}

int main(void)
{
    SetConfigFlags(FLAG_MSAA_4X_HINT); /* smooth edges */
    InitWindow(0, 0, "@PROJECT_NAME@");
    SetTargetFPS(60);

    /* 1/360 of the screen's short side, at most 480 dp on tablets: the text fits any screen. */
    const float unit = fminf(fminf((float)GetScreenWidth(), (float)GetScreenHeight()), 480 * fmaxf(1.0f, GetWindowScaleDPI().x)) / 360.0f;
    const int text = (int)(16 * unit), margin = (int)(16 * unit);

    /* Loading takes a moment: say so first. */
    BeginDrawing();
    ClearBackground((Color){24, 26, 31, 255});
    DrawText("Loading the model...", margin, margin * 3, text, GRAY);
    EndDrawing();

    const Shader shader = load_shader();
    const Model model = load_model(shader);
    const BoundingBox box = GetModelBoundingBox(model);
    const Vector3 center = Vector3Scale(Vector3Add(box.min, box.max), 0.5f);
    const float radius = fmaxf(Vector3Distance(box.min, box.max) / 2, 0.001f);
    const bool loaded = FileExists(MODEL_FILE); /* without it raylib shows a cube */
    int triangles = 0;
    for (int i = 0; i < model.meshCount; i++) triangles += model.meshes[i].triangleCount;

    float yaw = 0.45f, pitch = 0.2f, zoom = 1.2f, spin = 0.3f;
    float last_pinch = 0;
    Vector2 last_touch = {0};
    bool dragging = false;

    while (!WindowShouldClose()) {
        const float width = (float)GetScreenWidth(), height = (float)GetScreenHeight();

        /* One finger turns the model, two fingers zoom. */
        const Vector2 touch = GetMousePosition();
        if (GetTouchPointCount() >= 2) {
            const float pinch = Vector2Distance(GetTouchPosition(0), GetTouchPosition(1));
            if (last_pinch > 0 && pinch > 0) zoom *= pinch / last_pinch;
            last_pinch = pinch;
            dragging = false;
        } else {
            last_pinch = 0;
            if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
                if (dragging) {
                    yaw -= (touch.x - last_touch.x) * 0.0025f / unit;
                    pitch += (touch.y - last_touch.y) * 0.0025f / unit;
                }
                dragging = true;
                spin = 0;
                last_touch = touch;
            } else {
                dragging = false;
            }
        }
        zoom = Clamp(zoom * (1 + GetMouseWheelMove() * 0.1f), 0.5f, 6.0f);
        yaw += spin * GetFrameTime(); /* turns on its own until it is touched */
        pitch = Clamp(pitch, -1.5f, 1.5f);

        Camera3D camera = {0};
        camera.target = center;
        camera.up = (Vector3){0, 1, 0};
        camera.projection = CAMERA_PERSPECTIVE;
        /* 40 degrees across the short side, so the model fits upright and sideways. */
        camera.fovy = width < height ? 2 * atanf(tanf(20 * DEG2RAD) * height / width) * RAD2DEG : 40;
        const float distance = radius / sinf(20 * DEG2RAD) / zoom;
        camera.position = Vector3Add(center, Vector3Scale((Vector3){sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch)}, distance));

        SetShaderValue(shader, GetShaderLocation(shader, "eye"), &camera.position, SHADER_UNIFORM_VEC3);
        place_lights(shader, yaw);

        BeginDrawing();
        ClearBackground((Color){24, 26, 31, 255});
        DrawRectangleGradientV(0, 0, (int)width, (int)height, (Color){52, 56, 66, 255}, (Color){18, 19, 23, 255});
        rlSetClipPlanes(distance * 0.05, distance + radius * 2);
        BeginMode3D(camera);
        DrawModel(model, (Vector3){0}, 1.0f, WHITE);
        EndMode3D();
        if (loaded) DrawText(TextFormat("%d triangles, %d materials", triangles, model.materialCount - 1), margin, margin * 3, text, LIGHTGRAY);
        else DrawText("Could not load " MODEL_FILE, margin, margin * 3, text, ORANGE);
        DrawText("Drag to turn, pinch to zoom", margin, (int)height - margin * 3, text, GRAY);
        EndDrawing();
    }

    CloseWindow();
    return 0;
}
