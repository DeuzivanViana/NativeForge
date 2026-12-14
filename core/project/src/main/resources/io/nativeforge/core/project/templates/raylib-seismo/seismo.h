// Seismo: a sensor lab for the phone. Every sensor with its specification, a live oscilloscope,
// a spectrum (FFT), statistics and sampling jitter, CSV recording, a spirit level and a
// tilt-compensated compass.
//
//   sensors.cpp  the sensor hub: a thread with its own ALooper reads the NDK sensor queue
//   dsp.cpp      statistics, resampling, FFT, spectrum peak, level angles, compass heading
//   ui.cpp       fonts, text, buttons, scrolling (raylib)
//   views.cpp    the six screens
//   main.cpp     the window, the app's lifecycle and the frame loop
#pragma once

#include <raylib.h>

#include <array>
#include <complex>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace seismo {

constexpr int kMaxChannels = 6;

// ---------------------------------------------------------------- sensors.cpp

// One reading: the sensor's index in SensorHub::list(), its timestamp in nanoseconds (the
// sensor's own clock, CLOCK_BOOTTIME on Android) and up to six values.
struct Sample {
    int sensor = -1;
    int64_t time = 0;
    std::array<float, kMaxChannels> v{};
};

enum class Reporting { Continuous, OnChange, OneShot, Special };

struct SensorInfo {
    int index = 0;
    int type = 0;
    std::string name, vendor, typeName;
    float resolution = 0;
    int minDelayUs = 0;          // 0: reports only on change
    int fifoMax = 0, fifoReserved = 0;
    Reporting reporting = Reporting::Continuous;
    bool wakeUp = false;
    int channels = 3;
    const char* unit = "";
    std::array<const char*, kMaxChannels> labels{};
    const void* handle = nullptr;

    double maxRateHz() const { return minDelayUs > 0 ? 1e6 / minDelayUs : 0; }
    bool streamable() const { return reporting != Reporting::OneShot; }
};

struct ChannelLayout {
    int channels;
    const char* unit;
    std::array<const char*, kMaxChannels> labels;
};
ChannelLayout layoutFor(int type);

struct Recording {
    bool active = false;
    std::string path, error;
    uint64_t rows = 0;
};

// The sensors and a worker thread that reads them. Wanted sensors are set from the UI thread;
// readings pile up until drain() takes them. Readings are matched to sensors by type, so at
// most one sensor of each type is on at a time.
class SensorHub {
public:
    SensorHub();
    ~SensorHub();
    SensorHub(const SensorHub&) = delete;
    SensorHub& operator=(const SensorHub&) = delete;

    const std::vector<SensorInfo>& list() const;
    int findDefault(int type) const;  // index of the default sensor of that type, or -1
    // (sensor index, period in microseconds) pairs; period 0 asks for the fastest rate.
    void want(const std::vector<std::pair<int, int>>& sensors);
    void drain(std::vector<Sample>& out);
    // Paused while the app is in the background, to save battery; a recording keeps its sensor on.
    void pause(bool paused);
    bool startRecording(int sensor, const std::string& folder, std::string& error);
    void stopRecording();
    Recording recording() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// ---------------------------------------------------------------- dsp.cpp

struct Stats {
    size_t count = 0;
    double min = 0, max = 0, mean = 0, stddev = 0, rms = 0;
};
Stats computeStats(const std::vector<float>& values);

struct IntervalStats {
    size_t count = 0;             // intervals
    double meanMs = 0, jitterMs = 0, maxGapMs = 0, rateHz = 0;
};
IntervalStats computeIntervals(const std::vector<int64_t>& timesNs);

// `count` values at `rate` per second, the last one at times.back(), linearly interpolated from
// irregular readings (Android delivers sensor events with jitter and in batches).
std::vector<float> resampleUniform(const std::vector<double>& times, const std::vector<float>& values, double rate, size_t count);

void fftInPlace(std::vector<std::complex<float>>& data);  // size must be a power of two

struct Spectrum {
    std::vector<float> amplitude;  // single-sided, in the input's unit; bin k is k * binHz
    double binHz = 0;
    double peakHz = 0;             // with sub-bin (Gaussian) interpolation
    float peakAmplitude = 0;
    size_t size = 0;               // FFT length
};
// The mean is removed and a Hann window applied; `uniform` is cut to the largest power of two.
Spectrum computeSpectrum(const std::vector<float>& uniform, double rate);

// The largest power of two not above n, at least `low` and at most `high`.
size_t fftSizeFor(size_t n, size_t low, size_t high);

struct LevelAngles {
    float x = 0, y = 0;   // tilt about each axis in degrees, flat on its back
    float tilt = 0;       // angle between the screen and the horizontal plane
    float edge = 0;       // standing on an edge: rotation from upright
};
LevelAngles levelAngles(const float gravity[3]);

// Heading of the phone's top edge from magnetic north in degrees (0..360), tilt-compensated,
// and the field's dip below the horizon. False while the vectors are too close to parallel.
bool compassHeading(const float gravity[3], const float magnetic[3], float& heading, float& dip);
const char* compassPoint(float heading);  // "N", "NNE", "NE"...

// ---------------------------------------------------------------- ui.cpp

namespace pal {
const Color bg{6, 8, 12, 255};
const Color panel{14, 18, 25, 255};
const Color raised{25, 31, 41, 255};
const Color line{36, 44, 57, 255};
const Color grid{24, 31, 41, 255};
const Color text{230, 236, 242, 255};
const Color dim{128, 140, 156, 255};
const Color accent{61, 220, 255, 255};
const Color rec{255, 66, 66, 255};
const Color ok{120, 255, 140, 255};
const Color warn{255, 190, 70, 255};
}  // namespace pal

Color channelColor(int channel);  // the magnitude channel is kMaxChannels
Color fade(Color c, float alpha);

struct Input {
    Vector2 pos{0, 0}, pressAt{0, 0};
    bool down = false, pressed = false, released = false, dragging = false;
    float dy = 0;                 // vertical movement this frame
};

struct Ui {
    float unit = 1, width = 0, height = 0;
    Input in;
    bool scripted = false;        // input comes from a test, not from raylib
};
extern Ui ui;
inline float U(float units) { return units * ui.unit; }

void uiInit();
void uiQuit();
void uiLayout();
void uiInput();

enum class Align { Left, Center, Right };
float textWidth(const char* text, float size, bool mono = false);
void drawText(const char* text, float x, float y, float size, Color color, Align align = Align::Left, bool mono = false);
// Cut with "..." to fit maxWidth.
void drawTextFit(const std::string& text, float x, float y, float size, Color color, float maxWidth, bool mono = false);

bool tapped(Rectangle area);
bool button(Rectangle area, const char* label, Color fill, Color ink, bool enabled = true);
bool chip(Rectangle area, const char* label, bool on, Color color);
void panel(Rectangle area, Color color, float radius = 8);

struct Scroll {
    float offset = 0, velocity = 0, content = 0;
    void update(Rectangle area);
};
void beginClip(Rectangle area);
void endClip();

std::string formatValue(double value, int significant = 4);
std::string formatCount(uint64_t value);

// ---------------------------------------------------------------- views.cpp and main.cpp

enum class Tab { Sensors, Scope, Spectrum, Stats, Level, Compass, Count };

// Readings of one sensor, oldest first, in a ring of fixed size.
class History {
public:
    explicit History(size_t capacity = 1 << 16) : times_(capacity), values_(capacity) {}
    void clear() { size_ = head_ = 0; }
    void push(const Sample& s);
    size_t size() const { return size_; }
    int64_t time(size_t i) const { return times_[index(i)]; }
    const std::array<float, kMaxChannels>& values(size_t i) const { return values_[index(i)]; }
    // Index of the first reading not older than `seconds` before the newest.
    size_t firstWithin(double seconds) const;

private:
    size_t index(size_t i) const { return (head_ + times_.size() - size_ + i) % times_.size(); }
    std::vector<int64_t> times_;
    std::vector<std::array<float, kMaxChannels>> values_;
    size_t size_ = 0, head_ = 0;
};

struct App {
    SensorHub hub;
    Tab tab = Tab::Sensors;
    int scopeSensor = -1;
    int levelSensor = -1, compassGravity = -1, compassMagnet = -1;
    int rateChoice = 2;           // index into kRates
    int windowChoice = 1;         // index into kWindows
    bool hold = false;
    std::array<bool, kMaxChannels + 1> visible{};  // channels, then the magnitude
    int spectrumChannel = kMaxChannels;            // the magnitude
    bool spectrumDb = false;
    History history;
    std::vector<Sample> incoming;
    // Smoothed latest values for the level and the compass.
    float gravity[3] = {0, 0, 9.81f}, magnet[3] = {0, 0, 0};
    bool haveGravity = false, haveMagnet = false;
    float levelZero[2] = {0, 0};
    Scroll listScroll;
    std::string lastFile;
    std::string toast;
    double toastUntil = 0;
    std::string dataFolder;
};

extern const int kRatesUs[4];
extern const char* const kRateNames[4];
extern const float kWindows[4];

void selectScopeSensor(App& app, int index);
void applyWanted(App& app);
void absorb(App& app);           // takes new readings from the hub
void drawApp(App& app);
void showToast(App& app, std::string text);

// main.cpp: Android glue
std::string appDataFolder();
bool shareFile(const std::string& path);

}  // namespace seismo
