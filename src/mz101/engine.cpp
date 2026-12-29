// MONO: a Roland SH-101. The sound engine is Mz101's, in mz101/ (AGPL-3.0: README.md). This file is ours,
// GPL-3.0-or-later: it drives that engine from the tracker in place of the unit's CPU and panel, and maps each
// byte so that it means about what it meant with the former model. Not affiliated with Roland.
#include "../va-voice.h"

#include "sh101/Engine.h"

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

constexpr double kQuietPeak = 3e-5;   // -90 dBFS
constexpr float kQuietEnv = 0.01f;
constexpr double kQuietSeconds = 0.1;
constexpr double kGainSeconds = 0.002;

// The former model's laws, from its component values (README.md, "Mapping"). Mz101's sliders run 0..10.
//
// A 1M audio-taper pot, 15 % at half travel: 0..1 -> 0..1.
float potA(float x) { return (std::pow(32.11f, x) - 1.0f) / 31.11f; }

// The slider that makes Mz101's own time law (`shortest` to `longest`, audio taper) give `seconds`.
float timeSlider(float seconds, float shortest, float longest) {
    const float share = std::max(seconds - shortest, 0.0f) / (longest - shortest);
    return 10.0f * std::log1p(share * (std::exp(4.4f) - 1.0f)) / 4.4f;
}

// The former envelope's RC: 4.7 uF through the pot and `ohms`.
float envRc(float x, float ohms) { return 4.7e-6f * (ohms + 9e5f * potA(x)); }

class Mono final : public Voice {
public:
    void prepare(float sampleRate) override {
        for (int i = 0; i < COUNT; ++i) value_[i] = kParams[i].def;
        engine_.prepare(sampleRate);  // allocates
        quietSamples_ = static_cast<int>(kQuietSeconds * sampleRate);
        gainStep_ = static_cast<float>(1.0 - std::exp(-1.0 / (kGainSeconds * sampleRate)));
        reset();
    }

    void reset() override {
        engine_.reset();
        fresh_ = true;
        asleep_ = true;
        held_ = false;
        quiet_ = 0;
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
        target_ = static_cast<float>(std::min(std::max(velocity, 1), 127)) / 127.0f;
        if (fresh_ || asleep_) gain_ = target_;
        // A second key while one is down starts the envelope again in GATE+TRIG only.
        engine_.noteOn(octaves(midiNote), (legato && !fresh_) || (held_ && trigger_ != sh101::EnvTrig::GateTrig));
        fresh_ = false;
        held_ = true;
        asleep_ = false;
        quiet_ = 0;
    }

    void noteOff() override {
        held_ = false;
        engine_.noteOff();
    }

    void render(float* out, int frames, float midiNote) override {
        if (dirty_) applyControls();
        if (asleep_) {
            engine_.idle(frames);
            std::fill(out, out + frames, 0.0f);
            return;
        }
        engine_.setPitch(octaves(midiNote));
        engine_.render(out, frames);
        float peak = 0.0f;
        for (int i = 0; i < frames; ++i) {
            peak = std::max(peak, std::fabs(out[i]));
            gain_ += (target_ - gain_) * gainStep_;
            out[i] *= gain_;
        }
        const bool resting = !held_ && peak < static_cast<float>(kQuietPeak) &&
                             (vcaGate_ || engine_.envelope() < kQuietEnv);
        quiet_ = resting ? quiet_ + frames : 0;
        if (quiet_ >= quietSamples_) asleep_ = true;
    }

    bool finished() const override { return asleep_; }

    void save(Carry& c) const override {
        const sh101::Engine::State s = engine_.state();
        std::memcpy(c.bytes, &s, sizeof s);
        c.valid = true;
    }

    void load(const Carry& c, bool /*sounding*/) override {
        if (!c.valid) return;
        sh101::Engine::State s;
        std::memcpy(&s, c.bytes, sizeof s);
        engine_.setState(s);
    }

private:
    static_assert(std::is_trivially_copyable<sh101::Engine::State>::value &&
                      sizeof(sh101::Engine::State) <= sizeof(Carry::bytes),
                  "the state fits a Carry");

    static float octaves(float midiNote) { return (std::min(std::max(midiNote, 0.0f), 132.0f) - 60.0f) / 12.0f; }

    float unit(Id id) const { return value_[id] / 255.0f; }

    void applyControls() {
        sh101::Settings s;
        // OSC, SUB, NOISE: the former mixer's currents, against a full saw.
        s.saw = (value_[OSC] >> 4) / 1.5f;
        s.pulse = 0.706f * ((value_[OSC] & 15) / 1.5f);
        const int pw = value_[PW];
        if (pw < 0x80) {
            s.pwmSource = sh101::PwmSource::Manual;
            s.pw = pw / 12.7f;
        } else {
            s.pwmSource = pw < 0xC0 ? sh101::PwmSource::Lfo : sh101::PwmSource::Env;
            s.pw = (pw & 0x3F) / 6.3f;
        }
        const int band = std::min(value_[SUB] / 85, 2);
        s.subType = band;  // OctDown1, OctDown2, Pulse2: the order of the three bands
        s.sub = (band < 2 ? 5.37f : 5.8f) * ((value_[SUB] - band * 85) / (band < 2 ? 84.0f : 85.0f));
        s.noise = 8.77f * unit(NOISE);
        // CUTOFF: the former pot's law, as octaves on Mz101's 10 Hz..20 kHz slider. KYBD: the former keyboard
        // voltage was zero at note 36, Mz101's is zero at note 60, so KYBD also raises the cutoff by up to 2 octaves.
        // The constant term is trimmed by the measured self-oscillation (the computed one was 0.156 octave low).
        const float w = unit(FREQ);
        const float microamps = (14.87f * w - 5.0f) / (0.2f + 0.1f * w * (1.0f - w));
        s.cutoff = 2.529f + 0.14652f * microamps + 1.824f * unit(KYBD);
        s.res = 10.0f * unit(RES);
        const float env = unit(ENV);
        s.vcfEnv = 7.39f * env / (1.0f + env * (1.0f - env));  // octaves
        s.vcfKybd = 10.0f * unit(KYBD);
        // MOD above 80: up to 5.6 octaves before; Mz101 stops at 3 (from about E4 up).
        const float mod = potA(std::max(value_[MOD] - 128, 0) / 127.0f);
        s.vcfMod = 18.6f * mod / (1.0f + mod * (1.0f - mod));
        s.vcoMod = std::max(128 - value_[MOD], 0) / 12.8f;
        // LFO: 0.08 to 36 Hz before; Mz101 has 0.1 to 30 Hz.
        const float a = potA(unit(LFORT));
        const float low = a * 1e5f + 220.0f, high = (1.0f - a) * 1e5f;
        const float hz = 36.4f * (low / 100220.0f) * 1.2e5f / (1.2e5f + low * high / (low + high));
        s.lfoRate = 10.0f * std::log(hz / 0.1f) / std::log(300.0f);
        s.attack = timeSlider(0.855f * envRc(unit(ATTACK), 470.0f), 0.0015f, 4.0f);
        s.decay = timeSlider(2.51f * envRc(unit(DECAY), 350.0f), 0.002f, 10.0f);
        s.sustain = 10.0f * unit(SUSTN);
        s.release = timeSlider(2.51f * envRc(unit(RELSE), 420.0f), 0.002f, 10.0f);
        s.portaTime = timeSlider(2.34f * (0.005f + 0.995f * potA(unit(PORTA))), 0.0f, 5.0f);
        s.portaMode = value_[PORTA] == 0 ? sh101::Porta::Off : sh101::Porta::Auto;
        s.lfoWave = std::min(value_[SW] >> 4, 3);
        const int digit = std::min(value_[SW] & 15, 5);
        s.envTrig = trigger_ = digit % 3;
        vcaGate_ = digit >= 3;
        s.vcaMode = vcaGate_ ? sh101::VcaMode::Gate : sh101::VcaMode::Env;
        s.volume = 9.27f;  // a full saw peaks near -5 dBFS, as with the former model
        engine_.setSettings(s);
        dirty_ = false;
    }

    sh101::Engine engine_;
    uint8_t value_[COUNT] = {};
    float gain_ = 0.0f, target_ = 0.0f, gainStep_ = 1.0f;
    int quiet_ = 0, quietSamples_ = 1;
    int trigger_ = sh101::EnvTrig::GateTrig;
    bool held_ = false, asleep_ = true, fresh_ = true, dirty_ = true, vcaGate_ = false;
};

}  // namespace

const Engine& mono_engine() {
    static const Engine e{"MONO", kParams, COUNT, kPresets, static_cast<int>(std::size(kPresets)),
                          []() -> std::unique_ptr<Voice> { return std::make_unique<Mono>(); }};
    return e;
}

}  // namespace synth::va
