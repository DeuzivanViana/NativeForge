#include <cmath>

#include "captions/caption_track.h"
#include "captions/cue_layout.h"
#include "captions/speech_finder.h"
#include "captions/subtitle_file.h"
#include "check.h"
#include "samples.h"

using namespace claquete;
using namespace claquete::captions;

TEST(reads_subrip_with_any_line_ends) {
    const std::vector<Cue> cues = parse("1\r\n00:00:01,500 --> 00:00:03,000\r\nHello <i>there</i>\r\nyou\r\n\r\n2\r\n01:00:00,000 --> 01:00:01,000\r\nLate\r\n");
    CHECK_EQ(size_t{2}, cues.size());
    CHECK_EQ(Micros{1'500'000}, cues[0].start);
    CHECK_EQ(std::string("Hello there\nyou"), cues[0].text);
    CHECK_EQ(3600 * kSecond, cues[1].start);
}

TEST(reads_webvtt) {
    const std::vector<Cue> cues = parse("WEBVTT\n\nNOTE a comment\n\nintro\n00:01.5 --> 00:02.000 line:90% align:start\nTom &amp; Ana\n");
    CHECK_EQ(size_t{1}, cues.size());
    CHECK_EQ(Micros{1'500'000}, cues[0].start);
    CHECK_EQ(std::string("Tom & Ana"), cues[0].text);
}

TEST(leaves_out_what_is_no_cue) {
    CHECK(parse("").empty());
    CHECK(parse("just text\nand more").empty());
    CHECK(parse("1\n00:00:05,000 --> 00:00:04,000\nbackwards\n").empty());
    CHECK(parse("1\nxx --> yy\nno times\n").empty());
    CHECK(parse(std::string("\xff\xfe\0\0-->", 7)).empty());
}

TEST(what_is_written_can_be_read) {
    const std::vector<Cue> cues{{kSecond, 2 * kSecond, "Olá, coração", {}}, {3661 * kSecond + 7000, 3662 * kSecond, "two\nlines", {}}};
    CHECK(parse(toSubRip(cues)) == cues);
    CHECK(parse(toWebVtt(cues)) == cues);
}

TEST(words_become_cues_that_can_be_read) {
    const auto word = [](const char* text, double start) { return timeline::TimedWord{text, fromSeconds(start), fromSeconds(start + 0.3)}; };
    const std::vector<Cue> cues = layOut({word("Hi.", 0), word("How", 0.4), word("are", 0.8), word("you", 1.2), word("today", 3)}, {});
    CHECK_EQ(size_t{3}, cues.size());  // the end of a sentence, then a pause
    CHECK_EQ(std::string("How are you"), cues[1].text);
    CHECK_EQ(Micros{0}, cues[1].words[0].start);
    CHECK_EQ(3 * kSecond, cues[2].start);
}

TEST(long_cues_are_cut_into_short_ones) {
    const std::vector<Cue> cues = reflow({{0, 10 * kSecond, "one two three four five six seven eight nine ten", {}}}, {.characters = 20, .words = 3});
    CHECK(cues.size() >= 4);
    CHECK_EQ(10 * kSecond, cues.back().end);
    for (size_t i = 1; i < cues.size(); i++) CHECK(cues[i].start >= cues[i - 1].end);
}

TEST(captions_keep_the_style_of_the_track) {
    timeline::Project project;
    addToProject(project, {{0, kSecond, "a", {}}}, true);
    timeline::Clip first = project.tracks.back().clips.front();
    first.as<timeline::TextContent>()->style.color = {1, 2, 3};
    styleAll(project, first);
    addToProject(project, {{0, 2 * kSecond, "b", {}}, {kSecond, 3 * kSecond, "c", {}}}, true);
    const std::vector<Cue> cues = fromProject(project);
    CHECK_EQ(size_t{2}, cues.size());
    CHECK_EQ(kSecond, cues[0].end);  // shortened: the next one begins
    CHECK((project.tracks.back().clips.back().as<timeline::TextContent>()->style.color == Color{1, 2, 3}));
}

TEST(finds_when_somebody_speaks) {
    Speech speech;
    speech.samples.resize(Speech::kRate * 6);
    for (size_t i = 0; i < speech.samples.size(); i++) {
        const double t = static_cast<double>(i) / Speech::kRate;
        const bool talking = (t > 1 && t < 2) || (t > 4 && t < 5);
        speech.samples[i] = static_cast<float>((talking ? 0.3 : 0.001) * std::sin(t * 2000) + 0.05 * std::sin(t * 100));  // over a hum
    }
    Progress progress;
    std::vector<Cue> cues;
    CHECK(SpeechFinder().transcribe(speech, "", progress, cues).ok());
    CHECK_EQ(size_t{2}, cues.size());
    CHECK(std::llabs(cues[0].start - kSecond) < kSecond / 10 && std::llabs(cues[0].end - 2 * kSecond) < kSecond / 10);
}
