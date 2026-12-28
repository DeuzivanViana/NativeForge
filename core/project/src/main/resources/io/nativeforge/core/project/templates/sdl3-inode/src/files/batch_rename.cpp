#include "files/batch_rename.h"

#include <algorithm>
#include <set>

#include "files/listing.h"
#include "files/operations.h"
#include "files/path.h"

namespace inode::files {
namespace {

std::string replacedAll(std::string text, const std::string& find, const std::string& replace) {
    if (find.empty()) return text;
    for (size_t at = 0; (at = text.find(find, at)) != std::string::npos; at += replace.size()) text.replace(at, find.size(), replace);
    return text;
}

std::string padded(uint64_t number, size_t digits) {
    const std::string text = std::to_string(number);
    return text.size() >= digits ? text : std::string(digits - text.size(), '0') + text;
}

std::string filledIn(const std::string& pattern, const std::string& name, uint64_t number) {
    std::string out;
    for (size_t at = 0; at < pattern.size();) {
        if (pattern[at] == '*') {
            out += name;
            at++;
        } else if (pattern[at] == '#') {
            const size_t end = std::min(pattern.find_first_not_of('#', at), pattern.size());
            out += padded(number, end - at);
            at = end;
        } else {
            out += pattern[at++];
        }
    }
    return out;
}

// "photo.jpg" -> "photo" and ".jpg". Folders and names that only start with a dot have no extension.
size_t stemLength(const std::string& path, std::string_view name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string_view::npos || dot == 0) return name.size();
    Item item;
    return stat(path, item).ok() && item.directory ? name.size() : dot;
}

bool changes(const Renaming& renaming) { return renaming.from != renaming.to; }

struct Step {
    std::string now;  // where the file is: its old name, or where it stepped aside to
    Renaming plan;
};

}  // namespace

std::vector<Renaming> planRenames(const std::vector<std::string>& paths, const RenameRule& rule) {
    std::vector<Renaming> plan;
    uint64_t number = rule.first;
    for (const std::string& path : paths) {
        const std::string name(nameOf(path));
        const size_t stem = stemLength(path, name);
        const std::string changed = replacedAll(name.substr(0, stem), rule.find, rule.replace);
        const std::string filled = rule.pattern.empty() ? changed : filledIn(rule.pattern, changed, number++);
        // Without the check an emptied name would turn "a.txt" into the hidden file ".txt".
        plan.push_back({path, join(parentOf(path), filled.empty() ? "" : filled + name.substr(stem))});
    }
    return plan;
}

Status checkRenames(const std::vector<Renaming>& plan) {
    std::set<std::string> leaving, taken;
    for (const Renaming& renaming : plan) leaving.insert(renaming.from);
    for (const Renaming& renaming : plan) {
        const std::string name = renaming.to.substr(std::min(renaming.to.size(), join(parentOf(renaming.from), "").size()));
        if (const Status valid = checkName(name); !valid.ok()) return valid;
        if (!taken.insert(renaming.to).second) return Status::failure("Two files would be named " + name);
        if (!leaving.contains(renaming.to) && exists(renaming.to)) return Status::failure(name + " already exists");
    }
    if (std::none_of(plan.begin(), plan.end(), changes)) return Status::failure("This changes no name");
    return Status::success();
}

void renameAll(const std::vector<Renaming>& plan, Progress& progress, Report& report) {
    std::set<std::string> wanted;
    for (const Renaming& renaming : plan) {
        if (changes(renaming)) wanted.insert(renaming.to);
    }
    // Files whose name another one gets step aside first.
    std::vector<Step> steps;
    for (const Renaming& renaming : plan) {
        if (!changes(renaming)) continue;
        Step step{renaming.from, renaming};
        if (wanted.contains(renaming.from)) {
            const std::string folder = parentOf(renaming.from);
            step.now = join(folder, uniqueName(folder, ".inode-renaming"));
            if (const Status status = rename(renaming.from, step.now); !status.ok()) {
                report.fail(status);
                continue;
            }
        }
        steps.push_back(std::move(step));
    }
    // It cannot be cancelled: a file that stepped aside needs a name again.
    progress.setTotals(0, steps.size());
    for (const Step& step : steps) {
        progress.setCurrent(nameOf(step.plan.to));
        if (const Status status = rename(step.now, step.plan.to); status.ok()) {
            report.done++;
        } else {
            report.fail(status);
            const std::string folder = parentOf(step.plan.from);
            if (step.now != step.plan.from) (void)rename(step.now, join(folder, uniqueName(folder, nameOf(step.plan.from))));
        }
        progress.addItem();
    }
}

}  // namespace inode::files
