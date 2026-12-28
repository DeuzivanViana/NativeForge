#include "actions/actions.h"
#include "actions/support.h"
#include "base/format.h"
#include "files/checksum.h"
#include "ui/dialog.h"
#include "ui/opening.h"

namespace inode::actions {
namespace {

bool holdsFolder(const Target& target) {
    for (const browser::Row& row : target.rows) {
        if (row.directory) return true;
    }
    return false;
}

browser::Facts factsOf(const files::Totals& totals) {
    return {{"Total size", formatSize(totals.bytes) + "  (" + formatCount(totals.bytes) + " bytes)"},
            {"Files", formatCount(totals.files)},
            {"Folders", formatCount(totals.folders)}};
}

void showProperties(Workbench& bench, const Target& target) {
    browser::Facts facts;
    if (target.isOne()) facts = target.place->describe(target.rows.front());
    // What is inside folders has to be counted.
    if (!target.isReal() || (target.isOne() && !holdsFolder(target))) {
        ui::showFacts(bench, nameOf(target), facts);
        return;
    }
    const auto totals = std::make_shared<files::Totals>();
    bench.run(
        "Measuring " + nameOf(target), [paths = target.paths(), totals](Progress& progress) { return files::measure(paths, *totals, progress); },
        ui::onSuccess(bench, [&bench, totals, facts, title = nameOf(target)]() mutable {
            const browser::Facts counted = factsOf(*totals);
            facts.insert(facts.end(), counted.begin(), counted.end());
            ui::showFacts(bench, title, facts);
        }));
}

void showChecksums(Workbench& bench, const std::string& name, const std::string& path) {
    const auto found = std::make_shared<std::vector<files::Checksum>>();
    bench.run(
        "Checksums of " + name, [path, found](Progress& progress) { return files::checksums(path, *found, progress); },
        ui::onSuccess(bench, [&bench, name, found] {
            browser::Facts facts;
            for (const files::Checksum& checksum : *found) facts.push_back({checksum.algorithm, checksum.value});
            ui::showFacts(bench, name, std::move(facts));
        }));
}

}  // namespace

ui::Action properties() {
    return {"Properties", Icon::Info, showProperties, [](const Target& target) { return target.isOne() || areOnDisk(target); }};
}

ui::Action checksums() {
    return {"Checksums", Icon::Checksum, [](Workbench& bench, const Target& target) {
                const browser::Row row = target.rows.front();
                ui::withRealFile(bench, target.place, row, [&bench, row](const std::string& path) { showChecksums(bench, row.name, path); });
            }, [](const Target& target) { return target.isOneFile(); }};
}

}  // namespace inode::actions
