#include "ui/workbench.h"

#include "base/format.h"

namespace inode::ui {
namespace {

std::string sentenceFor(const std::string& verb, const Status& status, const Report& report) {
    const std::string items = formatCount(report.done) + (report.done == 1 ? " item" : " items");
    if (status.wasCancelled()) return "Cancelled after " + items;
    if (!status.ok()) return status.message();
    std::string out = verb + " " + items;
    if (report.bytes > 0) out += " (" + formatSize(report.bytes) + ")";
    if (report.skipped > 0) out += ", " + formatCount(report.skipped) + " skipped";
    if (report.failed > 0) out += ", " + formatCount(report.failed) + " failed: " + report.firstError;
    return out;
}

}  // namespace

void notifyFailure(Workbench& bench, const Status& status) {
    if (!status.ok()) bench.notify(status.message(), Tone::Problem);
}

Job::Done onSuccess(Workbench& bench, std::function<void()> next) {
    return [&bench, next = std::move(next)](const Status& status) {
        if (status.ok()) next();
        else if (!status.wasCancelled()) bench.notify(status.message(), Tone::Problem);
    };
}

void runFileWork(Workbench& bench, std::string title, std::string verb, FileWork work, std::function<void()> then) {
    const auto report = std::make_shared<Report>();
    bench.run(
        std::move(title), [work = std::move(work), report](Progress& progress) { return work(progress, *report); },
        [&bench, report, verb = std::move(verb), then = std::move(then)](const Status& status) {
            const bool clean = status.ok() && report->failed == 0;
            bench.notify(sentenceFor(verb, status, *report), clean ? Tone::Info : Tone::Problem);
            bench.browser().reload();
            if (then) then();
        });
}

}  // namespace inode::ui
