// Times one block of N MONO voices: 48 kHz, 256 frames, deadline 5.333 ms. The load is that of
// TranceTracker's pt-bench "MONO x1" and "MONO x8" (tools/bench/bench.cpp): each voice gets a new note every
// four 16th steps at 128 BPM, on a reset voice that takes over the last note's state. Without the engine
// around the voices.
#include "common.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

constexpr int RATE = 48000;
constexpr int FRAMES = 256;
constexpr int STEP = RATE * 60 / 128 / 4;
constexpr int HOLD = STEP * 4;
constexpr double DEADLINE_US = 1e6 * FRAMES / RATE;

struct Track {
    std::unique_ptr<synth::va::Voice> voice;
    synth::va::Carry carry;
    int64_t next = 0;
    int count = 0;
    float note = 48.0f;
};

struct Rig {
    std::vector<Track> tracks;
    const uint8_t* patch;
    int64_t pos = 0;
    float mix[FRAMES] = {};

    Rig(int voices, const uint8_t* p) : tracks(voices), patch(p) {
        for (int t = 0; t < voices; ++t) {
            tracks[t].voice = mono::make_voice(RATE);
            tracks[t].next = t * (STEP / 2);
        }
    }

    void add(Track& t, int from, int to) {
        float buf[FRAMES];
        if (to <= from || t.count == 0) return;
        t.voice->render(buf, to - from, t.note);
        for (int i = from; i < to; ++i) mix[i] += buf[i - from];
    }

    void block() {
        static const int SCALE[8] = {0, 3, 5, 7, 10, 12, 15, 17};
        std::fill(mix, mix + FRAMES, 0.0f);
        for (size_t k = 0; k < tracks.size(); ++k) {
            Track& t = tracks[k];
            int at = 0;
            if (t.next < pos + FRAMES) {
                at = static_cast<int>(t.next - pos);
                add(t, 0, at);
                if (t.count > 0) t.voice->save(t.carry);
                t.voice->reset();
                mono::apply(*t.voice, patch);
                t.voice->load(t.carry, t.count > 0);
                t.note = static_cast<float>(48 + SCALE[(k * 3 + t.count) % 8]);
                t.voice->noteOn(t.note, 100, false);
                ++t.count;
                t.next += HOLD;
            }
            add(t, at, FRAMES);
        }
        pos += FRAMES;
    }
};

struct Row {
    std::string name;
    int voices, runs;
    size_t blocks;
    double mean, sd, p99, worst, runMin, runMax, rms;
    bool finite;
};

Row measure(const std::string& name, int voices, const uint8_t* patch, int runs, double seconds) {
    const int warm = 2 * RATE / FRAMES;
    const int measured = static_cast<int>(seconds * RATE / FRAMES);
    Row r{name, voices, runs, 0, 0, 0, 0, 0, 0, 0, 0, true};
    std::vector<double> times;
    times.reserve(static_cast<size_t>(measured) * runs);
    double energy = 0;
    for (int run = 0; run < runs; ++run) {
        Rig rig(voices, patch);
        double sum = 0;
        for (int b = 0; b < warm + measured; ++b) {
            const auto a = std::chrono::steady_clock::now();
            rig.block();
            const auto z = std::chrono::steady_clock::now();
            for (float x : rig.mix) {
                if (!mono::is_finite(x)) r.finite = false;
                else if (b >= warm) energy += static_cast<double>(x) * x;
            }
            if (b < warm) continue;
            const double us = std::chrono::duration<double, std::micro>(z - a).count();
            times.push_back(us);
            sum += us;
        }
        const double m = sum / measured;
        if (run == 0 || m < r.runMin) r.runMin = m;
        if (run == 0 || m > r.runMax) r.runMax = m;
    }
    r.blocks = times.size();
    for (double t : times) r.mean += t;
    r.mean /= r.blocks;
    for (double t : times) r.sd += (t - r.mean) * (t - r.mean);
    r.sd = std::sqrt(r.sd / r.blocks);
    std::sort(times.begin(), times.end());
    r.p99 = times[static_cast<size_t>(0.99 * (r.blocks - 1))];
    r.worst = times.back();
    r.rms = std::sqrt(energy / (static_cast<double>(r.blocks) * FRAMES));
    std::fprintf(stderr, "%-10s x%d: mean %.1f us (%.1f %% of this machine's deadline), rms %.4f\n",
                 name.c_str(), voices, r.mean, 100 * r.mean / DEADLINE_US, r.rms);
    return r;
}

}  // namespace

// The region callgrind counts (--toggle-collect).
extern "C" __attribute__((noinline)) void mono_profiled_region(Rig* rig, int blocks) {
    for (int b = 0; b < blocks; ++b) rig->block();
}

int main(int argc, char** argv) {
    mono::flush_to_zero();
    int runs = 5;
    double seconds = 30, patchSeconds = 10;
    const char* json = nullptr;
    bool profile = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--profile") profile = true;
        else if (a == "--runs" && i + 1 < argc) runs = std::atoi(argv[++i]);
        else if (a == "--seconds" && i + 1 < argc) seconds = std::atof(argv[++i]);
        else if (a == "--patch-seconds" && i + 1 < argc) patchSeconds = std::atof(argv[++i]);
        else if (a == "--json" && i + 1 < argc) json = argv[++i];
        else return 64;
    }

    // The engine's default parameters.
    uint8_t def[mono::PARAM_COUNT];
    for (int i = 0; i < mono::PARAM_COUNT; ++i) def[i] = synth::va::mono_engine().params[i].def;

    if (profile) {
        Rig rig(1, def);
        mono_profiled_region(&rig, 2 * RATE / FRAMES);
        float sum = 0;
        for (float x : rig.mix) sum += x;
        return mono::is_finite(sum) ? 0 : 1;
    }

    std::vector<Row> rows;
    for (int voices : {1, 8}) rows.push_back(measure("default", voices, def, runs, seconds));
    for (const auto& p : mono::PATCHES) rows.push_back(measure(p.id, 8, p.value, 1, patchSeconds));

    bool ok = true;
    std::FILE* f = json ? std::fopen(json, "w") : stdout;
    if (!f) return 1;
    std::fprintf(f, "{\"deadline_us\":%.3f,\"rows\":[", DEADLINE_US);
    for (size_t i = 0; i < rows.size(); ++i) {
        const Row& r = rows[i];
        // A silent or non-finite load is no result.
        const bool sane = r.finite && r.rms > 0.001;
        ok = ok && sane;
        std::fprintf(f,
                     "%s\n{\"name\":\"%s\",\"voices\":%d,\"runs\":%d,\"n\":%zu,\"mean_us\":%.3f,\"sd_us\":%.3f,"
                     "\"p99_us\":%.3f,\"worst_us\":%.3f,\"run_mean_min_us\":%.3f,\"run_mean_max_us\":%.3f,"
                     "\"rms\":%.5f,\"sane\":%s}",
                     i ? "," : "", r.name.c_str(), r.voices, r.runs, r.blocks, r.mean, r.sd, r.p99, r.worst,
                     r.runMin, r.runMax, r.rms, sane ? "true" : "false");
    }
    std::fprintf(f, "\n]}\n");
    if (json) std::fclose(f);
    if (!ok) std::fprintf(stderr, "a load was silent or non-finite\n");
    return ok ? 0 : 1;
}
