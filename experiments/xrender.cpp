// Renders the test phrases of one variant to raw float32 files, and compares two such files.
// Usage: xrender render DIR
//        xrender compare REF_DIR TEST_DIR
// compare prints one line per phrase:
//   name level_diff_dB residual_dB lag spectrum_mean_dB third_octave_max_dB
//   residual_dB: RMS of (test - ref) against RMS of ref, at the best whole-sample lag within 80 samples.
//                It means nothing for a free-running oscillation or for noise from another rate.
//   spectrum_mean_dB: mean |difference| of the 4096-point magnitude spectra, over bins above -70 dB.
//   third_octave_max_dB: largest |level difference| of a third-octave band above -60 dB, 30 Hz-20 kHz.
#include "common.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

constexpr int RATE = 48000;
constexpr int FRAMES = 256;

struct Phrase {
    std::string name;
    uint8_t value[mono::PARAM_COUNT];
    std::vector<int> notes;
    double each, gate;
};

std::vector<Phrase> phrases() {
    std::vector<Phrase> out;
    for (const auto& p : mono::PATCHES) {
        Phrase ph{p.id, {}, {36, 48, 55, 60}, 1.0, 0.7};
        std::memcpy(ph.value, p.value, sizeof ph.value);
        out.push_back(ph);
    }
    //                       OSC   PW    SUB   NOISE FREQ  RES   ENV   KYBD  MOD   LFO   A     D     S     R     PORTA SW
    const auto extra = [&out](const char* name, std::initializer_list<int> v, std::vector<int> notes) {
        Phrase ph{name, {}, notes, 1.0, 0.8};
        int i = 0;
        for (int x : v) ph.value[i++] = static_cast<uint8_t>(x);
        out.push_back(ph);
    };
    // A bright saw with the filter open: aliasing shows here.
    extra("top", {0xF0, 0, 0, 0, 0xFF, 0, 0, 0, 0x80, 0x60, 0, 0, 0xFF, 0x10, 0, 0}, {84, 96, 103});
    // Resonance at the top of the cutoff range: the hardest case for the solver.
    extra("hires", {0xFF, 0, 0xA9, 0, 0xE0, 0xFF, 0x60, 0xFF, 0x80, 0x60, 0, 0x60, 0xC0, 0x20, 0, 0}, {48, 72, 84});
    // A loud mix with resonance: the capacitors reach the rails.
    extra("hot", {0xFF, 0, 0xA9, 0xFF, 0x70, 0xC0, 0xFF, 0x80, 0x80, 0x60, 0, 0x60, 0x80, 0x20, 0, 0}, {36, 48});
    return out;
}

std::vector<float> play(const Phrase& ph) {
    auto v = mono::make_voice(RATE);
    mono::apply(*v, ph.value);
    std::vector<float> out;
    float buf[FRAMES];
    for (int note : ph.notes) {
        const int total = static_cast<int>(ph.each * RATE);
        const int gate = static_cast<int>(ph.gate * RATE);
        v->noteOn(static_cast<float>(note), 100, false);
        bool held = true;
        for (int at = 0; at < total;) {
            if (held && at >= gate) {
                v->noteOff();
                held = false;
            }
            int n = std::min(FRAMES, total - at);
            if (held) n = std::min(n, gate - at);
            v->render(buf, n, static_cast<float>(note));
            out.insert(out.end(), buf, buf + n);
            at += n;
        }
    }
    return out;
}

std::vector<float> load(const std::string& path) {
    std::vector<float> x;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return x;
    float buf[4096];
    size_t n;
    while ((n = std::fread(buf, sizeof(float), 4096, f)) > 0) x.insert(x.end(), buf, buf + n);
    std::fclose(f);
    return x;
}

void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2 * 3.14159265358979323846 / len;
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1);
            for (size_t j = 0; j < len / 2; ++j) {
                const auto u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

constexpr int N = 4096;

// Power per bin, Hann window, a full-scale sine reads about 0 dB.
std::vector<double> power(const std::vector<float>& x, size_t at) {
    std::vector<std::complex<double>> a(N);
    for (int i = 0; i < N; ++i)
        a[i] = x[at + i] * (0.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * i / N));
    fft(a);
    std::vector<double> p(N / 2);
    for (int i = 0; i < N / 2; ++i) p[i] = std::norm(a[i]) / (double(N) * N / 16);
    return p;
}

double db10(double p) { return 10 * std::log10(p + 1e-30); }

void compare(const std::string& name, const std::vector<float>& r, const std::vector<float>& t) {
    const size_t n = std::min(r.size(), t.size());
    if (n < N) {
        std::printf("%s nodata\n", name.c_str());
        return;
    }
    double er = 0, et = 0;
    for (size_t i = 0; i < n; ++i) {
        er += double(r[i]) * r[i];
        et += double(t[i]) * t[i];
    }
    const int L = 80;
    double best = 1e300;
    int lag = 0;
    for (int d = -L; d <= L; ++d) {
        double s = 0;
        for (size_t i = L; i + L < std::min<size_t>(n, 96000); ++i) {
            const double e = double(t[i + d]) - r[i];
            s += e * e;
        }
        if (s < best) {
            best = s;
            lag = d;
        }
    }
    double res = 0, ref = 0;
    for (size_t i = L; i + L < n; ++i) {
        const double e = double(t[i + lag]) - r[i];
        res += e * e;
        ref += double(r[i]) * r[i];
    }

    double sum = 0;
    long count = 0;
    std::vector<double> br(N / 2, 0), bt(N / 2, 0);
    for (size_t at = 0; at + N <= n; at += N / 2) {
        const auto pr = power(r, at), pt = power(t, at);
        for (int i = 1; i < N / 2; ++i) {
            br[i] += pr[i];
            bt[i] += pt[i];
            const double a = db10(pr[i]), b = db10(pt[i]);
            if (a > -70 || b > -70) {
                sum += std::fabs(std::max(a, -90.0) - std::max(b, -90.0));
                ++count;
            }
        }
    }
    const double frames = double((n - N) / (N / 2) + 1);
    double worst = 0;
    for (double lo = 30; lo < 20000; lo *= std::cbrt(2.0)) {
        const int a = std::max(1, int(lo * N / RATE));
        const int b = std::min(N / 2, std::max(a + 1, int(lo * std::cbrt(2.0) * N / RATE)));
        double x = 0, y = 0;
        for (int i = a; i < b; ++i) {
            x += br[i] / frames;
            y += bt[i] / frames;
        }
        if (db10(x) > -60 || db10(y) > -60)
            worst = std::max(worst, std::fabs(std::max(db10(x), -90.0) - std::max(db10(y), -90.0)));
    }
    std::printf("%s %.3f %.1f %d %.3f %.3f\n", name.c_str(), db10(et / n) - db10(er / n), db10(res / (ref + 1e-30)), lag,
                count ? sum / count : 0.0, worst);
}

}  // namespace

int main(int argc, char** argv) {
    mono::flush_to_zero();
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "render" && argc == 3) {
        for (const Phrase& ph : phrases()) {
            const auto x = play(ph);
            const std::string path = std::string(argv[2]) + "/" + ph.name + ".f32";
            std::FILE* f = std::fopen(path.c_str(), "wb");
            if (!f) return 1;
            std::fwrite(x.data(), sizeof(float), x.size(), f);
            std::fclose(f);
        }
        return 0;
    }
    if (mode == "compare" && argc == 4) {
        for (const Phrase& ph : phrases())
            compare(ph.name, load(std::string(argv[2]) + "/" + ph.name + ".f32"),
                    load(std::string(argv[3]) + "/" + ph.name + ".f32"));
        return 0;
    }
    return 64;
}
