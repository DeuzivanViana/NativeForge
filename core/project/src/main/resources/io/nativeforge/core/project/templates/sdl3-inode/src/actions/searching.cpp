#include "actions/actions.h"
#include "actions/support.h"
#include "base/format.h"
#include "browser/search_place.h"
#include "files/search.h"
#include "ui/form_dialog.h"

namespace inode::actions {
namespace {

void start(Workbench& bench, const browser::PlacePtr& from, const files::Query& query) {
    const auto found = std::make_shared<std::vector<std::string>>();
    const std::string folder = from->writableFolder(), words = query.name.empty() ? query.contents : query.name;
    bench.run(
        "Searching for " + words, [folder, query, found](Progress& progress) { return files::search(folder, query, *found, progress); },
        [&bench, from, folder, words, found](const Status& status) {
            // What was found before a cancel is still worth a look.
            const bool stopped = status.wasCancelled() && !found->empty();
            if (status.ok() && found->empty()) bench.notify("Nothing found for " + words);
            else if (status.ok() || stopped) bench.browser().open(std::make_shared<browser::SearchPlace>(folder, words, std::move(*found), from));
            else if (!status.wasCancelled()) bench.notify(status.message(), Tone::Problem);
            if (found->size() >= files::kMostResults) bench.notify("Only the first " + formatCount(files::kMostResults) + " results are listed");
        });
}

void ask(Workbench& bench, const Target& target) {
    enum { Name, Contents };
    enum { Subfolders, MatchCase };
    bench.show(std::make_unique<ui::FormDialog>(
        bench, "Search in " + target.place->title(), "Search",
        std::vector<ui::FormDialog::Field>{{"Name, or a pattern such as *.jpg", ""}, {"Text inside the file", ""}},
        std::vector<ui::FormDialog::Switch>{{"Look in subfolders", true}, {"Match case", false}},
        [&bench, from = target.place](const ui::FormDialog::Answer& answer) {
            files::Query query;
            query.name = answer.texts[Name];
            query.contents = answer.texts[Contents];
            if (query.name.empty() && query.contents.empty()) return Status::failure("Type a name or some text");
            query.subfolders = answer.switches[Subfolders];
            query.matchCase = answer.switches[MatchCase];
            query.hidden = bench.browser().view().showHidden;
            start(bench, from, query);
            return Status::success();
        }));
}

}  // namespace

ui::Action search() {
    return {"Search", Icon::Search, ask, [](const Target& target) { return !target.place->writableFolder().empty(); }};
}

}  // namespace inode::actions
