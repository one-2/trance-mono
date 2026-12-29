// Two checks on a MONO engine, over the parameter extremes (Linux, glibc):
//   1. no call after prepare() allocates, frees, locks or waits;
//   2. every output sample is finite.
// Allocation, lock and wait functions are replaced in this program and counted while `armed`.
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string_view>
#include <vector>

#include <dlfcn.h>
#include <pthread.h>

namespace {

volatile bool armed = false;
long violations = 0;
const char* firstViolation = "";

void note(const char* what) {
    if (!armed) return;
    if (violations++ == 0) firstViolation = what;
}

}  // namespace

extern "C" {
void* __libc_malloc(size_t);
void* __libc_calloc(size_t, size_t);
void* __libc_realloc(void*, size_t);
void* __libc_memalign(size_t, size_t);
void __libc_free(void*);

void* malloc(size_t n) noexcept { note("malloc"); return __libc_malloc(n); }
void* calloc(size_t a, size_t b) noexcept { note("calloc"); return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) noexcept { note("realloc"); return __libc_realloc(p, n); }
void* memalign(size_t a, size_t n) noexcept { note("memalign"); return __libc_memalign(a, n); }
void* aligned_alloc(size_t a, size_t n) noexcept { note("aligned_alloc"); return __libc_memalign(a, n); }
int posix_memalign(void** out, size_t a, size_t n) noexcept {
    note("posix_memalign");
    *out = __libc_memalign(a, n);
    return *out ? 0 : 12;
}
void free(void* p) noexcept {
    if (p) note("free");
    __libc_free(p);
}
}

// The hooks take the C symbol's name by an assembler label, so they need not repeat the headers' attributes.
#define HOOK(name, params, types, args)                                               \
    extern "C" int hook_##name params __asm__(#name);                                 \
    extern "C" int hook_##name params {                                               \
        static void* real = nullptr;                                                  \
        note(#name);                                                                  \
        if (!real) real = dlsym(RTLD_NEXT, #name);                                    \
        return reinterpret_cast<int(*) types>(real) args;                             \
    }

HOOK(pthread_mutex_lock, (void* m), (void*), (m))
HOOK(pthread_rwlock_rdlock, (void* m), (void*), (m))
HOOK(pthread_rwlock_wrlock, (void* m), (void*), (m))
HOOK(pthread_spin_lock, (void* m), (void*), (m))
HOOK(pthread_cond_wait, (void* c, void* m), (void*, void*), (c, m))
HOOK(pthread_cond_timedwait, (void* c, void* m, const void* t), (void*, void*, const void*), (c, m, t))
HOOK(sem_wait, (void* s), (void*), (s))
HOOK(nanosleep, (const void* a, void* b), (const void*, void*), (a, b))
HOOK(clock_nanosleep, (int c, int f, const void* a, void* b), (int, int, const void*, void*), (c, f, a, b))
HOOK(usleep, (unsigned u), (unsigned), (u))
HOOK(sched_yield, (), (), ())

namespace {

using mono::PARAM_COUNT;

struct Case {
    uint8_t v[PARAM_COUNT];
};

std::vector<uint8_t> extremes(int param) {
    const auto& p = synth::va::mono_engine().params[param];
    const std::string_view name = p.name;
    if (name == "OSC") return {0x00, 0x0F, 0xF0, 0xFF};
    if (name == "PW") return {0x00, 0x7F, 0x80, 0xBF, 0xC0, 0xFF};
    if (name == "SUB") return {0x00, 0x54, 0x55, 0xA9, 0xAA, 0xFF};
    if (name == "MOD") return {0x00, 0x7F, 0x80, 0x81, 0xFF};
    if (name == "SW") {
        std::vector<uint8_t> all;
        for (int v = 0; v <= p.top; ++v)
            if (synth::va::takes(static_cast<uint8_t>(v), p.top)) all.push_back(static_cast<uint8_t>(v));
        return all;
    }
    return {0x00, 0xFF};
}

std::vector<Case> cases() {
    Case def{}, hot{};
    for (int i = 0; i < PARAM_COUNT; ++i) def.v[i] = synth::va::mono_engine().params[i].def;
    hot = def;
    hot.v[0] = 0xFF;                                          // OSC
    hot.v[2] = hot.v[3] = hot.v[5] = hot.v[6] = 0xFF;         // SUB, NOISE, RESO, ENV

    std::vector<Case> out;
    for (const Case& base : {def, hot})
        for (int i = 0; i < PARAM_COUNT; ++i)
            for (uint8_t e : extremes(i)) {
                Case c = base;
                c.v[i] = e;
                out.push_back(c);
            }
    for (int i = 0; i < PARAM_COUNT; ++i)
        for (int j = i + 1; j < PARAM_COUNT; ++j)
            for (int k = 0; k < 4; ++k) {
                Case c = def;
                c.v[i] = (k & 1) ? extremes(i).back() : extremes(i).front();
                c.v[j] = (k & 2) ? extremes(j).back() : extremes(j).front();
                out.push_back(c);
            }
    uint32_t r = 0x12345678u;
    for (int n = 0; n < 512; ++n) {
        Case c{};
        for (int i = 0; i < PARAM_COUNT; ++i) {
            r ^= r << 13;
            r ^= r >> 17;
            r ^= r << 5;
            const auto e = extremes(i);
            c.v[i] = e[r % e.size()];
        }
        out.push_back(c);
    }
    Case lo{}, hi{};
    for (int i = 0; i < PARAM_COUNT; ++i) {
        lo.v[i] = extremes(i).front();
        hi.v[i] = extremes(i).back();
    }
    for (int n = 0; n < 3; ++n) {   // each of the three sample rates
        out.push_back(lo);
        out.push_back(hi);
        out.push_back(hi);
    }
    return out;
}

long nonfinite = 0;
float maxAbs = 0;

void run(synth::va::Voice& v, int frames, float note) {
    static float buf[1024];
    static const int SIZES[] = {256, 1, 17, 1024, 63, 65};
    for (int at = 0, k = 0; at < frames; ++k) {
        const int n = std::min(frames - at, SIZES[k % 6]);
        v.render(buf, n, note);
        for (int i = 0; i < n; ++i) {
            if (!mono::is_finite(buf[i])) ++nonfinite;
            else maxAbs = std::max(maxAbs, std::fabs(buf[i]));
        }
        at += n;
    }
}

// The detector itself: it must see an allocation and a lock, or a pass means nothing.
bool detector_works() {
    void* (*volatile alloc)(size_t) = &::operator new;
    void (*volatile release)(void*) = &::operator delete;
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    armed = true;
    release(alloc(64));
    const long afterAlloc = violations;
    pthread_mutex_lock(&m);
    armed = false;
    pthread_mutex_unlock(&m);
    const bool ok = afterAlloc >= 2 && violations > afterAlloc;
    violations = 0;
    firstViolation = "";
    return ok;
}

}  // namespace

int main(int argc, char** argv) {
    mono::flush_to_zero();
    if (!detector_works()) {
        std::fprintf(stderr, "the allocation and lock detector does not work\n");
        return 2;
    }

    const float rates[] = {44100, 48000, 96000};
    std::unique_ptr<synth::va::Voice> voices[3];
    for (int i = 0; i < 3; ++i) voices[i] = mono::make_voice(rates[i]);

    const std::vector<Case> all = cases();
    const float notes[] = {-50, 0, 60, 127, 200};
    long badCases = 0;
    const char* firstBad = "";
    static char badText[64];

    for (size_t c = 0; c < all.size(); ++c) {
        synth::va::Voice& v = *voices[c % 3];
        const float a = notes[c % 5], b = notes[(c / 5 + c + 2) % 5];
        const Case& next = all[(c + 1) % all.size()];
        const long before = nonfinite;
        synth::va::Carry carry;
        armed = true;
        v.reset();
        mono::apply(v, all[c].v);
        v.noteOn(a, c % 2 ? 1 : 127, false);
        run(v, 2048, a);
        mono::apply(v, next.v);   // a jump of every parameter while the note sounds
        run(v, 1024, a);
        v.noteOn(b, 127, true);
        run(v, 1024, b);
        v.noteOff();
        run(v, 1024, b);
        v.save(carry);
        v.reset();
        mono::apply(v, all[c].v);
        v.load(carry, true);
        v.noteOn(a, 100, false);
        run(v, 512, a);
        (void)v.finished();
        armed = false;
        if (nonfinite != before && badCases++ == 0) {
            int at = 0;
            for (int i = 0; i < PARAM_COUNT; ++i) at += std::snprintf(badText + at, sizeof badText - at, "%02X ", all[c].v[i]);
            firstBad = badText;
        }
    }

    // Ten seconds each at full resonance, and a release until the voice reports finished.
    for (const auto& patch : mono::PATCHES) {
        synth::va::Voice& v = *voices[1];
        uint8_t p[PARAM_COUNT];
        std::memcpy(p, patch.value, sizeof p);
        p[5] = 0xFF;
        armed = true;
        v.reset();
        mono::apply(v, p);
        v.noteOn(60, 127, false);
        run(v, 480000, 60);
        v.noteOff();
        for (int i = 0; i < 1000 && !v.finished(); ++i) run(v, 1024, 60);
        run(v, 4096, 60);
        armed = false;
    }

    // Reported, not checked: the same calls after reset() give the same samples.
    std::vector<float> first(8192), second(8192);
    for (auto* out : {&first, &second}) {
        synth::va::Voice& v = *voices[1];
        v.reset();
        mono::apply(v, mono::PATCHES[1].value);
        v.noteOn(60, 100, false);
        v.render(out->data(), 8192, 60);
    }
    const bool repeats = std::memcmp(first.data(), second.data(), first.size() * sizeof(float)) == 0;

    const bool ok = violations == 0 && nonfinite == 0;
    std::FILE* f = argc > 1 ? std::fopen(argv[1], "w") : stdout;
    if (!f) return 1;
    std::fprintf(f,
                 "{\"cases\":%zu,\"alloc_lock_wait_calls\":%ld,\"first_call\":\"%s\",\"nonfinite_samples\":%ld,"
                 "\"nonfinite_cases\":%ld,\"first_nonfinite_case\":\"%s\",\"max_abs\":%.4f,\"reset_repeats\":%s,"
                 "\"pass\":%s}\n",
                 all.size(), violations, firstViolation, nonfinite, badCases, firstBad, maxAbs,
                 repeats ? "true" : "false", ok ? "true" : "false");
    if (argc > 1) std::fclose(f);
    std::fprintf(stderr, "%zu cases, %ld alloc/lock/wait calls (%s), %ld non-finite samples, max |x| %.3f\n",
                 all.size(), violations, firstViolation, nonfinite, maxAbs);
    return ok ? 0 : 1;
}
