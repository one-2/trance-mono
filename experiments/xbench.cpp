// Times one block of 8 MONO voices (48 kHz, 256 frames). The load is that of ci/bench.cpp.
// Usage: xbench [--seconds S] [--voices N] [--profile PATCH]
// Prints one line per patch: patch mean_us sd_us blocks rms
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

}  // namespace

// The region callgrind counts (--toggle-collect).
extern "C" __attribute__((noinline)) void mono_profiled_region(Rig* rig, int blocks) {
    for (int b = 0; b < blocks; ++b) rig->block();
}

int main(int argc, char** argv) {
    mono::flush_to_zero();
    double seconds = 3;
    int voices = 8;
    std::string profile;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--seconds" && i + 1 < argc) seconds = std::atof(argv[++i]);
        else if (a == "--voices" && i + 1 < argc) voices = std::atoi(argv[++i]);
        else if (a == "--profile" && i + 1 < argc) profile = argv[++i];
        else return 64;
    }

    uint8_t def[mono::PARAM_COUNT];
    for (int i = 0; i < mono::PARAM_COUNT; ++i) def[i] = synth::va::mono_engine().params[i].def;

    if (!profile.empty()) {
        const uint8_t* patch = def;
        for (const auto& p : mono::PATCHES)
            if (profile == p.id) patch = p.value;
        Rig rig(1, patch);
        mono_profiled_region(&rig, 2 * RATE / FRAMES);
        float sum = 0;
        for (float x : rig.mix) sum += x;
        return mono::is_finite(sum) ? 0 : 1;
    }

    std::vector<std::pair<std::string, const uint8_t*>> loads = {{"default", def}};
    for (const char* id : {"lead", "acid", "noise", "selfosc"})
        for (const auto& p : mono::PATCHES)
            if (std::string(p.id) == id) loads.push_back({p.id, p.value});

    bool ok = true;
    for (const auto& load : loads) {
        const int warm = RATE / 2 / FRAMES;
        const int measured = static_cast<int>(seconds * RATE / FRAMES);
        Rig rig(voices, load.second);
        std::vector<double> times;
        times.reserve(measured);
        double energy = 0;
        for (int b = 0; b < warm + measured; ++b) {
            const auto a = std::chrono::steady_clock::now();
            rig.block();
            const auto z = std::chrono::steady_clock::now();
            if (b < warm) continue;
            for (float x : rig.mix) {
                if (!mono::is_finite(x)) ok = false;
                else energy += static_cast<double>(x) * x;
            }
            times.push_back(std::chrono::duration<double, std::micro>(z - a).count());
        }
        double mean = 0, sd = 0;
        for (double t : times) mean += t;
        mean /= times.size();
        for (double t : times) sd += (t - mean) * (t - mean);
        sd = std::sqrt(sd / times.size());
        const double rms = std::sqrt(energy / (static_cast<double>(times.size()) * FRAMES));
        std::printf("%s %.3f %.3f %zu %.5f\n", load.first.c_str(), mean, sd, times.size(), rms);
    }
    return ok ? 0 : 1;
}
