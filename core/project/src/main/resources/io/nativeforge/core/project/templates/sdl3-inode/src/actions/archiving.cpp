#include "actions/actions.h"
#include "actions/support.h"
#include "archive/formats.h"
#include "archive/zip_writer.h"
#include "browser/archive_place.h"
#include "files/path.h"
#include "ui/dialog.h"
#include "ui/form_dialog.h"
#include "ui/menu_sheet.h"

namespace inode::actions {
namespace {

using browser::Place;

void askZipName(Workbench& bench, const Target& target) {
    const std::string folder = folderOf(target);
    const std::string base = target.isOne() ? target.rows.front().name : std::string(files::nameOf(folder));
    ui::askText(bench, "Compress to ZIP", base + ".zip", [&bench, folder, target](const std::string& name) {
        if (const Status valid = files::checkName(name); !valid.ok()) return valid;
        const std::string path = files::join(folder, name);
        if (files::exists(path)) return Status::failure(name + " already exists");
        ui::runFileWork(
            bench, "Compressing " + nameOf(target), "Compressed",
            [sources = target.paths(), path](Progress& progress, Report& report) { return archive::createZip(sources, path, progress, report); },
            [&bench, path] {
                bench.browser().active().clearSelection();
                if (files::exists(path)) showChanged(bench, path);
            });
        return Status::success();
    });
}

void extractAll(Workbench& bench, const std::string& path, const std::string& destination, const std::string& reveal) {
    ui::runFileWork(
        bench, "Extracting " + std::string(files::nameOf(path)), "Extracted",
        [path, destination](Progress& progress, Report& report) {
            Status status;
            const archive::ArchivePtr opened = archive::open(path, progress, status);
            if (!opened) return status;
            status = files::makeFolders(destination);
            if (!status.ok()) return status;
            progress.restart();
            return opened->extract(opened->children(""), "", destination, files::Conflict::KeepBoth, progress, report);
        },
        [&bench, reveal] { bench.browser().reveal(files::parentOf(reveal), std::string(files::nameOf(reveal))); });
}

void askWhereToExtract(Workbench& bench, const Target& target) {
    const std::string path = target.place->realPath(target.rows.front()), here = files::parentOf(path);
    const std::string folderName = archive::folderNameFor(files::nameOf(path));
    const auto to = [&bench, path](const std::string& destination, const std::string& reveal) {
        return [&bench, path, destination, reveal] { extractAll(bench, path, destination, reveal); };
    };
    const std::string own = files::uniqueName(here, folderName);
    std::vector<ui::Choice> choices{{"To the folder " + own, Icon::NewFolder, to(files::join(here, own), files::join(here, own))},
                                    {"Here", Icon::Extract, to(here, path)}};
    if (const std::string other = bench.browser().other().place().writableFolder(); !other.empty() && other != here) {
        const std::string folder = files::uniqueName(other, folderName);
        choices.push_back({"To the other pane", Icon::Mirror, to(files::join(other, folder), files::join(other, folder)), other});
    }
    ui::showMenu(bench, "Extract " + target.rows.front().name, std::move(choices));
}

bool isPacked(files::Kind kind) { return kind == files::Kind::Archive || kind == files::Kind::Package; }

void browse(Workbench& bench, const ui::OpenRequest& request) {
    const auto opened = std::make_shared<archive::ArchivePtr>();
    bench.run(
        "Reading " + std::string(files::nameOf(request.path)),
        [path = request.path, opened](Progress& progress) {
            Status status;
            *opened = archive::open(path, progress, status);
            return status;
        },
        ui::onSuccess(bench, [&bench, opened] {
            bench.browser().open(std::make_shared<browser::ArchivePlace>(*opened, "", bench.browser().active().placePtr()));
        }));
}

}  // namespace

ui::Action compress() { return {"Compress", Icon::Compress, askZipName, areOnDisk}; }

ui::Action extractArchive() {
    return {"Extract", Icon::Extract, askWhereToExtract,
            [](const Target& target) { return isOneFileOnDisk(target) && isPacked(target.rows.front().kind); }};
}

ui::Action archiveFacts() {
    return {"About this archive", Icon::Info, [](Workbench& bench, const Target& target) {
                const auto& place = static_cast<const browser::ArchivePlace&>(*target.place);
                ui::showFacts(bench, std::string(files::nameOf(place.file())), place.describeArchive());
            }, [](const Target& target) { return target.in(Place::Kind::Archive); }};
}

ui::FileHandler archiveBrowser() {
    return {"Archive", Icon::Archive, [](files::Kind kind) { return isPacked(kind); }, browse};
}

}  // namespace inode::actions
