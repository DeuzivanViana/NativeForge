#include <algorithm>

#include "check.h"
#include "storage/clip.h"
#include "storage/clip_store.h"
#include "storage/journal.h"
#include "storage/settings.h"
#include "support.h"

using namespace vigil;
using namespace vigil::storage;

namespace {

const security::Key kKey = security::randomArray<security::Key>();
const std::vector<uint8_t> kPicture{0xFF, 0xD8, 1, 2, 3};
const media::VideoFormat kFormat{{640, 480}, 0, {0x67, 0x42, 0x00, 0x1E}, {0x68, 0xCE}};

std::unique_ptr<ClipRecorder> recordSome(const std::string& folder, const std::string& id, int frames) {
    ClipInfo info;
    info.id = id;
    info.startedAt = 1'700'000'000;
    info.kind = vision::Kind::Motion;
    auto recorder = ClipRecorder::begin(folder, kKey, info, kPicture);
    for (int i = 0; recorder && i < frames; i++) recorder->add(kFormat, {i * 100'000, i % 10 == 0, std::vector<uint8_t>(3000, static_cast<uint8_t>(i))});
    return recorder;
}

}  // namespace

TEST(aRecordingCanBeReadFromAnywhere) {
    const support::TemporaryFolder folder;
    auto recorder = recordSome(folder.file(), "20260101-120000-abcd1234", 60);
    CHECK(recorder->update(vision::Kind::Person, 90));
    CHECK(recorder->setPicture({9, 9}));
    recorder->close();
    const auto info = finishClip(folder.file(), recorder->path(), kKey, false);
    CHECK(info && info->kind == vision::Kind::Person && info->confidence == 90);
    CHECK(!std::filesystem::exists(recorder->path()));

    const auto reader = ClipReader::open(folder.file(), "20260101-120000-abcd1234", kKey);
    CHECK(reader != nullptr);
    if (!reader) return;
    CHECK((reader->thumbnail() == std::vector<uint8_t>{9, 9}));
    std::vector<uint8_t> whole(reader->info().videoSize), part(1000);
    CHECK(reader->read(0, whole.data(), whole.size()));
    CHECK(reader->read(65'000, part.data(), part.size()));  // over the end of a piece
    CHECK(std::equal(part.begin(), part.end(), whole.begin() + 65'000));
    CHECK_EQ(59, static_cast<int>(whole.back()));
    CHECK(!reader->read(whole.size() - 10, part.data(), 11));
}

TEST(aChangedRecordingIsNotShown) {
    const support::TemporaryFolder folder;
    const std::string id = "20260101-120000-abcd1234";
    auto recorder = recordSome(folder.file(), id, 60);
    recorder->close();
    const auto info = finishClip(folder.file(), recorder->path(), kKey, false);
    CHECK(info.has_value());
    CHECK(ClipReader::open(folder.file(), id, security::randomArray<security::Key>()) == nullptr);
    std::filesystem::copy(folder.file(id + ".clip"), folder.file("20260101-120000-dcba4321.clip"));
    CHECK(ClipReader::open(folder.file(), "20260101-120000-dcba4321", kKey) == nullptr);
    folder.damage(id + ".clip", static_cast<long>(std::filesystem::file_size(folder.file(id + ".clip"))) - 100);
    const auto reader = ClipReader::open(folder.file(), id, kKey);
    CHECK(reader != nullptr);
    std::vector<uint8_t> whole(info->videoSize);
    CHECK(reader && !reader->read(0, whole.data(), whole.size()));
}

TEST(aRecordingCutShortIsFinishedAtTheNextStart) {
    const support::TemporaryFolder folder;
    recordSome(folder.file(), "20260101-120000-abcd1234", 40)->close();
    const std::string part = folder.file("20260101-120000-abcd1234.part");
    std::filesystem::resize_file(part, std::filesystem::file_size(part) - 1500);  // in the middle of the last frame
    const ClipStore store(folder.file(), kKey, 1 << 30);
    CHECK(support::eventually([&store] { return store.list().size() == 1; }));
    const auto clips = store.list();
    CHECK(clips.size() == 1 && clips[0].interrupted && clips[0].videoSize > 0);
}

TEST(theOldestRecordingsMakeRoom) {
    const support::TemporaryFolder folder;
    ClipStore store(folder.file(), kKey, 400'000);
    for (int i = 0; i < 5; i++) {
        auto recorder = store.record(vision::Kind::Motion, 50, 1'700'000'000 + i, kPicture);
        for (int n = 0; n < 40; n++) recorder->add(kFormat, {n * 100'000, n == 0, std::vector<uint8_t>(3000)});
        store.finish(std::move(recorder));
    }
    CHECK(support::eventually([&store] { return !store.list().empty() && store.list().front().startedAt == 1'700'000'004; }));
    CHECK(store.usedBytes() <= 400'000);
    CHECK_EQ(size_t{3}, store.list().size());
}

TEST(onlyOwnNamesAreRecordings) {
    CHECK(!isClipId("../master"));
    CHECK(!isClipId(""));
    CHECK(!isClipId("a/b"));
}

TEST(sealedFilesNoticeChanges) {
    const support::TemporaryFolder folder;
    const SealedFile file(folder.file("settings.sealed"), kKey);
    CHECK(!file.read());
    CHECK(file.write({1, 2, 3}));
    CHECK((file.read() == security::Bytes{1, 2, 3}));
    // The content of one file does not pass for another.
    std::filesystem::copy(folder.file("settings.sealed"), folder.file("sessions.sealed"));
    CHECK(!SealedFile(folder.file("sessions.sealed"), kKey).read());
    folder.damage("settings.sealed", 20);
    CHECK(!file.read());
}

TEST(settingsSurviveSaving) {
    Settings settings;
    settings.armed = false;
    settings.stream = StreamQuality::Sharp;
    settings.storageLimitMb = 4096;
    settings.detection.quietSeconds = 15;
    CHECK(decodeSettings(encode(settings)) == settings);
    CHECK(decodeSettings({1, 2}) == Settings());
}

TEST(theJournalKeepsItsOrder) {
    const support::TemporaryFolder folder;
    const auto file = [&folder] { return SealedFile(folder.file("journal.sealed"), kKey); };
    {
        Journal journal(file());
        journal.add(Topic::System, "first");
        journal.add(Topic::Security, "second");
    }
    const auto entries = Journal(file()).latest(10);
    CHECK(entries.size() == 2 && entries[0].text == "second" && entries[0].topic == Topic::Security && entries[1].text == "first");
}
