#include "audio/wav_file.h"

namespace kortavo::audio {
namespace {

template <typename Value>
void put(std::string& file, Value value) {
    file.append(reinterpret_cast<const char*>(&value), sizeof value);  // phones and PCs are little-endian, as WAV is
}

}  // namespace

std::string wavHeader(int channels, int rate, uint32_t bytes) {
    const auto frame = static_cast<uint32_t>(channels) * 2;
    std::string file = "RIFF";
    put<uint32_t>(file, 36 + bytes);
    file += "WAVEfmt ";
    put<uint32_t>(file, 16);
    put<uint16_t>(file, 1);  // plain numbers
    put(file, static_cast<uint16_t>(channels));
    put(file, static_cast<uint32_t>(rate));
    put(file, static_cast<uint32_t>(rate) * frame);
    put(file, static_cast<uint16_t>(frame));
    put<uint16_t>(file, 16);
    file += "data";
    put(file, bytes);
    return file;
}

}  // namespace kortavo::audio
