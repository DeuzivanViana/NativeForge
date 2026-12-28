// Vigil, the ESP32's part: it connects to the phone, looks at its pictures and says when to record.
//
// Board: any ESP32, ESP32-S2, S3 or C3 with version 3 of the "esp32" boards in the Arduino IDE. No library is needed.
// After uploading, open the Serial Monitor (115200 baud, "New Line") and type: help
//
// This file only joins the parts:
//   src/shared   the detector and the protocol, the same files that the phone's program compiles
//   src/device   Wi-Fi, memory, console, light and the optional alarm board
#include "config.h"
#include "src/device/alarm_board.h"
#include "src/device/analyst.h"
#include "src/device/console.h"
#include "src/device/network.h"
#include "src/device/status_light.h"
#include "src/device/storage.h"
#include "src/shared/link/device_session.h"
#include "src/shared/link/tls_client.h"

using namespace vigil;

// Encryption needs a deeper stack than the 8 KB a sketch has.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

namespace {

device::Storage storage;
device::Console console(storage);
device::Network network(storage);
device::StatusLight statusLight(config::kStatusLedPin);
device::AlarmBoard alarmBoard(config::kAlarmBoardRx, config::kAlarmBoardTx);
device::Analyst analyst(alarmBoard, statusLight);
std::vector<uint8_t> frame;

// Things that go on whatever the connection does.
void housekeeping() {
    console.update();
    alarmBoard.update();
    statusLight.update();
}

void waitCalmly(uint32_t milliseconds) {
    for (const uint32_t start = millis(); millis() - start < milliseconds; delay(10)) housekeeping();
}

// Returns when the connection is over.
void workFor(const link::Pairing& pairing, const std::string& address) {
    link::TlsClient connection(pairing.certificate);
    if (!connection.connect(address, pairing.port)) {
        Serial.printf("The phone does not answer at %s, or it is another phone.\n", address.c_str());
        return;
    }
    link::DeviceSession session(connection, pairing, config::kDeviceName, frame, analyst);
    if (!session.open()) {
        Serial.println("The phone does not accept this pairing. Pair again.");
        return;
    }
    Serial.println("Connected. Watching.");
    statusLight.show(device::StatusLight::Mode::Watching);
    while (session.serve() && !console.settingsChanged()) housekeeping();
    Serial.println("Disconnected.");
    analyst.rest();
}

}  // namespace

void setup() {
    Serial.begin(115200);
    // First of all, while the memory is still in one piece.
    frame.resize(psramFound() ? config::kFramePixelsWithPsram : config::kFramePixels);
    storage.begin();
    alarmBoard.begin();
    statusLight.begin();
    console.begin();
}

void loop() {
    const auto pairing = storage.pairing();
    if (!pairing || !storage.hasWifi()) {
        statusLight.show(device::StatusLight::Mode::NotSetUp);
        waitCalmly(200);
        return;
    }
    statusLight.show(device::StatusLight::Mode::Connecting);
    if (console.takeSettingsChanged()) network.disconnect();
    if (!network.connect(housekeeping)) return;
    workFor(*pairing, network.findPhone(*pairing));
    waitCalmly(config::kRetryPause);
}
