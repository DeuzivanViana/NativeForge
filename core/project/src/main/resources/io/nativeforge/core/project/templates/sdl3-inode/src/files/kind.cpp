#include "files/kind.h"

#include <cstring>

#include "base/utf8.h"
#include "codec/gzip.h"
#include "files/file.h"
#include "files/path.h"

namespace inode::files {

Kind kindOf(std::string_view name, bool directory) {
    if (directory) return Kind::Folder;
    static const struct {
        Kind kind;
        const char* extensions;  // separated and surrounded by spaces
    } table[] = {
        {Kind::Image, " png jpg jpeg gif bmp webp svg qoi tga pcx pnm ppm pgm xpm xcf lbm ico heic heif avif tif tiff "},
        {Kind::Package, " apk apks xapk apkm aab "},
        {Kind::Archive, " zip jar aar war ear epub cbz ipa whl nupkg vsix crx xpi docx xlsx pptx odt ods odp tar tgz gz taz tbz bz2 tbz2 xz txz zst lz4 7z rar obb "},
        {Kind::Code, " c h cc cpp cxx hpp hh hxx m mm java kt kts gradle py rb go rs js mjs ts tsx jsx lua sh bash zsh fish pl php cs swift dart sql glsl vert frag cmake mk smali "},
        {Kind::Text, " txt md markdown log ini cfg conf toml yaml yml json xml html htm css csv tsv properties prop rc srt sub nfo diff patch gitignore "},
        {Kind::Audio, " mp3 ogg oga opus wav flac m4a aac mid midi amr wma "},
        {Kind::Video, " mp4 mkv webm 3gp avi mov m4v ts wmv flv "},
        {Kind::Document, " pdf doc xls ppt rtf odg djvu "},
        {Kind::Executable, " so a o elf bin dex odex oat vdex art ko img "},
    };
    std::string extension = extensionOf(name);
    if (extension.empty()) {
        std::string lower = toLower(name);
        if (lower == "makefile" || lower == "dockerfile" || lower == "readme" || lower == "license") return Kind::Text;
        return Kind::Other;
    }
    std::string key = " " + extension + " ";
    for (const auto& row : table) {
        if (std::strstr(row.extensions, key.c_str()) != nullptr) return row.kind;
    }
    return Kind::Other;
}

std::string badgeOf(std::string_view name) {
    std::string extension = extensionOf(name);
    if (extension.empty() || extension.size() > 4) return extension.empty() ? "-" : extension.substr(0, 4);
    for (char& c : extension) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return extension;
}

Kind sniff(const std::string& path) {
    Status status;
    File file = File::openRead(path, status);
    if (!file.isOpen()) return Kind::Other;
    uint8_t b[512];
    long n = file.readAt(0, b, sizeof b);
    if (n <= 0) return Kind::Text;  // empty files open in the text viewer
    auto size = static_cast<size_t>(n);
    auto starts = [&](const char* magic, size_t at = 0) {
        size_t length = std::strlen(magic);
        return size >= at + length && std::memcmp(b + at, magic, length) == 0;
    };
    if (starts("\x89PNG") || starts("\xFF\xD8\xFF") || starts("GIF8") || starts("BM") || starts("qoif") ||
        (starts("RIFF") && starts("WEBP", 8)) || starts("<svg"))
        return Kind::Image;
    if (starts("PK\x03\x04") || starts("PK\x05\x06") || codec::isGzip(b, size) || starts("ustar", 257)) return Kind::Archive;
    if (starts("\x7F" "ELF") || starts("dex\n")) return Kind::Executable;
    if (starts("%PDF")) return Kind::Document;
    if (starts("ID3") || starts("OggS") || starts("fLaC") || (starts("RIFF") && starts("WAVE", 8))) return Kind::Audio;
    if (starts("ftyp", 4) || starts("\x1A\x45\xDF\xA3")) return Kind::Video;
    // Text: no NUL bytes and valid UTF-8 (the last character may be cut by the 512 bytes).
    if (std::memchr(b, 0, size) != nullptr) return Kind::Other;
    std::string_view text(reinterpret_cast<const char*>(b), size);
    if (size == sizeof b) text = text.substr(0, utf8Start(text, size - 1));
    return isValidUtf8(text) ? Kind::Text : Kind::Other;
}

const char* kindName(Kind kind) {
    switch (kind) {
        case Kind::Folder: return "Folder";
        case Kind::Image: return "Image";
        case Kind::Text: return "Text";
        case Kind::Code: return "Source code";
        case Kind::Archive: return "Archive";
        case Kind::Package: return "Android package";
        case Kind::Audio: return "Audio";
        case Kind::Video: return "Video";
        case Kind::Document: return "Document";
        case Kind::Executable: return "Binary";
        case Kind::Other: break;
    }
    return "File";
}

}  // namespace inode::files
