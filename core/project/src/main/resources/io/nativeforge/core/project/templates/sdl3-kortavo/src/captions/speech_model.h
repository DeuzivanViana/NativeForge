// The models of whisper.cpp: files the user downloads once, because they are larger than the whole program.
#pragma once

#include <span>
#include <string>
#include <string_view>

namespace kortavo::captions {

struct SpeechModel {
    std::string_view name, size, about;
    std::string_view file;    // its name
    std::string_view sha256;  // of what is in it
    bool many;                // it writes most languages well
};

// From the fastest to the best.
std::span<const SpeechModel> speechModels();
std::string addressOf(const SpeechModel& model);
// Where all of them are, for a browser.
extern const std::string_view kModelPage;
// By its first bytes.
bool looksLikeModel(const std::string& path);

}  // namespace kortavo::captions
