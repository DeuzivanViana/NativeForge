// The models of whisper.cpp: files the user downloads once, because they are larger than the whole program.
#pragma once

#include <span>
#include <string>
#include <string_view>

namespace freecut::captions {

struct SpeechModel {
    std::string_view name, size, about, page;
};

// From the fastest to the best.
std::span<const SpeechModel> speechModels();
// By its first bytes.
bool looksLikeModel(const std::string& path);

}  // namespace freecut::captions
