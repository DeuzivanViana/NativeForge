// The app: two panels (side by side in landscape, as tabs in portrait), a toolbar, dialogs,
// viewers, and the long operations behind them. Copy and Move always go to the other panel,
// the classic two-panel way: no destination picker needed.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "archive.h"
#include "fileops.h"
#include "jobs.h"
#include "platform.h"
#include "ui.h"

namespace inode {

// Where a panel is: a folder, or a folder inside an archive.
struct Location {
    std::string folder;                                // a real folder (inside an archive: the archive file)
    std::shared_ptr<const archive::Archive> archive;   // set while browsing an archive
    std::string inner;                                 // the folder inside the archive, "" for its root
    std::shared_ptr<const Location> outer;             // where "up" goes from the archive's root

    bool inArchive() const { return archive != nullptr; }
    std::string display() const;                       // "/sdcard/app.apk!/res/drawable", as JAR URLs write it
};

// One line of a panel: a file system item or an archive entry.
struct Row {
    std::string name;
    bool directory = false, symlink = false, broken = false;
    uint64_t size = 0, packed = 0;
    int64_t modified = 0;
    uint32_t mode = 0;
    size_t entry = 0;  // index into the archive's entries
    files::Kind kind = files::Kind::Other;
    std::string badge;
};

struct Panel {
    Location location;
    std::vector<Row> rows;
    std::set<std::string> selected;  // by name
    std::string error;               // why the folder could not be read
    float scroll = 0;
    std::vector<std::pair<Location, float>> history;  // for Back: earlier places and their scroll
    files::Space space;
    bool hasSpace = false;
    std::string reveal;              // a name to scroll to after the next reload
};

// A menu entry or a dialog button.
struct Choice {
    std::string label;
    std::function<void()> action;
    bool danger = false;
    bool enabled = true;
    std::string detail;  // small text on the right
};

// The one dialog on screen, if any: a menu, a question, a text field or an information sheet.
struct Dialog {
    enum class Kind { Menu, Confirm, Prompt, Info };
    Kind kind = Kind::Menu;
    std::string title, message;
    std::vector<Choice> choices;  // Menu: the entries; the others: the buttons
    std::vector<std::pair<std::string, std::string>> facts;  // Info: label and value
    std::string input, error;     // Prompt
    std::function<Status(const std::string&)> submit;  // Prompt: an error keeps the dialog open
    float scroll = 0;
};

enum class Screen { Browser, Image, Text, Hex };

class App {
public:
    App(SDL_Window* window, SDL_Renderer* renderer);
    ~App();

    void start();
    void handle(SDL_Event& event);
    void update();  // once per loop: long press, fling, finished jobs, permission answers
    void draw();
    bool animating() const;  // something moves on its own: keep drawing
    bool running() const { return running_; }

private:
    // ---------------------------------------------------------------- app.cpp: browsing
    void layout();
    Panel& active() { return panels_[active_]; }
    Panel& other() { return panels_[1 - active_]; }
    void open(Panel& panel, Location location, bool remember = true);
    void reload(Panel& panel);
    void reloadAll();
    void goUp(Panel& panel);
    bool goBack();
    void activate(int panelIndex, const Row& row);
    void openFile(Panel& panel, const std::string& path, files::Kind kind);
    void openArchive(Panel& panel, const std::string& path);
    // Unpacks an archive entry into the scratch folder, then calls `then` with its path.
    void unpackThen(Panel& panel, const Row& row, std::function<void(const std::string&)> then);
    void openEntry(Panel& panel, const Row& row);
    void openAsMenu(Panel& panel, const std::string& path);
    std::string pathOf(const Panel& panel, const Row& row) const;
    std::vector<std::string> selectedPaths(const Panel& panel) const;
    std::vector<size_t> selectedEntries(const Panel& panel) const;
    void toggle(Panel& panel, const std::string& name);
    void clearSelection(Panel& panel) { panel.selected.clear(); }

    // Actions on the selection (or the long-pressed row).
    void copyOrMove(bool move);
    void extractTo(Panel& from, std::vector<size_t> entries, const std::string& destination);
    void extractArchive(const std::string& archivePath, const std::string& destination);
    void deleteSelection();
    void renameRow(const std::string& name);
    void newItem(bool folder);
    void properties(Panel& panel, const Row& row);
    void archiveInfo(Panel& panel);
    void handOff(const std::string& path, bool share);
    void goToPath();

    void drawBrowser();
    void drawTopBar(const ui::Rect& rect);
    void drawPanel(int index, const ui::Rect& rect);
    void drawRow(int index, const Row& row, const ui::Rect& rect);
    void drawIcon(const Row& row, const ui::Rect& rect, bool selected);
    void drawToolbar(const ui::Rect& rect);
    void drawAccessBanner(ui::Rect& rect);
    void drawToast();

    // ---------------------------------------------------------------- dialogs.cpp
    void showMenu(std::string title, std::vector<Choice> choices);
    void showConfirm(std::string title, std::string message, std::string yes, std::function<void()> action, bool danger);
    void showPrompt(std::string title, std::string initial, std::function<Status(const std::string&)> submit);
    void showInfo(std::string title, std::vector<std::pair<std::string, std::string>> facts);
    void closeDialog();
    void itemMenu(int panelIndex, const Row& row);
    void placesMenu();
    void sortMenu();
    void moreMenu();
    void pathMenu(int panelIndex);
    void askConflict(std::vector<std::string> names, std::function<void(Conflict)> then);
    void drawDialog();
    void drawJob();
    void typed(const char* text);
    void key(SDL_Keycode key);

    // Runs `work` on the worker thread with a progress sheet; `done` runs here afterwards.
    void runJob(std::string title, Job::Work work, Job::Done done);
    void toast(std::string message, bool error = false);
    void report(const char* verb, const Status& status, const Report& report);

    // ---------------------------------------------------------------- viewers.cpp
    void viewImage(const std::string& path, std::vector<std::string> siblings);
    void viewText(const std::string& path);
    void viewHex(const std::string& path);
    void closeViewer();
    void drawImage();
    void drawTextView();
    void drawHex();
    void viewerKey(SDL_Keycode key);
    void imageFinger(const SDL_Event& event);
    void loadImage();
    void stepImage(int delta);
    void fitImage();
    void clampImage();
    void wrapText();
    ui::Rect viewerArea() const;  // the screen between the viewer's bars
    // The bar on top of every viewer: Back, the name and a line of details.
    void drawViewerBar(const std::string& title, const std::string& details);
    // The buttons along the bottom of a viewer.
    void drawViewerButtons(std::vector<Choice> buttons);

    // ---------------------------------------------------------------- state
    SDL_Window* window_;
    SDL_Renderer* renderer_;
    ui::Text text_;
    ui::Canvas canvas_;
    ui::Pointer pointer_;
    platform::StorageAccess access_;

    float width_ = 0, height_ = 0, unit_ = 1, fontUnit_ = 0;
    ui::Rect safe_;    // the screen minus status bar and cutouts
    bool dual_ = false;  // both panels side by side
    bool running_ = true;

    std::array<Panel, 2> panels_;
    int active_ = 0;
    bool showHidden_ = false;
    files::SortKey sortKey_ = files::SortKey::Name;
    bool sortDescending_ = false;

    std::unique_ptr<Dialog> dialog_;
    std::unique_ptr<Job> job_;
    Uint32 wakeEvent_ = 0;

    std::string toast_;
    bool toastError_ = false;
    Uint64 toastUntil_ = 0;
    Uint64 lastBack_ = 0;

    // Scrolling: the area being dragged, and the fling after the finger lifts.
    float* dragOffset_ = nullptr;
    float dragMax_ = 0;
    float flingVelocity_ = 0;
    Uint64 lastUpdate_ = 0;

    // Viewers.
    Screen screen_ = Screen::Browser;
    std::string viewPath_;
    struct Image {
        SDL_Texture* texture = nullptr;
        float w = 0, h = 0;
        float zoom = 1, fitZoom = 1, x = 0, y = 0;  // top-left of the image on screen
        std::vector<std::string> siblings;          // the other pictures of the folder
        size_t index = 0;
        int originalW = 0, originalH = 0;           // before any scaling down to fit a texture
        uint64_t bytes = 0;
        std::string error;
        // Two-finger pinch.
        SDL_FingerID fingers[2] = {0, 0};
        SDL_FPoint points[2] = {};
        int fingerCount = 0;
        bool pinched = false;  // ignore the mouse until every finger is up
        Uint64 lastTap = 0;
    } image_;
    struct TextView {
        struct Line {
            size_t start, length;
            size_t number;  // the source line number on its first piece, 0 on wrapped pieces
        };
        std::string data;
        std::vector<Line> lines;
        size_t sourceLines = 0;
        uint64_t bytes = 0;
        bool truncated = false, binary = false, latin1 = false;
        float scroll = 0;
        int columns = 0;
    } textView_;
    struct HexView {
        files::File file;
        uint64_t size = 0;
        float scroll = 0;  // in pixels; one row per 16 (or 8) bytes
        int bytesPerRow = 16;
    } hex_;
};

}  // namespace inode
