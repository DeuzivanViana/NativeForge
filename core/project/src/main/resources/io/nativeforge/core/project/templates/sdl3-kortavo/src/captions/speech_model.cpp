#include "captions/speech_model.h"

#include <array>
#include <fstream>

namespace kortavo::captions {
namespace {

// The files at one moment of their history, so that they stay the ones that were tried.
constexpr std::string_view kFolder = "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/";

// Made smaller (q5): nearly as good, and much faster on a phone.
constexpr std::array kModels = std::to_array<SpeechModel>({
    {"Tiny", "31 MB", "English only, fastest", "ggml-tiny-q5_1.bin", "818710568da3ca15689e31a743197b520007872ff9576237bda97bd1b469c3d7", false},
    {"Base", "57 MB", "Good in English, fast", "ggml-base-q5_1.bin", "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898", false},
    {"Small", "181 MB", "Best choice for Portugu\u00EAs and most languages", "ggml-small-q5_1.bin", "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb", true},
    {"Large turbo", "547 MB", "Best text, slow, needs 2 GB of memory", "ggml-large-v3-turbo-q5_0.bin", "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2", true},
});

}  // namespace

const std::string_view kModelPage = "https://huggingface.co/ggerganov/whisper.cpp/tree/main";

std::span<const SpeechModel> speechModels() { return kModels; }

std::string addressOf(const SpeechModel& model) { return std::string(kFolder) + std::string(model.file); }

bool looksLikeModel(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::array<char, 4> magic{};
    file.read(magic.data(), magic.size());
    return file && std::string_view(magic.data(), magic.size()) == "lmgg";  // 0x67676d6c, the low byte first
}

}  // namespace kortavo::captions
