#include "captions/caption_track.h"
#include "check.h"
#include "fakes.h"
#include "studio/captioning.h"
#include "studio/importer.h"
#include "studio/silence.h"

using namespace freecut;
using studio::ImportAs;

namespace {

timeline::Project named(const std::string& name) {
    timeline::Project project;
    project.name = name;
    return project;
}

// A project that is open.
struct Desk {
    fakes::Device device;
    studio::Tools tools;
    std::string id;
    std::unique_ptr<studio::Session> session;
    studio::Worker worker{[] {}};

    explicit Desk(captions::Transcribers transcribers = {}) : tools(device.tools(std::move(transcribers))) {
        (void)device.store.create(named("Test"), id);
        open();
    }
    void open() {
        session.reset();
        timeline::Project project;
        CHECK(device.store.load(id, project).ok());
        session = std::make_unique<studio::Session>(tools, id, std::move(project));
    }
    void import(std::vector<studio::PickedFile> chosen, ImportAs as) {
        studio::importFiles(*session, worker, std::move(chosen), as);
        fakes::finish(worker);
    }
    const timeline::Project& project() const { return session->project(); }
};

const studio::PickedFile kVideo{"content://1", "video.mp4"}, kMusic{"content://2", "music.mp3"};

class OneWord final : public captions::Transcriber {
public:
    std::string id() const override { return "one"; }
    std::string name() const override { return "One word"; }
    std::string description() const override { return ""; }
    bool writesText() const override { return true; }
    Status transcribe(const captions::Speech&, const captions::Request& request, Progress&, std::vector<captions::Transcript>& found) override {
        found.push_back({"pt", {{kSecond, 2 * kSecond, "olá", {}}}});
        if (request.alsoEnglish) found.push_back({"en", {{kSecond, 2 * kSecond, "hello", {}}}});
        return Status::success();
    }
};

}  // namespace

TEST(imported_videos_follow_each_other_and_give_the_shape) {
    Desk desk;
    desk.import({kVideo, kVideo}, ImportAs::Main);
    CHECK_EQ(size_t{2}, desk.project().main().clips.size());
    CHECK_EQ(20 * kSecond, desk.project().duration());
    CHECK_EQ(16, desk.project().canvas.ratioWidth);
    // Two files of one name both stay.
    int files = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(desk.device.store.mediaFolder(desk.id))) files++;
    CHECK_EQ(2, files);
}

TEST(a_file_that_cannot_be_read_does_not_stop_the_others) {
    Desk desk;
    desk.import({{"content://3", "letter.txt"}, kVideo}, ImportAs::Main);
    CHECK_EQ(size_t{1}, desk.project().main().clips.size());
    CHECK_EQ(std::string("letter.txt: No such file"), desk.session->takeMessage());
}

TEST(a_video_can_be_replaced_and_music_added) {
    Desk desk;
    desk.import({kVideo}, ImportAs::Main);
    desk.import({kMusic}, ImportAs::Sound);
    CHECK_EQ(size_t{2}, desk.project().tracks.size());
    CHECK(desk.session->selected() != nullptr);
    desk.session->undo();
    CHECK_EQ(size_t{1}, desk.project().tracks.size());
    CHECK(desk.session->selected() == nullptr);
}

TEST(a_session_saves_what_was_edited) {
    Desk desk;
    desk.import({kVideo}, ImportAs::Main);
    const timeline::ClipId clip = desk.project().main().clips.front().id;
    desk.session->seek(4 * kSecond);
    CHECK(desk.session->change(edit::Editor::Change([&](timeline::Project& project) { return edit::split(project, clip, 4 * kSecond); })));
    desk.open();
    CHECK_EQ(size_t{2}, desk.project().main().clips.size());
}

TEST(files_nobody_uses_are_gone_when_a_project_opens_again) {
    Desk desk;
    desk.import({kVideo, kMusic}, ImportAs::Main);
    desk.session->undo();
    desk.import({kVideo}, ImportAs::Main);
    desk.open();
    int files = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(desk.device.store.mediaFolder(desk.id))) files++;
    CHECK_EQ(1, files);
    CHECK(files::read(desk.project().assets.front().path).has_value());
}

TEST(a_slider_is_one_step_to_undo) {
    Desk desk;
    desk.import({kVideo}, ImportAs::Main);
    desk.session->select(desk.project().main().clips.front().id);
    for (const float volume : {0.8f, 0.5f, 0.2f}) {
        desk.session->tweak("volume", [&](timeline::Clip& clip, Micros) { clip.sound.volume = volume; });
    }
    desk.session->release();
    CHECK_EQ(0.2f, desk.project().main().clips.front().sound.volume.at(0));
    desk.session->undo();
    CHECK_EQ(1.0f, desk.project().main().clips.front().sound.volume.at(0));
}

TEST(playing_ends_where_the_project_ends) {
    Desk desk;
    desk.session->play();
    CHECK(!desk.session->playing());  // nothing to play
    desk.device.library.files["video.mp4"].duration = kSecond / 10;
    desk.import({kVideo}, ImportAs::Main);
    desk.session->play();
    CHECK(desk.session->playing());
    for (int i = 0; i < 2000 && desk.session->playing(); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        desk.session->update();
    }
    CHECK(!desk.session->playing());
    CHECK_EQ(desk.project().duration(), desk.session->playhead());
}

TEST(any_recognizer_makes_captions) {
    Desk desk;
    desk.import({kVideo}, ImportAs::Main);
    studio::transcribe(*desk.session, desk.worker, std::make_shared<OneWord>(), {.language = "auto", .alsoEnglish = true});
    fakes::finish(desk.worker);
    const auto cues = captions::fromProject(desk.project(), "en");
    CHECK(captions::languagesOf(desk.project()) == (std::vector<std::string>{"pt", "en"}));
    CHECK_EQ(size_t{1}, cues.size());
    CHECK_EQ(std::string("hello"), cues.front().text);
    studio::exportSubtitles(*desk.session, ".srt", "en");
    CHECK_EQ(std::string("1\n00:00:01,000 --> 00:00:02,000\nhello\n\n"), desk.device.phone.saved);
}

TEST(a_model_is_checked_before_it_is_kept) {
    Desk desk;
    const auto bring = [&](const char* contents) {
        // The fake phone "copies" the address itself into the file.
        studio::importModel(*desk.session, desk.worker, {contents, "ggml-base.bin"});
        fakes::finish(desk.worker);
    };
    bring("<html>");
    CHECK(!studio::hasModel(desk.tools));
    bring("lmgg and the rest");
    CHECK(studio::hasModel(desk.tools));
    bring("<html>");
    CHECK(studio::hasModel(desk.tools));  // the good one stays
}

TEST(a_translation_goes_through_the_clipboard) {
    Desk desk;
    desk.session->change([](timeline::Project& project) { captions::addToProject(project, {{0, kSecond, "bom dia", {}}}, true, "pt"); });
    studio::copyForTranslation(*desk.session, "pt", "es");
    CHECK(desk.device.phone.copied.find("1| bom dia") != std::string::npos);
    desk.device.phone.copied = "1| buenos días";
    studio::pasteTranslation(*desk.session, "pt", "es");
    CHECK_EQ(std::string("buenos días"), captions::fromProject(desk.project(), "es").front().text);
}

TEST(silences_are_cut_out_in_one_step) {
    Desk desk;
    desk.import({kVideo}, ImportAs::Main);
    studio::cutSilences(*desk.session, desk.worker);  // a tone that never stops
    fakes::finish(desk.worker);
    CHECK_EQ(10 * kSecond, desk.project().duration());
}
