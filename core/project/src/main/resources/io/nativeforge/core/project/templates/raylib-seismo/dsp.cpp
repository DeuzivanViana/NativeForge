// Signal processing with no UI and no Android: statistics, resampling, an FFT, the spectrum's
// peak, and the geometry behind the spirit level and the compass.
#include "seismo.h"

#include <algorithm>
#include <cmath>

namespace seismo {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kDegrees = 180.0 / kPi;
}  // namespace

Stats computeStats(const std::vector<float>& values) {
    Stats s;
    s.count = values.size();
    if (values.empty()) return s;
    // Welford's running mean and variance: stable even for a large offset such as 9.81 m/s².
    double mean = 0, m2 = 0, squares = 0;
    s.min = s.max = values[0];
    for (size_t i = 0; i < values.size(); i++) {
        const double v = values[i];
        const double delta = v - mean;
        mean += delta / static_cast<double>(i + 1);
        m2 += delta * (v - mean);
        squares += v * v;
        s.min = std::min(s.min, v);
        s.max = std::max(s.max, v);
    }
    s.mean = mean;
    s.stddev = values.size() > 1 ? std::sqrt(m2 / static_cast<double>(values.size() - 1)) : 0;
    s.rms = std::sqrt(squares / static_cast<double>(values.size()));
    return s;
}

IntervalStats computeIntervals(const std::vector<int64_t>& timesNs) {
    IntervalStats r;
    if (timesNs.size() < 2) return r;
    std::vector<float> gaps;
    gaps.reserve(timesNs.size() - 1);
    for (size_t i = 1; i < timesNs.size(); i++) {
        const double ms = static_cast<double>(timesNs[i] - timesNs[i - 1]) / 1e6;
        gaps.push_back(static_cast<float>(ms));
        r.maxGapMs = std::max(r.maxGapMs, ms);
    }
    const Stats s = computeStats(gaps);
    r.count = gaps.size();
    r.meanMs = s.mean;
    r.jitterMs = s.stddev;
    // The rate from the whole span, not from the mean of rounded gaps.
    const double span = static_cast<double>(timesNs.back() - timesNs.front()) / 1e9;
    r.rateHz = span > 0 ? static_cast<double>(r.count) / span : 0;
    return r;
}

std::vector<float> resampleUniform(const std::vector<double>& times, const std::vector<float>& values, double rate, size_t count) {
    std::vector<float> out;
    if (times.size() != values.size() || times.empty() || rate <= 0 || count == 0) return out;
    out.resize(count);
    const double end = times.back();
    size_t j = 0;  // times[j] <= t < times[j + 1], moving forward only
    for (size_t k = 0; k < count; k++) {
        const double t = end - static_cast<double>(count - 1 - k) / rate;
        while (j + 1 < times.size() && times[j + 1] <= t) j++;
        if (t <= times.front()) out[k] = values.front();
        else if (j + 1 >= times.size()) out[k] = values.back();
        else {
            const double span = times[j + 1] - times[j];
            const double f = span > 0 ? (t - times[j]) / span : 0;
            out[k] = static_cast<float>(values[j] + (values[j + 1] - values[j]) * f);
        }
    }
    return out;
}

void fftInPlace(std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    if (n < 2 || (n & (n - 1)) != 0) return;
    for (size_t i = 1, j = 0; i < n; i++) {  // bit-reversal permutation
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t length = 2; length <= n; length <<= 1) {  // iterative Cooley-Tukey butterflies
        const double angle = -2 * kPi / static_cast<double>(length);
        const std::complex<double> step(std::cos(angle), std::sin(angle));
        for (size_t i = 0; i < n; i += length) {
            std::complex<double> w(1, 0);
            for (size_t k = 0; k < length / 2; k++) {
                const std::complex<float> u = a[i + k];
                const std::complex<float> v = a[i + k + length / 2] * std::complex<float>(w);
                a[i + k] = u + v;
                a[i + k + length / 2] = u - v;
                w *= step;
            }
        }
    }
}

size_t fftSizeFor(size_t n, size_t low, size_t high) {
    size_t size = low;
    while (size * 2 <= n && size * 2 <= high) size *= 2;
    return size;
}

Spectrum computeSpectrum(const std::vector<float>& uniform, double rate) {
    Spectrum s;
    if (uniform.size() < 8 || rate <= 0) return s;
    const size_t n = fftSizeFor(uniform.size(), 8, 1 << 16);
    const size_t offset = uniform.size() - n;  // the newest n values
    double mean = 0;
    for (size_t i = 0; i < n; i++) mean += uniform[offset + i];
    mean /= static_cast<double>(n);
    std::vector<std::complex<float>> data(n);
    double windowSum = 0;
    for (size_t i = 0; i < n; i++) {
        const double w = 0.5 - 0.5 * std::cos(2 * kPi * static_cast<double>(i) / static_cast<double>(n));  // Hann
        windowSum += w;
        data[i] = std::complex<float>(static_cast<float>((uniform[offset + i] - mean) * w), 0);
    }
    fftInPlace(data);
    s.size = n;
    s.binHz = rate / static_cast<double>(n);
    s.amplitude.resize(n / 2 + 1);
    for (size_t k = 0; k <= n / 2; k++) {
        // Single-sided amplitude: a sine of amplitude A shows as A at its bin.
        const double scale = (k == 0 || k == n / 2 ? 1.0 : 2.0) / windowSum;
        s.amplitude[k] = static_cast<float>(std::abs(data[k]) * scale);
    }
    size_t best = 1;
    for (size_t k = 2; k < n / 2; k++)
        if (s.amplitude[k] > s.amplitude[best]) best = k;
    s.peakAmplitude = s.amplitude[best];
    double shift = 0;
    if (best > 0 && best + 1 < s.amplitude.size()) {
        // A Gaussian through the three bins around the peak: log-parabolic interpolation.
        const double a = std::log(std::max(s.amplitude[best - 1], 1e-12f));
        const double b = std::log(std::max(s.amplitude[best], 1e-12f));
        const double c = std::log(std::max(s.amplitude[best + 1], 1e-12f));
        const double denominator = a - 2 * b + c;
        if (denominator < 0) shift = std::clamp(0.5 * (a - c) / denominator, -0.5, 0.5);
    }
    s.peakHz = (static_cast<double>(best) + shift) * s.binHz;
    return s;
}

LevelAngles levelAngles(const float g[3]) {
    LevelAngles a;
    const double norm = std::sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
    if (norm < 1e-3) return a;
    a.x = static_cast<float>(std::atan2(g[0], g[2]) * kDegrees);
    a.y = static_cast<float>(std::atan2(g[1], g[2]) * kDegrees);
    a.tilt = static_cast<float>(std::acos(std::clamp(std::fabs(g[2]) / norm, 0.0, 1.0)) * kDegrees);
    a.edge = static_cast<float>(std::atan2(g[0], g[1]) * kDegrees);
    return a;
}

bool compassHeading(const float gravity[3], const float magnetic[3], float& heading, float& dip) {
    // The same construction as Android's SensorManager.getRotationMatrix(): east = field x up,
    // north = up x east, both in the phone's axes; the top edge is the y axis.
    const double ax = gravity[0], ay = gravity[1], az = gravity[2];
    const double ex = magnetic[0], ey = magnetic[1], ez = magnetic[2];
    double hx = ey * az - ez * ay, hy = ez * ax - ex * az, hz = ex * ay - ey * ax;
    const double normH = std::sqrt(hx * hx + hy * hy + hz * hz);
    const double normA = std::sqrt(ax * ax + ay * ay + az * az);
    const double normE = std::sqrt(ex * ex + ey * ey + ez * ez);
    if (normA < 0.1 || normE < 0.1 || normH < 0.1 * normE) return false;  // free fall, or field along gravity
    hx /= normH;
    hy /= normH;
    hz /= normH;
    const double ux = ax / normA, uy = ay / normA, uz = az / normA;
    const double my = uz * hx - ux * hz;  // north, y component
    const double degrees = std::fmod(std::atan2(hy, my) * kDegrees + 360.0, 360.0);
    heading = static_cast<float>(degrees);
    // The field points down into the ground in the northern hemisphere: a positive dip.
    dip = static_cast<float>(std::asin(std::clamp(-(ex * ux + ey * uy + ez * uz) / normE, -1.0, 1.0)) * kDegrees);
    return true;
}

const char* compassPoint(float heading) {
    static const char* const kPoints[16] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                            "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    float h = std::fmod(heading, 360.0f);
    if (h < 0) h += 360;
    return kPoints[static_cast<int>(std::floor(h / 22.5f + 0.5f)) % 16];
}

}  // namespace seismo
