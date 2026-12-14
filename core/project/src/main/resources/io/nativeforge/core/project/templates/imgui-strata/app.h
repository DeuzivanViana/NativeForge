// Strata's screen state and the functions that draw it with Dear ImGui (ui.cpp and views.cpp).
#pragma once

#include <future>
#include <string>
#include <vector>

#include "imgui.h"
#include "strata.h"

namespace strata {

enum class Tab { Browse, Schema, Sql, Info };

struct Entry {
    std::string name, path;
    bool folder = false, sqlite = false;
    long long size = 0;
};

struct App {
    Database db;
    std::vector<SchemaObject> schema;
    bool pickerOpen = true;
    Tab tab = Tab::Browse;
    float scale = 1.0f;
    ImFont* uiFont = nullptr;
    ImFont* monoFont = nullptr;

    // File picker
    std::string folder;
    std::vector<Entry> entries;
    bool showAllFiles = false;
    std::vector<std::string> recent;

    // Browse
    std::string table;
    char filter[512] = "";
    std::string appliedFilter;
    std::string orderBy;
    bool descending = false;
    long long offset = 0;
    int pageSize = 100;
    long long total = -1;
    bool pageDirty = true;
    Result page;
    int viewedRow = -1;  // index into page.rows shown in the row viewer, -1 for none

    // SQL
    char sql[16384] = "";
    std::future<Result> running;
    Result result;
    bool hasResult = false;
    std::vector<std::string> history;

    // Info
    std::vector<std::pair<std::string, std::string>> facts;
    std::future<std::vector<std::string>> checking;
    std::vector<std::string> checkLines;

    // A message at the bottom of the screen for a few seconds.
    std::string toast;
    bool toastError = false;
    double toastUntil = 0;
    bool askWrites = false;  // the "Allow writes?" confirmation is open
};

// ui.cpp
void setupStyle(App& app, float scale);
void touchScroll(float scale);  // drag with a finger to scroll the current window, with a fling
void showToast(App& app, std::string text, bool error = false);
void openDatabase(App& app, const std::string& path, bool writable);
void closeDatabase(App& app);
void loadFolder(App& app, const std::string& folder);
void loadLists(App& app);
void saveLists(const App& app);
bool queryRunning(const App& app);
void drawApp(App& app);
bool handleBack(App& app);  // true when Back closed something; false means leave the app
void drawPicker(App& app);

// views.cpp
void drawBrowse(App& app);
void drawSchema(App& app);
void drawSql(App& app);
void drawInfo(App& app);
// The rows of a result in a scrolling table; with firstColumnIsRowid, column 0 is hidden.
// Returns the index of a tapped row, or -1.
int drawGrid(App& app, const char* id, const Result& result, long long firstNumber, bool sortable,
             bool firstColumnIsRowid, ImVec2 size);

// Colours of the theme, also used for text.
namespace color {
inline const ImVec4 accent{0.18f, 0.83f, 0.75f, 1.0f};    // teal
inline const ImVec4 dim{0.47f, 0.52f, 0.60f, 1.0f};
inline const ImVec4 text{0.86f, 0.89f, 0.93f, 1.0f};
inline const ImVec4 number{0.98f, 0.75f, 0.36f, 1.0f};    // amber
inline const ImVec4 blob{0.75f, 0.58f, 0.98f, 1.0f};      // violet
inline const ImVec4 error{0.98f, 0.44f, 0.44f, 1.0f};
inline const ImVec4 ok{0.40f, 0.87f, 0.50f, 1.0f};
}  // namespace color

}  // namespace strata
