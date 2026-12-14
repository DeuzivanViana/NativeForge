// Strata's look (a dark theme with a teal accent, sized for fingers), touch scrolling, the top
// bar and tabs, and the file picker.
#include <SDL3/SDL.h>
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include "app.h"
#include "imgui_internal.h"  // ClearActiveID(): a drag that becomes a scroll must not press a button

namespace strata {

namespace {

constexpr size_t kMaxRecent = 8;
constexpr const char* kHistorySeparator = "\n-- ----\n";

std::string listsPath(const char* name) { return platform::privateFolder() + "/" + name; }

bool hasDatabaseName(const std::string& name) {
    for (const char* ext : {".db", ".sqlite", ".sqlite3", ".db3", ".s3db", ".sl3"}) {
        size_t n = std::strlen(ext);
        if (name.size() > n && name.compare(name.size() - n, n, ext) == 0) return true;
    }
    return false;
}

}  // namespace

// ---------------------------------------------------------------- style

void setupStyle(App& app, float scale) {
    app.scale = scale;
    ImGuiStyle& style = ImGui::GetStyle();
    ImGui::StyleColorsDark(&style);
    style.WindowPadding = ImVec2(10, 10);
    style.FramePadding = ImVec2(10, 7);
    style.ItemSpacing = ImVec2(8, 7);
    style.ItemInnerSpacing = ImVec2(6, 5);
    style.CellPadding = ImVec2(8, 5);
    style.ScrollbarSize = 6;
    style.GrabMinSize = 18;
    style.WindowRounding = 0;
    style.ChildRounding = 6;
    style.FrameRounding = 6;
    style.PopupRounding = 8;
    style.GrabRounding = 6;
    style.TabRounding = 6;
    style.WindowBorderSize = 0;
    style.FrameBorderSize = 0;
    style.TouchExtraPadding = ImVec2(3, 3);
    style.ScaleAllSizes(scale);
    style.FontSizeBase = 15.0f;
    style.FontScaleDpi = scale;

    ImVec4* c = style.Colors;
    const ImVec4 bg(0.043f, 0.051f, 0.067f, 1.0f), panel(0.071f, 0.082f, 0.106f, 1.0f), raised(0.11f, 0.125f, 0.16f, 1.0f);
    const ImVec4 accent = color::accent;
    c[ImGuiCol_Text] = color::text;
    c[ImGuiCol_TextDisabled] = color::dim;
    c[ImGuiCol_WindowBg] = bg;
    c[ImGuiCol_ChildBg] = panel;
    c[ImGuiCol_PopupBg] = ImVec4(0.08f, 0.09f, 0.12f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(0.16f, 0.18f, 0.23f, 1.0f);
    c[ImGuiCol_FrameBg] = raised;
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.14f, 0.16f, 0.21f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.16f, 0.19f, 0.25f, 1.0f);
    c[ImGuiCol_Button] = raised;
    c[ImGuiCol_ButtonHovered] = ImVec4(0.15f, 0.18f, 0.23f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(accent.x * 0.5f, accent.y * 0.5f, accent.z * 0.5f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.09f, 0.13f, 0.15f, 1.0f);
    c[ImGuiCol_HeaderHovered] = ImVec4(accent.x * 0.22f, accent.y * 0.22f, accent.z * 0.22f, 1.0f);
    c[ImGuiCol_HeaderActive] = ImVec4(accent.x * 0.4f, accent.y * 0.4f, accent.z * 0.4f, 1.0f);
    c[ImGuiCol_CheckMark] = accent;
    c[ImGuiCol_SliderGrab] = accent;
    c[ImGuiCol_SliderGrabActive] = accent;
    c[ImGuiCol_TableHeaderBg] = raised;
    c[ImGuiCol_TableBorderStrong] = ImVec4(0.16f, 0.18f, 0.23f, 1.0f);
    c[ImGuiCol_TableBorderLight] = ImVec4(0.12f, 0.14f, 0.18f, 1.0f);
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.025f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.25f, 0.28f, 0.34f, 1.0f);
    c[ImGuiCol_Separator] = ImVec4(0.16f, 0.18f, 0.23f, 1.0f);
    c[ImGuiCol_TextSelectedBg] = ImVec4(accent.x, accent.y, accent.z, 0.30f);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f);

    // Fonts: the phone's own Roboto for text and a monospaced font for SQL and data.
    // Dear ImGui 1.92+ renders glyphs on demand at any size, so no glyph ranges are needed.
    ImGuiIO& io = ImGui::GetIO();
    auto firstFont = [&](std::initializer_list<const char*> paths) -> ImFont* {
        for (const char* path : paths) {
            if (::access(path, R_OK) == 0) {
                if (ImFont* font = io.Fonts->AddFontFromFileTTF(path)) return font;
            }
        }
        return nullptr;
    };
    app.uiFont = firstFont({"/system/fonts/Roboto-Regular.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"});
    app.monoFont = firstFont({"/system/fonts/DroidSansMono.ttf", "/system/fonts/NotoSansMono-Regular.ttf",
                              "/system/fonts/CutiveMono.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"});
    if (app.uiFont == nullptr) app.uiFont = io.Fonts->AddFontDefaultVector();
    if (app.monoFont == nullptr) app.monoFont = app.uiFont;
    io.FontDefault = app.uiFont;
}

// ---------------------------------------------------------------- touch scrolling

void touchScroll(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const ImGuiID velocityX = ImGui::GetID("##flingX"), velocityY = ImGui::GetID("##flingY");
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    if (hovered && !io.WantTextInput && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 8.0f * scale)) {
        // Past a few pixels the touch is a scroll, not a tap on whatever is under the finger.
        if (ImGui::GetActiveID() != 0 && ImGui::GetActiveID() != window->MoveId) ImGui::ClearActiveID();
        ImGui::SetScrollX(window, window->Scroll.x - io.MouseDelta.x);
        ImGui::SetScrollY(window, window->Scroll.y - io.MouseDelta.y);
        float dt = io.DeltaTime > 0 ? io.DeltaTime : 1.0f / 60.0f;
        storage->SetFloat(velocityX, io.MouseDelta.x / dt);
        storage->SetFloat(velocityY, io.MouseDelta.y / dt);
        return;
    }
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && hovered) {
        storage->SetFloat(velocityX, 0);
        storage->SetFloat(velocityY, 0);
        return;
    }
    // After the finger lifts, keep sliding and slow down: a fling.
    float vx = storage->GetFloat(velocityX), vy = storage->GetFloat(velocityY);
    if (std::fabs(vx) < 5 && std::fabs(vy) < 5) return;
    ImGui::SetScrollX(window, window->Scroll.x - vx * io.DeltaTime);
    ImGui::SetScrollY(window, window->Scroll.y - vy * io.DeltaTime);
    float decay = std::pow(0.05f, io.DeltaTime);  // loses 95% of its speed per second
    storage->SetFloat(velocityX, vx * decay);
    storage->SetFloat(velocityY, vy * decay);
}

// ---------------------------------------------------------------- state

void showToast(App& app, std::string text, bool error) {
    app.toast = std::move(text);
    app.toastError = error;
    app.toastUntil = ImGui::GetTime() + (error ? 5.0 : 3.0);
}

bool queryRunning(const App& app) {
    return app.running.valid() && app.running.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

void loadLists(App& app) {
    std::ifstream recent(listsPath("strata-recent.txt"));
    for (std::string line; std::getline(recent, line);) {
        if (!line.empty()) app.recent.push_back(line);
    }
    std::ifstream history(listsPath("strata-history.sql"));
    std::stringstream all;
    all << history.rdbuf();
    std::string text = all.str();
    for (size_t start = 0; start < text.size();) {
        size_t end = text.find(kHistorySeparator, start);
        std::string item = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!item.empty()) app.history.push_back(item);
        if (end == std::string::npos) break;
        start = end + std::strlen(kHistorySeparator);
    }
}

void saveLists(const App& app) {
    std::ofstream recent(listsPath("strata-recent.txt"));
    for (const std::string& path : app.recent) recent << path << '\n';
    std::ofstream history(listsPath("strata-history.sql"));
    for (size_t i = 0; i < app.history.size(); i++) history << (i ? kHistorySeparator : "") << app.history[i];
}

void openDatabase(App& app, const std::string& path, bool writable) {
    if (queryRunning(app)) {
        showToast(app, "Wait for the running query to finish (or stop it).", true);
        return;
    }
    std::string error;
    if (!app.db.open(path, writable, error)) {
        showToast(app, path.substr(path.rfind('/') + 1) + ": " + error, true);
        return;
    }
    // Reopening the current file (to allow or stop writes) keeps the table, filter and SQL.
    bool reopening = !app.table.empty() && !app.recent.empty() && app.recent.front() == path;
    app.schema = app.db.schema();
    app.facts = app.db.facts();
    app.checkLines.clear();
    app.pickerOpen = false;
    if (!reopening) {
        app.table.clear();
        for (const SchemaObject& object : app.schema) {
            if (object.type == "table" && object.name.rfind("sqlite_", 0) != 0) {
                app.table = object.name;
                break;
            }
        }
        app.filter[0] = '\0';
        app.appliedFilter.clear();
        app.orderBy.clear();
        app.offset = 0;
        app.hasResult = false;
        app.tab = Tab::Browse;
    }
    app.pageDirty = true;
    app.recent.erase(std::remove(app.recent.begin(), app.recent.end(), path), app.recent.end());
    app.recent.insert(app.recent.begin(), path);
    if (app.recent.size() > kMaxRecent) app.recent.resize(kMaxRecent);
    saveLists(app);
}

void closeDatabase(App& app) {
    if (queryRunning(app)) {
        app.db.interrupt();
        app.running.wait();
    }
    app.db.close();
    app.schema.clear();
    app.page = Result{};
    app.pickerOpen = true;
}

void loadFolder(App& app, const std::string& folder) {
    app.folder = folder;
    app.entries.clear();
    DIR* dir = ::opendir(folder.c_str());
    if (dir == nullptr) return;
    while (dirent* item = ::readdir(dir)) {
        std::string name = item->d_name;
        if (name == "." || name == "..") continue;
        Entry entry;
        entry.name = name;
        entry.path = folder == "/" ? "/" + name : folder + "/" + name;
        struct stat info {};
        if (::stat(entry.path.c_str(), &info) != 0) continue;
        entry.folder = S_ISDIR(info.st_mode);
        entry.size = info.st_size;
        if (!entry.folder) {
            // The 16-byte header says it for sure, whatever the file is called.
            entry.sqlite = info.st_size >= 512 && isSqliteFile(entry.path);
            if (!app.showAllFiles && !entry.sqlite && !hasDatabaseName(name)) continue;
        } else if (name[0] == '.' && !app.showAllFiles) {
            continue;
        }
        app.entries.push_back(std::move(entry));
        if (app.entries.size() >= 2000) break;
    }
    ::closedir(dir);
    std::sort(app.entries.begin(), app.entries.end(), [](const Entry& a, const Entry& b) {
        if (a.folder != b.folder) return a.folder;
        return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
    });
}

// ---------------------------------------------------------------- the frame

bool handleBack(App& app) {
    if (app.viewedRow >= 0) {
        app.viewedRow = -1;
        return true;
    }
    if (app.pickerOpen && app.db.isOpen()) {
        app.pickerOpen = false;
        return true;
    }
    if (!app.pickerOpen && app.db.isOpen()) {
        app.pickerOpen = true;
        return true;
    }
    return false;
}

static bool segment(const char* label, bool selected, float width) {
    if (selected) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(color::accent.x * 0.22f, color::accent.y * 0.22f, color::accent.z * 0.22f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, color::accent);
    }
    bool pressed = ImGui::Button(label, ImVec2(width, 0));
    if (selected) ImGui::PopStyleColor(2);
    return pressed;
}

void drawApp(App& app) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("Strata", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus);

    // Top bar: name, the open file and its mode, and the button to the picker.
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    ImGui::TextColored(color::accent, "STRATA");
    ImGui::PopFont();
    if (app.db.isOpen()) {
        const std::string& path = app.db.path();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(path.substr(path.rfind('/') + 1).c_str());
        ImGui::SameLine();
        ImGui::TextColored(app.db.writable() ? color::error : color::dim, app.db.writable() ? "[RW]" : "[RO]");
    }
    const char* openLabel = app.pickerOpen && app.db.isOpen() ? "Back" : "Open";
    ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(openLabel).x - ImGui::GetStyle().FramePadding.x * 2);
    if (ImGui::Button(openLabel)) {
        if (app.pickerOpen && app.db.isOpen()) app.pickerOpen = false;
        else {
            app.pickerOpen = true;
            loadFolder(app, app.folder);
        }
    }

    if (app.pickerOpen || !app.db.isOpen()) {
        drawPicker(app);
    } else {
        static const char* const names[] = {"Browse", "Schema", "SQL", "Info"};
        float width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 3) / 4;
        for (int i = 0; i < 4; i++) {
            if (i) ImGui::SameLine();
            if (segment(names[i], static_cast<int>(app.tab) == i, width)) app.tab = static_cast<Tab>(i);
        }
        switch (app.tab) {
            case Tab::Browse: drawBrowse(app); break;
            case Tab::Schema: drawSchema(app); break;
            case Tab::Sql: drawSql(app); break;
            case Tab::Info: drawInfo(app); break;
        }
    }

    // The toast floats over the bottom of the screen.
    if (ImGui::GetTime() < app.toastUntil) {
        ImDrawList* draw = ImGui::GetForegroundDrawList();
        float pad = 12 * app.scale;
        float wrap = viewport->WorkSize.x - pad * 4;
        ImVec2 size = ImGui::CalcTextSize(app.toast.c_str(), nullptr, false, wrap);
        ImVec2 min(viewport->WorkPos.x + pad, viewport->WorkPos.y + viewport->WorkSize.y - size.y - pad * 4);
        ImVec2 max(viewport->WorkPos.x + viewport->WorkSize.x - pad, min.y + size.y + pad * 2);
        draw->AddRectFilled(min, max, ImGui::GetColorU32(app.toastError ? ImVec4(0.35f, 0.08f, 0.1f, 0.97f) : ImVec4(0.06f, 0.24f, 0.22f, 0.97f)), 10 * app.scale);
        draw->AddText(nullptr, 0.0f, ImVec2(min.x + pad, min.y + pad), ImGui::GetColorU32(color::text), app.toast.c_str(), nullptr, wrap);
    }
    ImGui::End();
}

// ---------------------------------------------------------------- the file picker

void drawPicker(App& app) {
    using platform::Access;
    if (platform::storageAccess() != Access::Granted) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.22f, 0.12f, 0.05f, 1.0f));
        ImGui::BeginChild("permission", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::TextWrapped("%s", platform::storageAccess() == Access::Asking
                                     ? "Waiting for the storage permission..."
                                     : "Without storage access only this app's own folders can be listed.");
        if (platform::storageAccess() == Access::Denied && ImGui::Button("Allow access")) platform::requestStorageAccess();
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    if (ImGui::Button("Create the sample shop database")) {
        std::string path = platform::privateFolder() + "/sample-shop.db";
        std::string error;
        if (createSampleDatabase(path, error)) {
            openDatabase(app, path, false);
            showToast(app, "Made " + path + ": 5 tables, a view, indexes and triggers.");
        } else {
            showToast(app, "Could not make the sample: " + error, true);
        }
    }

    if (!app.recent.empty()) {
        ImGui::SeparatorText("Recent");
        for (const std::string& path : std::vector<std::string>(app.recent)) {
            ImGui::PushID(path.c_str());
            if (ImGui::Selectable(path.substr(path.rfind('/') + 1).c_str())) openDatabase(app, path, false);
            ImGui::SameLine();
            ImGui::TextDisabled("%s", path.substr(0, path.rfind('/')).c_str());
            ImGui::PopID();
        }
    }

    ImGui::SeparatorText("Places");
    float x = 0, max = ImGui::GetContentRegionAvail().x;
    for (const platform::Place& place : platform::places()) {
        float width = ImGui::CalcTextSize(place.label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
        if (x > 0 && x + width < max) ImGui::SameLine();
        else x = 0;
        x += width + ImGui::GetStyle().ItemSpacing.x;
        if (ImGui::Button(place.label.c_str())) loadFolder(app, place.path);
    }

    if (app.folder.empty()) loadFolder(app, platform::storageRoot());
    if (ImGui::Button("Up") && app.folder != "/") {
        size_t slash = app.folder.rfind('/');
        loadFolder(app, slash == 0 || slash == std::string::npos ? "/" : app.folder.substr(0, slash));
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("All files", &app.showAllFiles)) loadFolder(app, app.folder);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", app.folder.c_str());

    ImGui::BeginChild("files", ImVec2(0, 0), ImGuiChildFlags_Borders);
    touchScroll(app.scale);
    if (app.entries.empty()) ImGui::TextDisabled("No folders or databases here.");
    std::string next;
    for (const Entry& entry : app.entries) {
        ImGui::PushID(entry.path.c_str());
        if (entry.folder) {
            ImGui::PushStyleColor(ImGuiCol_Text, color::text);
            if (ImGui::Selectable((entry.name + "/").c_str(), false, 0, ImVec2(0, ImGui::GetFrameHeight()))) next = entry.path;
            ImGui::PopStyleColor();
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, entry.sqlite ? color::accent : color::dim);
            if (ImGui::Selectable(entry.name.c_str(), false, 0, ImVec2(0, ImGui::GetFrameHeight()))) openDatabase(app, entry.path, false);
            ImGui::PopStyleColor();
            ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize("000.0 MiB  SQLite").x);
            ImGui::TextDisabled("%s%s", humanSize(static_cast<double>(entry.size)).c_str(), entry.sqlite ? "  SQLite" : "");
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (!next.empty()) loadFolder(app, next);
}

}  // namespace strata
