#include "codec/gzip.h"

#include "codec/bit_reader.h"
#include "codec/crc32.h"
#include "codec/inflate.h"

namespace inode::codec {

bool isGzip(const uint8_t* bytes, size_t size) {
    return size >= 3 && bytes[0] == 0x1F && bytes[1] == 0x8B && bytes[2] == 8;
}

namespace {

// Passes data on while keeping the CRC-32 and length a gzip trailer is checked against.
class CheckedSink : public Sink {
public:
    explicit CheckedSink(Sink& next) : next_(next) {}
    bool write(const uint8_t* data, size_t size) override {
        crc = crc32(crc, data, size);
        length += size;
        return next_.write(data, size);
    }
    uint32_t crc = 0;
    uint64_t length = 0;

private:
    Sink& next_;
};

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}

bool skipZeroTerminated(BitReader& in, std::string* text) {
    uint8_t byte;
    while (in.readByte(byte)) {
        if (byte == 0) return true;
        if (text != nullptr && text->size() < 1024) *text += static_cast<char>(byte);
    }
    return false;
}

}  // namespace

Status gunzip(Source& source, Sink& sink, const std::atomic<bool>* cancel, GzipHeader* header) {
    BitReader in(source);
    for (int member = 0;; member++) {
        if (member > 0 && in.atEnd()) return Status::success();
        uint8_t h[10];
        if (!in.readBytes(h, sizeof h)) {
            if (member > 0) return Status::success();
            return Status::failure(in.failed() ? in.error() : "Not a gzip file (too short)");
        }
        if (h[0] != 0x1F || h[1] != 0x8B) {
            // Some tools pad a .gz with zeros after the last member; that is not an error.
            if (member > 0) return Status::success();
            return Status::failure("Not a gzip file");
        }
        if (h[2] != 8) return Status::failure("Unknown gzip compression method");
        uint8_t flags = h[3];
        std::string name;
        if (flags & 0x04) {  // FEXTRA
            uint8_t size[2];
            if (!in.readBytes(size, 2)) return Status::failure("gzip header is cut short");
            for (int i = 0, n = size[0] | size[1] << 8; i < n; i++) {
                uint8_t skip;
                if (!in.readByte(skip)) return Status::failure("gzip header is cut short");
            }
        }
        if ((flags & 0x08) && !skipZeroTerminated(in, &name)) return Status::failure("gzip header is cut short");
        if ((flags & 0x10) && !skipZeroTerminated(in, nullptr)) return Status::failure("gzip header is cut short");
        if (flags & 0x02) {  // FHCRC
            uint8_t crc[2];
            if (!in.readBytes(crc, 2)) return Status::failure("gzip header is cut short");
        }
        if (member == 0 && header != nullptr) {
            header->name = name;
            header->modified = le32(h + 4);
        }

        CheckedSink checked(sink);
        bool stopped = false;
        Status status = inflate(in, checked, cancel, &stopped);
        if (!status.ok() || stopped) return status;
        in.alignToByte();
        uint8_t trailer[8];
        if (!in.readBytes(trailer, sizeof trailer)) return Status::failure("gzip file is cut short (no trailer)");
        if (le32(trailer) != checked.crc) return Status::failure("CRC-32 mismatch: the data is damaged");
        if (le32(trailer + 4) != static_cast<uint32_t>(checked.length)) return Status::failure("Length mismatch: the data is damaged");
    }
}

}  // namespace inode::codec
