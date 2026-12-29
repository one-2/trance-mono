// Mz101 - Created by Simon Moscrop
// Free software under the GNU AGPL v3; see LICENSE.
//
// Changed for trance-mono and TranceTracker, 2026-12-29 (AGPL-3.0 section 5a, see ../README.md): the CPU board (key queue,
// arpeggiator, sequencer, host clock, MODULATOR sync) is removed; the gate and the pitch are driven
// directly, with a fractional pitch; reset(), idle(), envelope() and the carried state are added.

#pragma once

#include "Decimator.h"
#include "Dsp.h"
#include "Envelope.h"
#include "Lfo.h"
#include "Settings.h"
#include "Vco.h"
#include "Vcf.h"

#include <cstdint>

namespace sh101
{

// One SH-101 voice: modulator, VCO, mixer, VCF, VCA and envelope, oversampled.
class Engine
{
public:
    // What the next note takes over from the last one.
    struct State
    {
        Lfo    lfo;
        Random rng;
        bool   clockWasHigh;
    };

    void prepare(double hostSampleRate);   // allocates
    void reset();
    void setSettings(const Settings& s);

    // `pitchOctaves`: octaves from middle C. `legato`: the envelope goes on.
    void noteOn(float pitchOctaves, bool legato);
    void noteOff();
    void setPitch(float pitchOctaves) { keyTarget = pitchOctaves; }

    void render(float* out, int numSamples);
    void idle(int numSamples);
    float envelope() const { return env.value(); }

    State state() const { return { lfo, rng, clockWasHigh }; }
    void setState(const State& s) { lfo = s.lfo; rng = s.rng; clockWasHigh = s.clockWasHigh; }

private:
    struct Targets
    {
        float cutoffLog = 0, k = 0, pw = 0;
        float pulse = 0, saw = 0, sub = 0, noise = 0;
        float envOct = 0, vcfModOct = 0, kybd = 0;
        float vcoModOct = 0, modDepthOct = 0, bendOct = 0, bendVcfOct = 0;
        float volume = 0;
    };

    void updateTargets();
    void triggerEnvelope();
    Lfo::Tick tickLfo();
    float tick();

    Settings settings;
    Targets tgt, cur;
    bool primed = false;

    float hostRate = 44100, rateInt = 176400;
    int   factor = 4;

    Vco vco;
    Vcf vcf;
    Envelope env;
    Lfo lfo;
    Decimator decimator;
    Random rng;

    bool  clockWasHigh = false;
    bool  gate = false;
    bool  glide = false;
    float keyTarget = 0, keyCv = 0;

    // KEY TRANSPOSE and the bender: the tracker does not drive them, so they stay at rest
    int   shift = 0;
    float bend = 0, modLever = 0;

    // derived per block
    float lfoInc = 0, portaCoef = 1, smoothCoef = 1, gateCoef = 1;
    int   range = Range::Feet8;
    float transposeOct = 0, tuneOct = 0, maxFc = 20000;

    // the analog around the edges
    float gateLevel = 0;
    float drift = 0, driftTarget = 0, driftCoef = 0;
    int   driftCountdown = 0;
    float jitter = 0, jitterCoef = 0;
    float sag = 0, sagCoef = 0, regulated = 0, regulatorCoef = 0;
    float ripplePhase = 0, rippleInc = 0;

    float mixX1 = 0, mixY1 = 0, mixCoef = 0.9995f;
    float dcX1 = 0, dcY1 = 0, dcCoef = 0.999f;
    float volume = 0, volumeCoef = 0.01f;
};

} // namespace sh101
