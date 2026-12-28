// Vigil, the optional Arduino's part: a heat sensor for the ESP32's eyes, and a buzzer and a light for its alarms.
//
// Board: Arduino Uno, Nano or similar (5 V). README.md has the wiring; mind the two resistors towards the ESP32, whose pins
// only stand 3.3 V. The lines both boards send are described in vigil_esp32/src/device/alarm_board.h.
#include <SoftwareSerial.h>

// Kinds of alarm, as in the ESP32's detection.h.
const char NOTHING = '0', PERSON = '3', TAMPER = '4';

const uint8_t RX_PIN = 10;      // from the ESP32
const uint8_t TX_PIN = 11;      // to the ESP32, through the resistors
const uint8_t SENSOR_PIN = 2;   // PIR (HC-SR501): high while it feels a warm body
const uint8_t BUZZER_PIN = 8;
const uint8_t LIGHT_PIN = 13;   // the one on the board

const unsigned long BAUD = 9600;
const unsigned long SEND_EVERY = 250, LOST_AFTER = 3000;  // milliseconds
const unsigned int ALARM_TONE = 2300, TONE_LENGTH = 120;  // Hz, milliseconds
const unsigned long TONE_EVERY = 600;

SoftwareSerial esp32(RX_PIN, TX_PIN);

char alarm = NOTHING;
char lastCharacter = 0;
unsigned long lastHeard = 0, lastSent = 0, lastTone = 0;

void listen() {
  while (esp32.available() > 0) {
    const char c = esp32.read();
    if (lastCharacter == 'A' && c >= NOTHING && c <= TAMPER) {
      alarm = c;
      lastHeard = millis();
    }
    lastCharacter = c;
  }
  if (millis() - lastHeard > LOST_AFTER) alarm = NOTHING;
}

void reportHeat() {
  if (millis() - lastSent < SEND_EVERY) return;
  lastSent = millis();
  esp32.print(digitalRead(SENSOR_PIN) == HIGH ? F("H1\n") : F("H0\n"));
}

void showAlarm() {
  digitalWrite(LIGHT_PIN, alarm != NOTHING ? HIGH : LOW);
  // Only people and a covered camera are worth waking the house.
  if (alarm < PERSON || millis() - lastTone < TONE_EVERY) return;
  lastTone = millis();
  tone(BUZZER_PIN, ALARM_TONE, TONE_LENGTH);
}

void setup() {
  pinMode(SENSOR_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LIGHT_PIN, OUTPUT);
  esp32.begin(BAUD);
}

void loop() {
  listen();
  reportHeat();
  showAlarm();
}
