// Renders one WAV per typical patch and measures level, pitch, self-oscillation and envelope times.
// Usage: sound <wav dir> <suffix> <json file>. The two engines differ by design: nothing here can fail on
// a difference.
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

constexpr int RATE = 48000;
constexpr int FRAMES = 256;

// note < 0: note off.
struct Ev {
    double t;
    int note;
    bool legato;
};

struct Phrase {
    const char* patch;
    double seconds;
    std::vector<Ev> events;
};

std::vector<float> play(const uint8_t* patch, double seconds, const std::vector<Ev>& events) {
    auto v = mono::make_voice(RATE);
    mono::apply(*v, patch);
    std::vector<float> out(static_cast<size_t>(seconds * RATE), 0.0f);
    size_t at = 0, next = 0;
    float note = 60;
    while (at < out.size()) {
        while (next < events.size() && static_cast<size_t>(events[next].t * RATE) <= at) {
            const Ev& e = events[next++];
            if (e.note < 0) {
                v->noteOff();
            } else {
                note = static_cast<float>(e.note);
                v->noteOn(note, 100, e.legato);
            }
        }
        size_t n = std::min<size_t>(FRAMES, out.size() - at);
        if (next < events.size()) n = std::min(n, static_cast<size_t>(events[next].t * RATE) - at);
        v->render(out.data() + at, static_cast<int>(n), note);
        at += n;
    }
    return out;
}

void write_wav(const std::string& path, const std::vector<float>& x) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        std::perror(path.c_str());
        std::exit(1);
    }
    const auto u32 = [f](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    const auto u16 = [f](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t bytes = static_cast<uint32_t>(x.size() * sizeof(float));
    std::fwrite("RIFF", 1, 4, f);
    u32(36 + bytes);
    std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(3);   // IEEE float
    u16(1);
    u32(RATE);
    u32(RATE * 4);
    u16(4);
    u16(32);
    std::fwrite("data", 1, 4, f);
    u32(bytes);
    std::fwrite(x.data(), 1, bytes, f);
    std::fclose(f);
}

std::vector<Phrase> phrases() {
    std::vector<Phrase> out;
    const auto notes = [](std::initializer_list<int> list, double each, double gate) {
        std::vector<Ev> e;
        double t = 0;
        for (int n : list) {
            e.push_back({t, n, false});
            e.push_back({t + gate, -1, false});
            t += each;
        }
        return e;
    };
    out.push_back({"bass", 4.5, notes({36, 36, 48, 36, 39, 36, 43, 46, 36, 36, 48, 36, 39, 36, 43, 34}, 0.25, 0.18)});
    out.push_back({"lead", 4.5, notes({60, 63, 67, 72, 70, 67, 63, 65}, 0.5, 0.42)});
    out.push_back({"acid", 4.5,
                   {{0.00, 36, false}, {0.10, -1, false}, {0.12, 36, false}, {0.24, 48, true}, {0.34, -1, false},
                    {0.48, 39, false}, {0.58, -1, false}, {0.72, 36, false}, {0.84, 43, true}, {0.96, 46, true},
                    {1.06, -1, false}, {1.20, 36, false}, {1.30, -1, false}, {1.44, 48, false}, {1.56, 36, true},
                    {1.66, -1, false}, {1.92, 36, false}, {2.02, -1, false}, {2.16, 36, false}, {2.28, 48, true},
                    {2.38, -1, false}, {2.52, 39, false}, {2.62, -1, false}, {2.76, 36, false}, {2.88, 43, true},
                    {3.00, 46, true}, {3.10, -1, false}, {3.24, 51, false}, {3.36, 48, true}, {3.46, -1, false},
                    {3.60, 36, false}, {4.00, -1, false}}});
    out.push_back({"selfosc", 4.5, notes({48, 55, 60, 72}, 1.0, 0.9)});
    out.push_back({"pwm", 5.0, notes({48, 55}, 2.3, 2.0)});
    out.push_back({"sub", 4.5, notes({48, 43, 36, 41}, 1.0, 0.8)});
    out.push_back({"noise", 4.0, notes({60, 60, 60, 60, 60, 60, 60, 60}, 0.45, 0.2)});
    out.push_back({"glide", 4.5,
                   {{0.0, 36, false}, {0.8, 48, true}, {1.6, 43, true}, {2.4, 55, true}, {3.2, 36, true},
                    {3.9, -1, false}}});
    out.push_back({"lfo", 8.0, {{0.0, 45, false}, {7.0, -1, false}}});
    return out;
}

struct Row {
    std::string name, unit;
    double value;
};
std::vector<Row> rows;

double db(double x) { return x > 1e-9 ? 20 * std::log10(x) : -180.0; }

double peak_of(const std::vector<float>& x, double from, double to) {
    double p = 0;
    for (size_t i = static_cast<size_t>(from * RATE); i < static_cast<size_t>(to * RATE) && i < x.size(); ++i)
        p = std::max(p, static_cast<double>(std::fabs(x[i])));
    return p;
}

double rms_of(const std::vector<float>& x, double from, double to) {
    double s = 0;
    size_t n = 0;
    for (size_t i = static_cast<size_t>(from * RATE); i < static_cast<size_t>(to * RATE) && i < x.size(); ++i, ++n)
        s += static_cast<double>(x[i]) * x[i];
    return n ? std::sqrt(s / n) : 0;
}

// Rising crossings of the mean, armed below -30 % of the peak and confirmed above +30 %. 0: no period found.
double frequency(const std::vector<float>& x, double from, double to) {
    const size_t a = static_cast<size_t>(from * RATE), b = std::min(x.size(), static_cast<size_t>(to * RATE));
    double mean = 0;
    for (size_t i = a; i < b; ++i) mean += x[i];
    mean /= (b - a);
    double peak = 0;
    for (size_t i = a; i < b; ++i) peak = std::max(peak, std::fabs(x[i] - mean));
    if (peak < 1e-4) return 0;
    const double h = 0.3 * peak;
    bool armed = false;
    double zero = -1, first = -1, last = -1;
    int count = 0;
    for (size_t i = a + 1; i < b; ++i) {
        const double p = x[i - 1] - mean, q = x[i] - mean;
        if (q < -h) {
            armed = true;
            zero = -1;
        }
        if (armed && p < 0 && q >= 0) zero = (i - 1) + p / (p - q);
        if (armed && q > h && zero >= 0) {
            if (first < 0) first = zero;
            else ++count;
            last = zero;
            armed = false;
        }
    }
    return count > 1 ? count * RATE / (last - first) : 0;
}

struct Base {
    uint8_t v[mono::PARAM_COUNT];
};

// A saw with the filter open, no envelope on the filter, full sustain.
Base open_saw() {
    return {{0xF0, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x80, 0x60, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00}};
}

enum { OSC = 0, FREQ = 4, RES = 5, KYBD = 7, ATTACK = 10, DECAY = 11, SUSTN = 12, RELSE = 13, SW = 15 };

std::string hex(int v) {
    char b[8];
    std::snprintf(b, sizeof b, "%02X", v);
    return b;
}

void pitch_rows() {
    for (int note : {36, 48, 60, 72, 84}) {
        const Base p = open_saw();
        const auto x = play(p.v, 2.0, {{0, note, false}});
        const double f = frequency(x, 1.0, 2.0);
        const double expect = 440.0 * std::pow(2.0, (note - 69) / 12.0);
        rows.push_back({"pitch, note " + std::to_string(note), "Hz", f});
        rows.push_back({"pitch error, note " + std::to_string(note), "cents", f > 0 ? 1200 * std::log2(f / expect) : 0});
    }
}

void selfosc_rows() {
    Base p = open_saw();
    p.v[OSC] = 0x00;
    p.v[RES] = 0xFF;
    p.v[SW] = 0x03;   // the VCA on GATE
    for (int cut : {0x40, 0x60, 0x80, 0xA0, 0xC0}) {
        p.v[FREQ] = static_cast<uint8_t>(cut);
        const auto x = play(p.v, 3.0, {{0, 60, false}});
        rows.push_back({"self-oscillation, CUTOFF " + hex(cut), "Hz", frequency(x, 2.0, 3.0)});
        rows.push_back({"self-oscillation level, CUTOFF " + hex(cut), "dBFS rms", db(rms_of(x, 2.0, 3.0))});
    }
    p.v[FREQ] = 0x80;
    p.v[KYBD] = 0xFF;
    for (int note : {48, 60, 72}) {
        const auto x = play(p.v, 3.0, {{0, note, false}});
        rows.push_back({"self-oscillation, KYBD FF, note " + std::to_string(note), "Hz", frequency(x, 2.0, 3.0)});
    }
}

// The peak of each 2.5 ms: two periods of note 81 (880 Hz).
std::vector<double> envelope(const std::vector<float>& x) {
    std::vector<double> e;
    for (size_t i = 0; i + 120 <= x.size(); i += 120) {
        double p = 0;
        for (size_t k = i; k < i + 120; ++k) p = std::max(p, static_cast<double>(std::fabs(x[k])));
        e.push_back(p);
    }
    return e;
}
constexpr double WINDOW = 120.0 / RATE;

// -1: not reached within the render.
void envelope_rows() {
    for (int a : {0x00, 0x80, 0xC0}) {
        Base p = open_saw();
        p.v[ATTACK] = static_cast<uint8_t>(a);
        const auto e = envelope(play(p.v, 10.0, {{0, 81, false}}));
        const double level = *std::max_element(e.end() - 80, e.end());
        double t = -1;
        for (size_t i = 0; i < e.size(); ++i)
            if (e[i] >= 0.9 * level) {
                t = i * WINDOW;
                break;
            }
        rows.push_back({"attack to 90 %, ATTACK " + hex(a), "s", t});
    }
    for (int d : {0x40, 0x80, 0xC0}) {
        Base p = open_saw();
        p.v[DECAY] = static_cast<uint8_t>(d);
        p.v[SUSTN] = 0x00;
        const auto e = envelope(play(p.v, 12.0, {{0, 81, false}}));
        const size_t top = std::max_element(e.begin(), e.end()) - e.begin();
        double t = -1;
        for (size_t i = top; i < e.size(); ++i)
            if (e[i] <= 0.1 * e[top]) {
                t = (i - top) * WINDOW;
                break;
            }
        rows.push_back({"decay to -20 dB, DECAY " + hex(d), "s", t});
    }
    for (int r : {0x40, 0x80, 0xC0}) {
        Base p = open_saw();
        p.v[RELSE] = static_cast<uint8_t>(r);
        const auto e = envelope(play(p.v, 13.0, {{0, 81, false}, {1.0, -1, false}}));
        const size_t off = static_cast<size_t>(1.0 / WINDOW);
        const double level = *std::max_element(e.begin() + off - 80, e.begin() + off);
        double t = -1;
        for (size_t i = off; i < e.size(); ++i)
            if (e[i] <= 0.1 * level) {
                t = (i - off) * WINDOW;
                break;
            }
        rows.push_back({"release to -20 dB, RELSE " + hex(r), "s", t});
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 4) return 64;
    mono::flush_to_zero();
    const std::string dir = argv[1], suffix = argv[2];
    for (const Phrase& ph : phrases()) {
        const mono::Patch* patch = nullptr;
        for (const auto& p : mono::PATCHES)
            if (std::string(p.id) == ph.patch) patch = &p;
        if (!patch) return 1;
        const auto x = play(patch->value, ph.seconds, ph.events);
        write_wav(dir + "/" + ph.patch + "-" + suffix + ".wav", x);
        rows.push_back({std::string("level ") + ph.patch + ", peak", "dBFS", db(peak_of(x, 0, ph.seconds))});
        rows.push_back({std::string("level ") + ph.patch + ", rms", "dBFS", db(rms_of(x, 0, ph.seconds))});
    }
    pitch_rows();
    selfosc_rows();
    envelope_rows();

    std::FILE* f = std::fopen(argv[3], "w");
    if (!f) return 1;
    std::fprintf(f, "{\"rows\":[");
    for (size_t i = 0; i < rows.size(); ++i)
        std::fprintf(f, "%s\n{\"name\":\"%s\",\"unit\":\"%s\",\"value\":%.4f}", i ? "," : "", rows[i].name.c_str(),
                     rows[i].unit.c_str(), std::isfinite(rows[i].value) ? rows[i].value : -999.0);
    std::fprintf(f, "\n]}\n");
    std::fclose(f);
    return 0;
}
