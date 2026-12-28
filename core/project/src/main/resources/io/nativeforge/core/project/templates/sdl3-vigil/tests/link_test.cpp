// The conversation of the phone and the ESP32: the messages alone, and both real sides over an encrypted connection.
#include <atomic>
#include <mutex>
#include <thread>

#include "check.h"
#include "link/device_session.h"
#include "link/tls_client.h"
#include "support.h"
#include "watch/device_link.h"

using namespace vigil;

namespace {

// Finds a person in every picture whose first pixel is bright.
class SimpleAnalyzer final : public link::FrameAnalyzer {
public:
    void configure(const vision::DetectionSettings& settings) override { quietSeconds = settings.quietSeconds; }
    vision::Verdict analyze(const vision::GrayImage& frame, uint32_t) override {
        vision::Verdict verdict;
        if (frame.pixels[0] > 100) verdict.analysis.add({vision::Kind::Person, 88, {1, 2, 3, 4}});
        return verdict;
    }
    link::DeviceHealth health() override { return {.freeMemory = 1234, .analysisTime = 5, .signal = -60}; }

    std::atomic<int> quietSeconds{0};
};

// A phone waiting for its ESP32.
struct PhoneSide {
    PhoneSide()
        : journal(storage::SealedFile(folder.file("journal"), security::randomArray<security::Key>())), identity(security::Identity::create()),
          link(identity, journal, [this](const watch::AnalyzedFrame& frame) {
              const std::lock_guard lock(mutex);
              frames.push_back(frame);
          }) {
        pairing.key = security::randomArray<link::Digest>();
        pairing.certificate = identity.fingerprint();
        link.setKey(pairing.key);
        CHECK(link.start(0));
        pairing.port = link.port();
    }

    std::vector<watch::AnalyzedFrame> received() {
        const std::lock_guard lock(mutex);
        return frames;
    }

    support::TemporaryFolder folder;
    storage::Journal journal;
    security::Identity identity;
    std::mutex mutex;
    std::vector<watch::AnalyzedFrame> frames;
    link::Pairing pairing;
    watch::DeviceLink link;
};

// An ESP32 that connects and works until the phone ends the connection. True when the phone accepted it.
bool runDevice(const link::Pairing& pairing, link::FrameAnalyzer& analyzer) {
    link::TlsClient stream(pairing.certificate);
    if (!stream.connect("127.0.0.1", pairing.port)) return false;
    std::vector<uint8_t> memory(320 * 240);
    link::DeviceSession session(stream, pairing, "test", memory, analyzer);
    if (!session.open()) return false;
    while (session.serve()) {}
    return true;
}

std::shared_ptr<const media::GrayPicture> picture(uint8_t gray) {
    return std::make_shared<media::GrayPicture>(media::GrayPicture{{32, 24}, std::vector<uint8_t>(32 * 24, gray)});
}

}  // namespace

TEST(theReportComesBackForTheRightPicture) {
    PhoneSide phone;
    vision::DetectionSettings settings;
    settings.quietSeconds = 9;
    phone.link.configure(settings);
    SimpleAnalyzer analyzer;
    std::thread device([&] { CHECK(runDevice(phone.pairing, analyzer)); });
    CHECK(support::eventually([&] { return phone.link.isReady(); }));
    phone.link.submit(picture(200), 1);
    CHECK(support::eventually([&] { return phone.link.isReady() && phone.received().size() == 1; }));
    phone.link.submit(picture(20), 2);
    CHECK(support::eventually([&] { return phone.received().size() == 2; }));
    const auto frames = phone.received();
    CHECK(frames.size() == 2 && frames[0].report.verdict.analysis.strongest().confidence == 88);
    CHECK(frames.size() == 2 && frames[1].report.verdict.analysis.count == 0);
    CHECK_EQ(9, analyzer.quietSeconds.load());
    CHECK_EQ(-60, static_cast<int>(phone.link.status().health.signal));
    phone.link.stop();
    device.join();
    CHECK(!phone.link.status().connected);
}

TEST(aSilentDeviceIsNoticed) {
    class SlowAnalyzer final : public link::FrameAnalyzer {
    public:
        void configure(const vision::DetectionSettings&) override {}
        vision::Verdict analyze(const vision::GrayImage&, uint32_t) override {
            std::this_thread::sleep_for(std::chrono::milliseconds(2200));
            return {};
        }
        link::DeviceHealth health() override { return {}; }
    };
    PhoneSide phone;
    SlowAnalyzer analyzer;
    std::thread device([&] { runDevice(phone.pairing, analyzer); });
    CHECK(support::eventually([&] { return phone.link.isAnswering(); }));
    phone.link.submit(picture(0), 1);
    CHECK(phone.link.isAnswering());
    CHECK(support::eventually([&] { return !phone.link.isAnswering(); }));
    CHECK(support::eventually([&] { return phone.link.isAnswering(); }));  // it recovered
    phone.link.stop();
    device.join();
}

TEST(aDeviceWithoutTheKeyIsRefused) {
    PhoneSide phone;
    link::Pairing wrong = phone.pairing;
    wrong.key[0] ^= 1;
    SimpleAnalyzer analyzer;
    CHECK(!runDevice(wrong, analyzer));
    CHECK(!phone.link.status().connected);
    const auto entries = phone.journal.latest(5);
    CHECK(!entries.empty() && entries[0].topic == storage::Topic::Security);
}

TEST(aPhoneWithAnotherCertificateIsRefused) {
    PhoneSide phone;
    link::TlsClient stream(security::Identity::create().fingerprint());
    CHECK(!stream.connect("127.0.0.1", phone.pairing.port));
}

TEST(pairingAgainEndsTheOldConnection) {
    PhoneSide phone;
    SimpleAnalyzer analyzer;
    std::thread device([&] { runDevice(phone.pairing, analyzer); });
    CHECK(support::eventually([&] { return phone.link.status().connected; }));
    phone.link.setKey(security::randomArray<link::Digest>());
    CHECK(support::eventually([&] { return !phone.link.status().connected; }));
    device.join();
}

TEST(thePairingLineNoticesMistakes) {
    link::Pairing pairing;
    pairing.address = {192, 168, 1, 20};
    pairing.port = 8765;
    pairing.key = security::randomArray<link::Digest>();
    const std::string line = pairing.toLine();
    const auto read = link::Pairing::fromLine(line);
    CHECK(read && read->key == pairing.key && read->address == pairing.address);
    std::string wrong = line;
    wrong[20] = wrong[20] == 'A' ? 'B' : 'A';
    CHECK(!link::Pairing::fromLine(wrong));
    CHECK(!link::Pairing::fromLine(line.substr(0, line.size() - 4)));
}

TEST(messagesThatMakeNoSenseAreRefused) {
    link::Report report;
    report.verdict.analysis.add({vision::Kind::Light, 50, {0, 0, 1000, 1000}});
    auto bytes = encode(report);
    CHECK(link::decodeReport(bytes).has_value());
    bytes.pop_back();
    CHECK(!link::decodeReport(bytes));
    // Any bytes at all: only the sanitizers can complain here.
    for (int i = 0; i < 2000; i++) {
        std::vector<uint8_t> noise(security::randomArray<std::array<uint8_t, 1>>()[0]);
        security::fillRandom(noise.data(), noise.size());
        link::decodeReport(noise);
        link::decodeHello(noise);
        link::decodeSettings(noise);
        link::decodeFrameHeader(noise);
    }
}
