#include "actions/actions.h"
#include "actions/support.h"
#include "archive/zip_writer.h"
#include "base/utf8.h"
#include "browser/apps_place.h"
#include "files/operations.h"
#include "files/path.h"

namespace inode::actions {
namespace {

using browser::InstalledApp;
using browser::Packages;

bool isApp(const Target& target) { return target.isOne() && target.in(browser::Place::Kind::Apps); }
bool areApps(const Target& target) { return !target.rows.empty() && target.in(browser::Place::Kind::Apps); }

void showApps(Workbench& bench, const Target&) {
    const auto found = std::make_shared<std::vector<InstalledApp>>();
    Packages& packages = bench.services().packages;
    bench.run(
        "Looking for apps",
        [&packages, found](Progress&) {
            *found = packages.installed();
            return found->empty() ? Status::failure("No apps to show here") : Status::success();
        },
        ui::onSuccess(bench, [&bench, &packages, found] {
            bench.browser().open(std::make_shared<browser::AppsPlace>(std::move(*found), packages.seesAll(), bench.browser().active().placePtr()));
        }));
}

// ---------------------------------------------------------------- saving

// "Notes 1.2.apk", without what a file name cannot have.
std::string fileNameFor(const InstalledApp& app, std::string_view extension) {
    std::string name = app.info.label + " " + app.info.version;
    for (char& c : name) {
        if (std::string_view("/\\:*?\"<>|\n").find(c) != std::string_view::npos) c = '_';
    }
    constexpr size_t kLongest = 200;
    return name.substr(0, utf8Start(name, kLongest)) + std::string(extension);
}

// An app in several parts becomes an .apks file, a ZIP with all of them, as other installers read it.
Status saveApp(const Packages& packages, const InstalledApp& app, const std::string& folder, Progress& progress, Report& report) {
    if (app.parts > 1) {
        const std::string target = files::join(folder, files::uniqueName(folder, fileNameFor(app, ".apks")));
        Report parts;
        const Status status = archive::createZip(packages.parts(app.info.id), target, progress, parts);
        if (status.ok()) report.done++;
        report.bytes += parts.bytes;
        return status;
    }
    return files::copyAs(app.path, files::join(folder, files::uniqueName(folder, fileNameFor(app, ".apk"))), progress, report);
}

std::string destinationFor(Workbench& bench) {
    if (const std::string other = bench.browser().other().place().writableFolder(); !other.empty()) return other;
    return files::join(bench.services().storage.volumes().front().path, "Download");
}

void saveApps(Workbench& bench, const Target& target) {
    const auto& place = static_cast<const browser::AppsPlace&>(*target.place);
    std::vector<InstalledApp> apps;
    for (const browser::Row& row : target.rows) {
        if (const InstalledApp* app = place.find(row)) apps.push_back(*app);
    }
    const std::string folder = destinationFor(bench);
    ui::runFileWork(
        bench, "Saving " + nameOf(target) + " to " + folder, "Saved in " + std::string(files::nameOf(folder)) + ":",
        [&packages = bench.services().packages, apps, folder](Progress& progress, Report& report) {
            for (const InstalledApp& app : apps) {
                const Status status = saveApp(packages, app, folder, progress, report);
                if (status.wasCancelled()) return status;
                if (!status.ok()) report.fail(status);
            }
            return Status::success();
        },
        [&bench] { bench.browser().active().clearSelection(); });
}

// An action that hands the package name of one app to the phone.
using Ask = Status (Packages::*)(const std::string& id);
ui::Action asks(std::string label, Icon icon, Ask ask) {
    return {std::move(label), icon, [ask](Workbench& bench, const Target& target) {
                ui::notifyFailure(bench, (bench.services().packages.*ask)(target.rows.front().id));
            }, isApp};
}

}  // namespace

ui::Action installedApps() { return {"Installed apps", Icon::Apps, showApps}; }

ui::Action saveAppFiles() { return {"Save APK", Icon::Save, saveApps, areApps}; }

ui::Action launchApp() { return asks("Open app", Icon::Launch, &Packages::launch); }

ui::Action appSettings() { return asks("App settings", Icon::Settings, &Packages::showSettings); }

ui::Action uninstallApp() {
    ui::Action action = asks("Uninstall", Icon::Delete, &Packages::uninstall);
    action.isDangerous = true;
    return action;
}

}  // namespace inode::actions
