#include "captions/speech_model.h"

#include <array>
#include <fstream>

namespace freecut::captions {
namespace {

// Made smaller (q5): nearly as good, and much faster on a phone.
constexpr std::array kModels = std::to_array<SpeechModel>({
    {"Tiny", "31 MB", "Fastest, for English", "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-tiny-q5_1.bin"},
    {"Base", "57 MB", "Good in English", "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base-q5_1.bin"},
    {"Small", "181 MB", "Good in most languages, slower", "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small-q5_1.bin"},
    {"Large turbo", "547 MB", "Best text, slow, needs 2 GB of memory", "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin"},
});

}  // namespace

std::span<const SpeechModel> speechModels() { return kModels; }

bool looksLikeModel(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::array<char, 4> magic{};
    file.read(magic.data(), magic.size());
    return file && std::string_view(magic.data(), magic.size()) == "lmgg";  // 0x67676d6c, the low byte first
}

}  // namespace freecut::captions
