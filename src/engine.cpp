// MONO: a Roland SH-101. The circuit model is in sh101/ (lemus, AGPL-3.0: README.md). This file is ours: it
// drives that model from the tracker in place of the unit's CPU and panel. Not affiliated with Roland.
#include "../va-voice.h"

#include "sh101/lfo.h"
#include "sh101/voice.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <type_traits>

namespace synth::va {
namespace {

enum Id { OSC, PW, SUB, NOISE, FREQ, RES, ENV, KYBD, MOD, LFORT, ATTACK, DECAY, SUSTN, RELSE, PORTA, SW, COUNT };
static_assert(COUNT <= PARAMS, "too many parameters");

// What each byte means: README.md, "Parameters".
constexpr Param kParams[COUNT] = {
    {"OSC", 0xF0},   {"PW", 0x00},    {"SUB", 0x40},   {"NOISE", 0x00},  {"CUTOFF", 0x48}, {"RESO", 0x30},
    {"ENV", 0x50},   {"KYBD", 0x60},  {"MOD", 0x80},   {"LFO", 0x60},    {"ATTACK", 0x00}, {"DECAY", 0x60},
    {"SUSTN", 0x40}, {"RELSE", 0x20}, {"PORTA", 0x00}, {"SW", 0x00, 0x35},
};

constexpr Preset kPresets[] = {
    //             OSC   PW    SUB   NOISE FREQ  RES   ENV   KYBD  MOD   LFO   A     D     S     R     PORTA SW
    {"SUB BASS",  {0xF0, 0x00, 0x40, 0x00, 0x48, 0x30, 0x50, 0x60, 0x80, 0x60, 0x00, 0x60, 0x40, 0x20, 0x00, 0x00}},
    {"PWM LEAD",  {0x0F, 0x98, 0x20, 0x00, 0x90, 0x30, 0x30, 0xC0, 0x80, 0x90, 0x10, 0x60, 0xC0, 0x40, 0x40, 0x00}},
    {"ACID LINE", {0xF0, 0x00, 0x00, 0x00, 0x30, 0xD0, 0x90, 0x40, 0x80, 0x60, 0x00, 0x58, 0x00, 0x18, 0x50, 0x00}},
    {"SLOW SWEEP",{0xAF, 0x40, 0x80, 0x00, 0x38, 0xA0, 0x00, 0x40, 0xD0, 0x20, 0x80, 0x80, 0xFF, 0x60, 0x00, 0x00}},
    {"NOISE HIT", {0x00, 0x00, 0x00, 0xE0, 0xA0, 0x20, 0x40, 0x00, 0x80, 0x60, 0x00, 0x40, 0x00, 0x30, 0x00, 0x00}},
};

// The panel is TRANSPOSE M, RANGE 8', tuned to A440: MIDI note n sounds as note n.
constexpr double kKcvOfNote0 = -36;  // KCV codes (1/12 V)
constexpr int kRangeCode = 24;       // RANGE 8'
constexpr int kRandomCentre = 30;    // the RANDOM sample-and-hold at no modulation
constexpr double kGapSeconds = 0.003;     // a repeated key: the gate's gap (upstream voice mode)
constexpr double kClkRstSeconds = 0.002;  // CLK RST at the first note in LFO trigger mode (the same)
constexpr double kQuietPeak = 3e-5;       // -90 dBFS
constexpr double kQuietEnv = 0.01;        // of the ENV's swing
constexpr double kQuietSeconds = 0.1;
constexpr double kGainSeconds = 0.002;    // velocity changes, smoothed
constexpr int CHUNK = 64;

class Mono final : public Voice {
public:
    void prepare(float sampleRate) override {
        rate_ = sampleRate;
        for (int i = 0; i < COUNT; ++i) value_[i] = kParams[i].def;
        voice_.setCalibration(sh101::Calibration::realUnit());
        applyControls();
        voice_.prepare(rate_);  // allocates
        gapSamples_ = std::max(1, static_cast<int>(kGapSeconds * rate_ + 0.5));
        clkRstSamples_ = std::max(1, static_cast<int>(kClkRstSeconds * rate_ + 0.5));
        quietSamples_ = static_cast<int>(kQuietSeconds * rate_);
        gainStep_ = static_cast<float>(1.0 - std::exp(-1.0 / (kGainSeconds * rate_)));
        reset();
    }

    // The model's own reset waits for the next note: it starts from the controls and the pitch then.
    void reset() override {
        fresh_ = true;
        asleep_ = true;
        held_ = false;
        gap_ = clkRst_ = quiet_ = 0;
        lines_ = sh101::CpuLines{};
        lines_.range = kRangeCode;
        lines_.random = kRandomCentre;
        random_ = 0x2545f491u;
        square_ = false;
        lfo_ = sh101::Lfo{};
        lfo_.prepare(rate_);
        hasNoise_ = false;
        gain_ = target_ = 0.0f;
        dirty_ = true;
    }

    void set(int param, uint8_t value) override {
        if (param < 0 || param >= COUNT || value_[param] == value) return;
        value_[param] = value;
        dirty_ = true;
    }

    void noteOn(float midiNote, int velocity, bool legato) override {
        if (dirty_) applyControls();
        const double kcv = kcvFor(midiNote);
        const double key = std::floor(kcv + 0.5);
        target_ = static_cast<float>(std::min(std::max(velocity, 1), 127)) / 127.0f;
        if (fresh_) {
            lines_.kcv = kcv;
            lines_.trigKcv = key;
            voice_.setLines(lines_);
            voice_.reset();  // the portamento starts on this note
            if (hasNoise_) voice_.setNoiseState(noise_);
            fresh_ = false;
            gain_ = target_;
        }
        if (asleep_) gain_ = target_;
        if (!legato) {
            // A new key press. The gate drops for a moment if the key was let go and the board has not seen
            // it yet, or if the same key is still down (GATE+TRIG). Another key in GATE+TRIG is a step on
            // the TRIG detector.
            const bool released = lines_.gate && !held_;
            const bool again = held_ && controls_.trigger == sh101::Trigger::GateTrig && key == lines_.trigKcv;
            if (released || again) gap_ = gapSamples_;
            lines_.trigKcv = key;
        }
        if (!held_ && controls_.trigger == sh101::Trigger::Lfo) clkRst_ = clkRstSamples_;
        lines_.kcv = kcv;
        held_ = true;
        asleep_ = false;
        quiet_ = 0;
    }

    void noteOff() override {
        held_ = false;
        gap_ = 0;
    }

    void render(float* out, int frames, float midiNote) override {
        if (dirty_) applyControls();
        if (asleep_) {
            // The MODULATOR runs on.
            for (int i = 0; i < frames; ++i) tickLfo();
            std::fill(out, out + frames, 0.0f);
            return;
        }
        lines_.kcv = kcvFor(midiNote);
        float peak = 0.0f;
        for (int at = 0; at < frames;) {
            int n = std::min(frames - at, CHUNK);
            if (gap_ > 0) n = std::min(n, gap_);
            if (clkRst_ > 0) n = std::min(n, clkRst_);
            lines_.gate = held_ && gap_ == 0;
            lines_.clkRst = clkRst_ > 0;
            lfo_.setClkRst(lines_.clkRst);
            voice_.setLines(lines_);
            sh101::ModFrame mod[CHUNK];
            int done = 0;
            for (int i = 0; i < n; ++i) {
                const bool stepped = tickLfo();
                mod[i] = {lfo_.current().tri, lfo_.current().square};
                if (stepped) {  // the RANDOM wave has a new step from this sample on
                    if (i > done) voice_.render(out + at + done, i - done, mod + done);
                    done = i;
                    voice_.setLines(lines_);
                }
            }
            voice_.render(out + at + done, n - done, mod + done);
            for (int i = at; i < at + n; ++i) {
                peak = std::max(peak, std::fabs(out[i]));
                gain_ += (target_ - gain_) * gainStep_;
                out[i] *= gain_;
            }
            if (gap_ > 0) gap_ -= n;
            if (clkRst_ > 0) clkRst_ -= n;
            at += n;
        }
        sleepWhenQuiet(peak, frames);
    }

    bool finished() const override { return asleep_; }

    // The MODULATOR, the RANDOM wave and the noise source run on from note to note, as one unit's do.
    void save(Carry& c) const override {
        Kept k{lfo_, {}, random_, lines_.random, square_};
        voice_.noiseState(k.noise);
        std::memcpy(c.bytes, &k, sizeof k);
        c.valid = true;
    }

    void load(const Carry& c, bool /*sounding*/) override {
        if (!c.valid) return;
        Kept k;
        std::memcpy(&k, c.bytes, sizeof k);
        lfo_ = k.lfo;
        random_ = k.random;
        lines_.random = k.line;
        square_ = k.square;
        noise_[0] = k.noise[0];
        noise_[1] = k.noise[1];
        hasNoise_ = true;  // the model's reset, at the next note, would start the noise over
    }

private:
    struct Kept {
        sh101::Lfo lfo;
        uint64_t noise[2];
        uint32_t random;
        int line;
        bool square;
    };
    static_assert(std::is_trivially_copyable<Kept>::value && sizeof(Kept) <= sizeof(Carry::bytes),
                  "MONO's state fits a Carry");

    static double kcvFor(float midiNote) {
        return std::min(std::max(static_cast<double>(midiNote), 0.0), 132.0) + kKcvOfNote0;
    }

    // One host sample of the MODULATOR. True when its clock steps the RANDOM sample-and-hold, which the
    // unit's firmware does; the codes here are ours (xorshift32, 0..60).
    bool tickLfo() {
        const bool square = lfo_.tick().square;
        const bool rising = square && !square_;
        square_ = square;
        if (!rising) return false;
        random_ ^= random_ << 13;
        random_ ^= random_ >> 17;
        random_ ^= random_ << 5;
        lines_.random = static_cast<int>(random_ % 61u);
        return true;
    }

    // The voice has no noise gate of its own and its VCA leaks about -115 dBFS at rest, so "silent" is a
    // level: gate off, the ENV down (ENV mode), and the output under -90 dBFS for 0.1 s.
    void sleepWhenQuiet(float peak, int frames) {
        const bool resting = !held_ && peak < static_cast<float>(kQuietPeak) &&
                             (controls_.vcaMode == sh101::VcaMode::Gate || voice_.probe().env < kQuietEnv);
        quiet_ = resting ? quiet_ + frames : 0;
        if (quiet_ >= quietSamples_) asleep_ = true;
    }

    double unit(Id id) const { return value_[id] / 255.0; }

    void applyControls() {
        sh101::Controls c;
        // OSC: two hex digits, the saw's slider and the pulse's.
        c.sawLevel = (value_[OSC] >> 4) / 15.0;
        c.pulseLevel = (value_[OSC] & 15) / 15.0;
        // PW: 00..7F the slider with S4 at MANUAL, 80..BF at LFO, C0..FF at ENV.
        const int pw = value_[PW];
        if (pw < 0x80) {
            c.pwmSource = sh101::PwmSource::Manual;
            c.pulseWidth = pw / 127.0;
        } else {
            c.pwmSource = pw < 0xC0 ? sh101::PwmSource::Lfo : sh101::PwmSource::Env;
            c.pulseWidth = (pw & 0x3F) / 63.0;
        }
        // SUB: three bands of 85 steps, one for each position of the sub switch, each the level from 0.
        const int band = std::min(value_[SUB] / 85, 2);
        c.subMode = static_cast<sh101::SubMode>(band);
        c.subLevel = (value_[SUB] - band * 85) / (band < 2 ? 84.0 : 85.0);   // the top band has one more
        c.noiseLevel = unit(NOISE);
        c.vcfFreq = unit(FREQ);
        c.vcfRes = unit(RES);
        c.vcfEnv = unit(ENV);
        c.vcfKybd = unit(KYBD);
        // MOD: 80 none, above it the VCF MOD slider, below it the VCO MOD slider.
        c.vcfMod = std::max(value_[MOD] - 128, 0) / 127.0;
        c.vcoMod = std::max(128 - value_[MOD], 0) / 128.0;
        c.lfoRate = unit(LFORT);
        c.attack = unit(ATTACK);
        c.decay = unit(DECAY);
        c.sustain = unit(SUSTN);
        c.release = unit(RELSE);
        // PORTA: 00 off, else AUTO (it glides between overlapping notes).
        c.portamento = unit(PORTA);
        c.portaMode = value_[PORTA] == 0 ? sh101::PortaMode::Off : sh101::PortaMode::Auto;
        // SW: the high digit the LFO wave, the low digit the ENV trigger (+3: the VCA on GATE).
        c.lfoWave = static_cast<sh101::LfoWave>(std::min(value_[SW] >> 4, 3));
        const int low = std::min(value_[SW] & 15, 5);
        c.trigger = static_cast<sh101::Trigger>(low % 3);
        c.vcaMode = low < 3 ? sh101::VcaMode::Env : sh101::VcaMode::Gate;
        c.volume = 1.0;

        controls_ = c;
        voice_.setControls(c);
        lfo_.setRate(c.lfoRate);
        lfo_.setWave(c.lfoWave);
        dirty_ = false;
    }

    sh101::Voice voice_;
    sh101::Lfo lfo_;
    sh101::Controls controls_;
    sh101::CpuLines lines_;
    uint8_t value_[COUNT] = {};
    double rate_ = 48000.0;
    uint32_t random_ = 1;
    uint64_t noise_[2] = {};
    bool hasNoise_ = false;
    float gain_ = 0.0f, target_ = 0.0f, gainStep_ = 1.0f;
    int gap_ = 0, clkRst_ = 0, quiet_ = 0;
    int gapSamples_ = 1, clkRstSamples_ = 1, quietSamples_ = 1;
    bool held_ = false, asleep_ = true, fresh_ = true, dirty_ = true, square_ = false;
};

}  // namespace

const Engine& mono_engine() {
    static const Engine e{"MONO", kParams, COUNT, kPresets, static_cast<int>(std::size(kPresets)),
                          []() -> std::unique_ptr<Voice> { return std::make_unique<Mono>(); }};
    return e;
}

}  // namespace synth::va
