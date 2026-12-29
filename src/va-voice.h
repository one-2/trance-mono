#pragma once
#include <memory>
#include <cstdint>

// The virtual-analog engines' one interface. Each engine lives in its own folder under synths/va and is
// a mono sound source: the tracker gives it notes and reads samples, as it does with FM and MACRO.
// It depends on nothing else in native/.
namespace synth::va {

constexpr int PARAMS = 16;   // the most an engine has

struct Param {
    const char* name;        // on screen: upper case, at most 6 characters
    uint8_t     def;         // 00..top
    uint8_t     top;         // the highest value; each hex digit goes up to this one's

    constexpr Param(const char* n, uint8_t d, uint8_t t = 0xFF) : name(n), def(d), top(t) {}
};

// A value the parameter takes: both hex digits within `top`'s.
constexpr bool takes(uint8_t value, uint8_t top) { return (value >> 4) <= (top >> 4) && (value & 15) <= (top & 15); }

// An edit from `from` to `to`, moved on to the next value the parameter takes, so that no step is one
// that changes nothing. Past the last one: `top`.
inline int snap(int from, int to, uint8_t top) {
    const int dir = to >= from ? 1 : -1;
    for (int v = to; v >= 0 && v <= 0xFF; v += dir)
        if (takes(static_cast<uint8_t>(v), top)) return v;
    return dir > 0 ? top : 0;
}

// What a track keeps of an engine's last note for its next one, which plays on another instance or on a
// reset one. Each engine packs its own bytes.
struct Carry {
    bool valid = false;
    alignas(8) unsigned char bytes[160] = {};
};

struct Preset {
    const char* name;        // upper case, at most 12 characters
    uint8_t     value[PARAMS];
};

class Voice {
public:
    virtual ~Voice() = default;

    // Control thread, once, before any other call. It may allocate. Every other call may not.
    virtual void prepare(float sampleRate) = 0;

    // ⚠️ Audio thread: no allocation, lock, wait, I/O or exception from here on.

    // Silent, all state cleared: the same calls after it give the same samples.
    virtual void reset() = 0;
    virtual void set(int param, uint8_t value) = 0;
    // `midiNote` 60 = C-4; `velocity` 1..127. `legato`: the song slides into this note from the one
    // that still sounds, so the envelopes go on.
    virtual void noteOn(float midiNote, int velocity, bool legato) = 0;
    virtual void noteOff() = 0;
    // `frames` samples, about within ±1, written over `out`. `midiNote` is the pitch now, fractions and
    // the song's slides and vibrato included.
    virtual void render(float* out, int frames, float midiNote) = 0;
    virtual bool finished() const = 0;   // silent, and stays so

    // After a render(): what the track's next note takes over.
    virtual void save(Carry&) const {}
    // After reset() and set(), before noteOn(). `sounding`: the track's last note of this engine still
    // sounds.
    virtual void load(const Carry&, bool /*sounding*/) {}
};

struct Engine {
    const char*   name;          // on screen
    const Param*  params;
    int           paramCount;    // 0: not built yet
    const Preset* presets;
    int           presetCount;
    std::unique_ptr<Voice> (*make)();
};

// Each defined in its folder's engine.cpp. ⚠️ Append only: a project file stores the number.
const Engine& acid_engine();
const Engine& poly_engine();
const Engine& mono_engine();
const Engine& hoover_engine();

constexpr int ENGINES = 4;
inline const Engine& engine(int i) {
    switch (i) {
        case 1:  return poly_engine();
        case 2:  return mono_engine();
        case 3:  return hoover_engine();
        default: return acid_engine();
    }
}

}  // namespace synth::va
