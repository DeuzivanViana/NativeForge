#include <chrono>
#include <thread>

#include "actions/catalog.h"
#include "check.h"
#include "fake_canvas.h"
#include "temp_folder.h"
#include "ui/app.h"
#include "viewers/viewers.h"

using namespace inode;
using ui::PointerAction;

namespace {

class FakeStorage final : public browser::Storage {
public:
    explicit FakeStorage(const TempFolder& folder) : root_(folder.path()) {}
    std::vector<browser::Volume> volumes() const override { return {{"Phone", root_}}; }
    std::vector<browser::Volume> shortcuts() const override { return {}; }
    std::string scratchFolder() const override { return root_ + "/.scratch"; }
    Access access() const override { return granted ? Access::Granted : Access::Denied; }
    std::string accessHint() const override { return "Please allow"; }
    Status requestAccess() override {
        granted = canAsk;
        return canAsk ? Status::success() : Status::failure("Cannot ask");
    }
    Status openAppSettings() override { return Status::success(); }
    void announceChanges(const std::vector<std::string>& paths) override { announced.insert(announced.end(), paths.begin(), paths.end()); }

    bool granted = true, canAsk = true;
    std::vector<std::string> announced;

private:
    std::string root_;
};

class FakeApps final : public browser::OtherApps {
public:
    Status open(const std::string& path) override {
        opened = path;
        return Status::success();
    }
    Status share(const std::string&) override { return Status::failure("nobody to share with"); }
    void copyText(const std::string& text) override { copied = text; }
    std::string copiedText() const override { return copied; }
    std::string opened, copied;
};

class FakePackages final : public browser::Packages {
public:
    std::optional<browser::PackageInfo> read(const std::string&) const override {
        return browser::PackageInfo{"Notes", "org.example.notes", "1.2", 12, 26, 36};
    }
    Status saveIcon(const std::string&, const std::string&, int) const override { return Status::failure("none"); }
    Status install(const std::string& path) override {
        installedPath = path;
        return Status::success();
    }
    std::vector<browser::InstalledApp> installed() const override { return apps; }
    bool seesAll() const override { return seesEverything; }
    std::vector<std::string> parts(const std::string&) const override { return partPaths; }
    Status saveInstalledIcon(const std::string&, const std::string&, int) const override { return Status::failure("none"); }
    Status launch(const std::string& id) override { return note("open " + id); }
    Status showSettings(const std::string& id) override { return note("settings " + id); }
    Status uninstall(const std::string& id) override { return note("uninstall " + id); }

    std::string installedPath, asked;
    std::vector<browser::InstalledApp> apps;
    std::vector<std::string> partPaths;
    bool seesEverything = true;

private:
    Status note(std::string request) {
        asked = std::move(request);
        return Status::success();
    }
};

class FakeSettings final : public browser::SettingsStore {
public:
    browser::Settings load() override { return saved; }
    void save(const browser::Settings& settings) override { saved = settings; }
    browser::Settings saved;
};

class FakePicture final : public ui::Picture {
public:
    explicit FakePicture(int& drawn) : drawn_(drawn) {}
    void draw(const ui::Rect&, bool) const override { drawn_++; }

private:
    int& drawn_;
};

// Opens no picture, but has a thumbnail for every one.
class FakePictures final : public ui::PictureLoader {
public:
    std::unique_ptr<ui::Picture> load(const std::string&, Status& status) override {
        status = Status::failure("no pictures here");
        return nullptr;
    }
    ui::Pixels decodeSquare(const std::string&, int side, float) const override { return {side, side, {255}}; }
    std::unique_ptr<ui::Picture> upload(const ui::Pixels&) override { return std::make_unique<FakePicture>(drawn); }
    int drawn = 0;
};

// The whole program without a window, driven by what is written on its screen.
class Screen {
public:
    explicit Screen(const TempFolder& folder) : storage(folder) {
        ui::Features features = actions::builtInFeatures();
        for (ui::FileHandler& viewer : viewers::builtInViewers()) features.handlers.push_back(std::move(viewer));
        app = std::make_unique<ui::App>(ui::App::Parts{{storage, apps, packages}, settings, pictures, std::move(features), nullptr});
        app->resize({{0, 0, 360, 780}, {0, 24, 360, 740}, 1});
        draw();
    }

    void draw() {
        now_ += 500;  // whatever slides in has arrived
        app->update(now_);
        canvas_.texts.clear();
        app->draw(canvas_, now_);
        canvas_.texts.clear();
        now_ += 500;
        app->draw(canvas_, now_);
    }

    bool shows(const std::string& text) const { return canvas_.find(text) != nullptr; }

    void tap(const std::string& text) { press(text, 50); }
    void hold(const std::string& text) { press(text, 600); }
    void type(const std::string& text) {
        app->onText(text);
        draw();
    }
    void back() {
        app->onKey(ui::Key::Back, now_);
        draw();
    }
    void swipe(float from, float to) {
        app->onPointer(PointerAction::Down, {from, 400}, now_);
        app->onPointer(PointerAction::Move, {(from + to) / 2, 400}, now_ + 20);
        app->onPointer(PointerAction::Move, {to, 400}, now_ + 40);
        app->onPointer(PointerAction::Up, {to, 400}, now_ + 50);
        draw();
    }
    // Lets the worker finish, then shows what comes next.
    void waitForJob() {
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        draw();
        draw();
    }

    FakeStorage storage;
    FakeApps apps;
    FakePackages packages;
    FakeSettings settings;
    FakePictures pictures;
    std::unique_ptr<ui::App> app;

private:
    void press(const std::string& text, uint64_t milliseconds) {
        const FakeCanvas::Text* found = canvas_.find(text);
        if (found == nullptr) {
            check::fail(__FILE__, __LINE__, "The screen does not show " + text);
            return;
        }
        const ui::Point at{found->at.x + 2, found->at.y + 5};
        app->onPointer(PointerAction::Down, at, now_);
        app->update(now_ + milliseconds);
        app->onPointer(PointerAction::Up, at, now_ + milliseconds);
        draw();
    }

    FakeCanvas canvas_;
    uint64_t now_ = 1000;
};

}  // namespace

TEST(tappingAFolderOpensItAndBackLeaves) {
    const TempFolder folder;
    folder.write("music/song.txt", "la la");
    Screen screen(folder);
    CHECK(screen.shows("inode"));
    screen.tap("music");
    CHECK(screen.shows("song.txt"));
    screen.back();
    CHECK(!screen.shows("song.txt"));
    screen.back();
    CHECK(screen.shows("Press Back again"));
    CHECK(screen.app->isRunning());
}

TEST(aTextFileOpensInItsViewer) {
    const TempFolder folder;
    folder.write("note.txt", "first line\nsecond line");
    Screen screen(folder);
    screen.tap("note.txt");
    CHECK(screen.shows("second line"));
    screen.tap("Hex");
    CHECK(screen.shows("00000000"));
    screen.back();
    CHECK(screen.shows("inode"));
}

TEST(aLongPressOffersTheActions) {
    const TempFolder folder;
    folder.write("note.txt", "hello");
    Screen screen(folder);
    screen.hold("note.txt");
    CHECK(screen.shows("Rename"));
    CHECK(!screen.shows("Install"));
    screen.tap("Copy path");
    CHECK_EQ(folder.at("note.txt"), screen.apps.copied);
}

TEST(renamingChecksTheName) {
    const TempFolder folder;
    folder.write("a.txt", "");
    folder.write("b.txt", "");
    Screen screen(folder);
    screen.hold("a.txt");
    screen.tap("Rename");
    CHECK(screen.app->wantsKeyboard());
    for (int i = 0; i < 5; i++) screen.app->onKey(ui::Key::Backspace, 0);
    screen.type("b.txt");
    screen.app->onKey(ui::Key::Enter, 0);
    screen.draw();
    CHECK(folder.has("a.txt"));  // the name is taken: the dialog stays
    screen.app->onKey(ui::Key::Backspace, 0);
    screen.type("x");
    screen.app->onKey(ui::Key::Enter, 0);
    screen.draw();
    CHECK(folder.has("b.txx"));
    CHECK(!folder.has("a.txt"));
}

TEST(severalFilesAreRenamedWithAPreview) {
    const TempFolder folder;
    folder.write("a.txt", "1");
    folder.write("b.txt", "2");
    Screen screen(folder);
    screen.app->browser().active().selectAll();
    screen.draw();
    screen.tap("More");
    screen.tap("Rename");
    screen.type("-##");
    CHECK(screen.shows("  a-01.txt"));
    screen.app->onKey(ui::Key::Enter, 0);
    screen.waitForJob();
    CHECK_EQ("1", folder.read("a-01.txt"));
    CHECK_EQ("2", folder.read("b-02.txt"));
}

TEST(aTextFileIsEditedAndSaved) {
    const TempFolder folder;
    folder.write("note.txt", "hello");
    Screen screen(folder);
    screen.tap("note.txt");
    screen.tap("Edit");
    CHECK(screen.app->wantsKeyboard());
    screen.type("Oh, ");
    CHECK(screen.shows("Changed"));
    screen.back();
    CHECK(screen.shows("Save the changes?"));
    screen.tap("Save");
    CHECK_EQ("Oh, hello", folder.read("note.txt"));
    CHECK(screen.shows("inode"));
}

TEST(aTapMovesTheCursor) {
    const TempFolder folder;
    folder.write("note.txt", "hello");
    Screen screen(folder);
    screen.tap("note.txt");
    screen.tap("Edit");
    screen.tap("hello");  // on its first letter
    screen.type("X");
    CHECK(screen.shows("Xhello"));
    screen.tap("Undo");
    CHECK(screen.shows("hello"));
    CHECK(!screen.shows("Changed"));
}

TEST(aCopiedChecksumIsCompared) {
    const TempFolder folder;
    folder.write("a.bin", "abc");
    Screen screen(folder);
    screen.apps.copied = " BA7816BF 8F01CFEA 414140DE 5DAE2223 B00361A3 96177A9C B410FF61 F20015AD\n";
    screen.hold("a.bin");
    screen.tap("Checksums");
    screen.waitForJob();
    CHECK(screen.shows("Matches the SHA-256"));
}

TEST(deletedFilesGoToTheBinAndComeBack) {
    const TempFolder folder;
    folder.write("old.txt", "keep me");
    Screen screen(folder);
    screen.hold("old.txt");
    screen.tap("Delete");
    screen.tap("Recycle");
    screen.waitForJob();
    CHECK(!folder.has("old.txt"));
    screen.swipe(60, 300);  // from the first pane, to the right: the side panel
    screen.tap("Recycle bin");
    screen.hold("old.txt");
    screen.tap("Restore");
    screen.waitForJob();
    CHECK_EQ("keep me", folder.read("old.txt"));
}

TEST(filesAreCopiedToTheOtherPane) {
    const TempFolder folder;
    folder.write("Download/x", "");
    folder.write("a.txt", "copy me");
    Screen screen(folder);  // the second pane starts in Download
    screen.hold("a.txt");
    screen.tap("Copy");
    CHECK(screen.shows("To " + folder.at("Download")));
    screen.tap("Copy");
    screen.waitForJob();
    CHECK_EQ("copy me", folder.read("Download/a.txt"));
    CHECK(!screen.storage.announced.empty());
}

TEST(aZipIsMadeAndOpenedAsAFolder) {
    const TempFolder folder;
    folder.write("docs/readme.txt", "inside");
    Screen screen(folder);
    screen.hold("docs");
    screen.tap("Compress");
    screen.app->onKey(ui::Key::Enter, 0);
    screen.waitForJob();
    CHECK(folder.has("docs.zip"));
    screen.tap("docs.zip");
    screen.waitForJob();
    screen.tap("docs");
    CHECK(screen.shows("readme.txt"));
    screen.tap("readme.txt");
    screen.waitForJob();
    CHECK(screen.shows("inside"));
}

TEST(packagesShowWhatTheyAre) {
    const TempFolder folder;
    folder.write("notes.apk", "PK");
    Screen screen(folder);
    screen.tap("notes.apk");
    screen.waitForJob();
    CHECK(screen.shows("org.example.notes"));
    screen.tap("Install");
    CHECK_EQ(folder.at("notes.apk"), screen.packages.installedPath);
}

TEST(theStorageIsAskedForAndThenShown) {
    const TempFolder folder;
    folder.write("a.txt", "");
    Screen screen(folder);
    CHECK(!screen.shows("Allow"));
    screen.storage.granted = false;
    screen.draw();
    CHECK(screen.shows("Please allow"));
    screen.tap("Allow");
    CHECK(!screen.shows("Allow"));
}

TEST(saysWhyTheStorageCannotBeAskedFor) {
    const TempFolder folder;
    Screen screen(folder);
    screen.storage.granted = screen.storage.canAsk = false;
    screen.draw();
    screen.tap("Allow");
    CHECK(screen.shows("Cannot ask"));
    CHECK(screen.shows("Allow"));
}

TEST(aNewActionShowsUpWithoutTouchingTheScreens) {
    const TempFolder folder;
    folder.write("a.txt", "");
    FakeStorage storage(folder);
    FakeApps apps;
    FakePackages packages;
    FakeSettings settings;
    FakePictures pictures;
    ui::Features features;
    std::string ran;
    features.forRows = {{"Sing", ui::Icon::Add, [&ran](ui::Workbench&, const ui::Target& target) { ran = target.rows.front().name; }}};
    ui::App app({{storage, apps, packages}, settings, pictures, features, nullptr});
    app.resize({{0, 0, 360, 780}, {0, 0, 360, 780}, 1});
    const ui::Target target{app.browser().active().placePtr(), app.browser().active().rows()};
    app.features().forRows.front().run(app, target);
    CHECK_EQ("a.txt", ran);
}

TEST(choicesAreRemembered) {
    const TempFolder folder;
    folder.write("sub/x", "");
    Screen screen(folder);
    screen.tap("sub");
    CHECK_EQ(folder.at("sub"), screen.settings.saved.folders[0]);
    screen.app->browser().toggleBookmark(folder.at("sub"));
    screen.draw();
    CHECK_EQ(size_t{1}, screen.settings.saved.bookmarks.size());
}

TEST(installedAppsAreListedSavedAndUninstalled) {
    const TempFolder folder;
    const std::string apk = folder.write("data/base.apk", "main part"), split = folder.write("data/split.apk", "language part");
    folder.write("Download/old.txt", "");
    Screen screen(folder);
    screen.packages.apps = {{{"Notes", "org.example.notes", "1.2", 12, 26, 36}, apk, 1, false, 0},
                            {{"Maps", "org.example.maps", "3/4", 7, 26, 36}, apk, 2, false, 0},
                            {{"Dialer", "org.example.dialer", "1", 1, 26, 36}, apk, 1, true, 0},
                            {{"Gone", "org.example.gone", "1", 1, 26, 36}, folder.path() + "/gone.apk", 1, false, 0}};
    screen.packages.partPaths = {apk, split};
    screen.swipe(60, 300);
    screen.tap("Installed apps");
    screen.waitForJob();
    CHECK(screen.shows("2 apps"));
    CHECK(screen.shows("Notes"));
    CHECK(!screen.shows("Dialer"));
    CHECK(!screen.shows("Gone"));

    screen.hold("Notes");
    CHECK(!screen.shows("Rename"));
    CHECK(!screen.shows("Move"));
    screen.tap("Save APK");
    screen.waitForJob();
    CHECK_EQ("main part", folder.read("Download/Notes 1.2.apk"));
    screen.hold("Maps");
    screen.tap("Save APK");
    screen.waitForJob();
    CHECK(folder.read("Download/Maps 3_4.apks").starts_with("PK"));

    screen.hold("Notes");
    screen.tap("Uninstall");
    CHECK_EQ("uninstall org.example.notes", screen.packages.asked);
    // The system takes its time after the answer.
    CHECK(screen.shows("Notes"));
    std::filesystem::remove(apk);
    screen.draw();
    CHECK(!screen.shows("Notes"));
}

TEST(aPhoneThatHidesAppsSaysHowToSeeThem) {
    const TempFolder folder;
    Screen screen(folder);
    screen.packages.apps = {{{"Notes", "org.example.notes", "1.2", 12, 26, 36}, folder.write("base.apk", "x"), 1, false, 0}};
    screen.packages.seesEverything = false;
    screen.swipe(60, 300);
    screen.tap("Installed apps");
    screen.waitForJob();
    CHECK(screen.shows("1 app  Android hides the others"));
}

TEST(imagesShowThumbnailsOnceTheyAreMade) {
    const TempFolder folder;
    folder.write("photo.png", "pixels");
    folder.write("notes.txt", "text");
    Screen screen(folder);
    CHECK(screen.shows("TXT"));
    screen.waitForJob();
    CHECK(screen.pictures.drawn > 0);
    CHECK(!screen.shows("PNG"));
}
