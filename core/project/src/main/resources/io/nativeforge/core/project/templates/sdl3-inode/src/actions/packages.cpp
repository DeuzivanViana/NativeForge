#include "actions/actions.h"
#include "actions/support.h"
#include "base/format.h"
#include "files/path.h"
#include "ui/dialog.h"
#include "ui/opening.h"

namespace inode::actions {
namespace {

constexpr int kIconSize = 192;  // pixels

struct PackageSheet {
    browser::PackageInfo info;
    std::string icon;  // a PNG file, when the package has one that can be drawn
};

browser::Facts factsOf(const browser::PackageInfo& info, const std::string& path) {
    return {{"Package", info.id},
            {"Version", info.version + "  (" + std::to_string(info.versionCode) + ")"},
            {"Runs on", format("API %d or newer", info.minSdk)},
            {"Made for", format("API %d", info.targetSdk)},
            {"File", path}};
}

void install(Workbench& bench, const std::string& path) {
    ui::notifyFailure(bench, bench.services().packages.install(path));
}

void showSheet(Workbench& bench, const ui::OpenRequest& request, const PackageSheet& sheet) {
    Status ignored;  // the sheet is as useful without the icon
    std::unique_ptr<ui::Picture> icon = sheet.icon.empty() ? nullptr : bench.pictures().load(sheet.icon, ignored);
    std::vector<ui::Dialog::Button> buttons{{"Browse", ui::ButtonStyle::Plain, [&bench, request] { archiveBrowser().open(bench, request); }}};
    const bool isInstalled = bench.browser().active().place().kind() == browser::Place::Kind::Apps;
    if (isInstalled) buttons.push_back({"Open app", ui::ButtonStyle::Primary, [&bench, id = sheet.info.id] { ui::notifyFailure(bench, bench.services().packages.launch(id)); }});
    else buttons.push_back({"Install", ui::ButtonStyle::Primary, [&bench, request] { install(bench, request.path); }});
    bench.show(std::make_unique<ui::FactsDialog>(bench, sheet.info.label, factsOf(sheet.info, request.path), std::move(buttons), std::move(icon)));
}

// Android reads a package slowly enough to need a worker. What it cannot read is still an archive.
void open(Workbench& bench, const ui::OpenRequest& request) {
    const auto sheet = std::make_shared<PackageSheet>();
    const std::string folder = bench.services().storage.scratchFolder();
    bench.run(
        "Reading " + std::string(files::nameOf(request.path)),
        [&packages = bench.services().packages, path = request.path, folder, sheet](Progress&) {
            const std::optional<browser::PackageInfo> info = packages.read(path);
            if (!info) return Status::success();
            sheet->info = *info;
            const std::string icon = files::join(folder, files::uniqueName(folder, "icon.png"));
            if (files::makeFolders(folder).ok() && packages.saveIcon(path, icon, kIconSize).ok()) sheet->icon = icon;
            return Status::success();
        },
        ui::onSuccess(bench, [&bench, request, sheet] {
            if (sheet->info.id.empty()) archiveBrowser().open(bench, request);
            else showSheet(bench, request, *sheet);
        }));
}

bool isInstallable(const Target& target) {
    return target.isOneFile() && target.rows.front().kind == files::Kind::Package && files::extensionOf(target.rows.front().name) == "apk";
}

}  // namespace

ui::Action installPackage() {
    return {"Install", Icon::Install, [](Workbench& bench, const Target& target) {
                ui::withRealFile(bench, target.place, target.rows.front(), [&bench](const std::string& path) { install(bench, path); });
            }, isInstallable};
}

ui::FileHandler packageSheet() {
    return {"App package", Icon::Package, [](files::Kind kind) { return kind == files::Kind::Package; }, open};
}

}  // namespace inode::actions
