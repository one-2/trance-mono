// Counts the solver work of one voice per patch (a "stats" variant: see x.py). Prints a Markdown table.
#include "common.h"
#include "xstats.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr int RATE = 48000;

struct Load {
    std::string name;
    uint8_t value[mono::PARAM_COUNT];
    int note;
};

void run(const Load& l) {
    auto v = mono::make_voice(RATE);
    mono::apply(*v, l.value);
    xstats() = XStats{};
    float buf[256];
    v->noteOn(static_cast<float>(l.note), 100, false);
    for (int b = 0; b < 750; ++b) v->render(buf, 256, static_cast<float>(l.note));  // 4 s held
    v->noteOff();
    for (int b = 0; b < 188; ++b) v->render(buf, 256, static_cast<float>(l.note));  // 1 s released
    const XStats& s = xstats();
    if (s.samples == 0) {
        std::printf("| %s | no samples |\n", l.name.c_str());
        return;
    }
    long iters = 0, h5 = 0, h9 = 0, most = 0;
    for (int i = 0; i < 34; ++i) {
        iters += i * s.hist[i];
        if (i >= 5 && i <= 8) h5 += s.hist[i];
        if (i >= 9) h9 += s.hist[i];
        if (s.hist[i]) most = i;
    }
    const double n = double(s.samples);
    std::printf("| %s | %ld | %.3f | %.1f | %.1f | %.1f | %.1f | %.3f | %.3f | %ld | %ld | %ld | %.3f | %.3f | %.3f |\n",
                l.name.c_str(), s.samples, iters / n, 100 * s.hist[1] / n, 100 * s.hist[2] / n,
                100 * (s.hist[3] + s.hist[4]) / n, 100 * h5 / n, 100 * h9 / n, 100 * s.coefs / n, most, s.retried,
                s.failures, s.vcaSolves / n, s.vcaIters / n, s.knee / n);
}

}  // namespace

int main() {
    mono::flush_to_zero();
    std::vector<Load> loads;
    Load def{"default", {}, 48};
    for (int i = 0; i < mono::PARAM_COUNT; ++i) def.value[i] = synth::va::mono_engine().params[i].def;
    loads.push_back(def);
    for (const auto& p : mono::PATCHES) {
        Load l{p.id, {}, 48};
        std::memcpy(l.value, p.value, sizeof l.value);
        loads.push_back(l);
    }
    //             OSC   PW    SUB   NOISE FREQ  RES   ENV   KYBD  MOD   LFO   A     D     S     R     PORTA SW
    loads.push_back({"res-top", {0xF0, 0, 0, 0, 0xFF, 0xFF, 0, 0xFF, 0x80, 0x60, 0, 0, 0xFF, 0x20, 0, 0}, 60});
    loads.push_back({"res-high", {0xFF, 0, 0xA9, 0, 0xC0, 0xFF, 0x60, 0xFF, 0x80, 0x60, 0, 0x60, 0xC0, 0x20, 0, 0}, 72});
    loads.push_back({"hot", {0xFF, 0, 0xA9, 0xFF, 0x70, 0xC0, 0xFF, 0x80, 0x80, 0x60, 0, 0x60, 0x80, 0x20, 0, 0}, 36});

    std::printf("| patch | samples n | iterations per sample | 1 it %% | 2 it %% | 3-4 %% | 5-8 %% | >=9 %% | "
                "coefficient updates %% | most its | retried | failed | TR28 Newton runs per sample | "
                "TR28 its per sample | knee calls per sample |\n");
    std::printf("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|\n");
    for (const auto& l : loads) run(l);
    return 0;
}
