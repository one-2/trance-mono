// Mz101 - Created by Simon Moscrop
// Free software under the GNU AGPL v3; see LICENSE.
//
// Changed for trance-mono and TranceTracker, 2026-12-29 (AGPL-3.0 section 5a, see ../README.md): the CPU board (key queue,
// arpeggiator, sequencer, host clock, MODULATOR sync) is removed; the gate and the pitch are driven
// directly, with a fractional pitch; reset(), idle(), envelope() and the carried state are added.
// The sound arithmetic in tick() and render() is upstream's.

#include "Engine.h"

#include <algorithm>

namespace sh101
{

namespace
{
    constexpr float middleC = 261.6255653f;

    float panel(float v) { return clamp(v * 0.1f, 0.0f, 1.0f); }   // 0..10 -> 0..1

    // An audio-taper ("A") pot used as a variable resistor: 10% of its resistance at half
    // travel, the rest packed into the top half.
    float audioTaper(float x)
    {
        constexpr float k = 4.4f;   // exp(k/2) - 1 = 10% of exp(k) - 1
        return (std::exp(k * x) - 1.0f) / (std::exp(k) - 1.0f);
    }

    // An RC time set by an audio-taper pot in series with a fixed resistor: the fixed part
    // sets the shortest time, pot plus fixed the longest.
    float taperedTime(float x, float shortest, float longest)
    {
        return shortest + (longest - shortest) * audioTaper(x);
    }
}

void Engine::prepare(double hostSampleRate)
{
    hostRate = (float) hostSampleRate;
    factor = hostRate <= 50000.0f ? 4 : (hostRate <= 100000.0f ? 2 : 1);
    rateInt = hostRate * (float) factor;

    decimator.prepare(factor, hostRate);
    env.setSampleRate(rateInt);
    lfo.setSampleRate(rateInt);

    smoothCoef = onePoleCoef(0.004f, rateInt);    // a slider cannot move faster than a hand
    gateCoef   = onePoleCoef(0.0005f, rateInt);   // the VCA's control input, in GATE mode
    driftCoef  = onePoleCoef(1.5f, rateInt);
    jitterCoef = onePoleCoef(1.0f / (2.0f * (float) pi * 25.0f), rateInt);
    sagCoef    = onePoleCoef(0.04f, rateInt);     // the load's own recovery
    regulatorCoef = onePoleCoef(0.25f, rateInt);  // the regulator catching up
    volumeCoef = onePoleCoef(0.01f, hostRate);

    // full-wave rectified 50 Hz mains, what is left of it after the regulators
    rippleInc = 100.0f / rateInt;

    // the mixer's coupling capacitor into the filter, and the output's
    mixCoef = 1.0f - (float) (2.0 * pi * 5.0 / rateInt);
    dcCoef  = 1.0f - (float) (2.0 * pi * 8.0 / hostRate);

    maxFc = std::min(0.35f * rateInt, 40000.0f);

    reset();
}

// Every state of the voice. No allocation: the audio thread calls it.
void Engine::reset()
{
    vco.reset();
    vcf.reset();
    env.reset();
    lfo.reset();
    decimator.clear();
    rng = Random();

    mixX1 = mixY1 = dcX1 = dcY1 = 0;
    gateLevel = sag = regulated = jitter = 0;
    drift = driftTarget = 0;
    driftCountdown = 0;
    ripplePhase = 0;
    keyCv = keyTarget = 0;
    volume = 0;
    gate = false;
    glide = false;
    clockWasHigh = false;
    primed = false;   // the next setSettings() jumps to its values
}

void Engine::setSettings(const Settings& s)
{
    settings = s;
    updateTargets();
}

void Engine::updateTargets()
{
    const auto& s = settings;

    // VCF: 10 Hz to 20 kHz across the slider (spec)
    tgt.cutoffLog  = std::log2(10.0f) + panel(s.cutoff) * std::log2(2000.0f);
    tgt.k          = 4.4f * panel(s.res);           // self-oscillation from about 9
    tgt.envOct     = 10.0f * panel(s.vcfEnv);
    tgt.vcfModOct  = 3.0f * panel(s.vcfMod);
    tgt.kybd       = panel(s.vcfKybd);              // spec: 0 - 100%

    // VCO and mixer
    tgt.pw    = panel(s.pw);
    tgt.pulse = panel(s.pulse);
    tgt.saw   = panel(s.saw);
    tgt.sub   = panel(s.sub);
    tgt.noise = panel(s.noise) * 0.7f;

    // modulation depths - squared, as a linear pot into a depth that is only useful at the
    // bottom of its range wants spreading out there
    const float vm = panel(s.vcoMod), md = panel(s.modDepth);
    tgt.vcoModOct   = vm * vm;                      // up to an octave either side
    tgt.modDepthOct = md * md * 0.5f;
    tgt.bendOct     = panel(s.bendVco);             // up to an octave
    tgt.bendVcfOct  = 4.0f * panel(s.bendVcf);

    const float v = panel(s.volume);
    tgt.volume = 1.4f * v * v;

    // Spec: attack 1.5 ms - 4 s, decay and release 2 ms - 10 s. The time sliders are taken
    // to be the 1M audio-taper parts in the parts list, as variable resistors - so most of
    // the range is in the top half of the travel, as on the hardware.
    env.set(taperedTime(panel(s.attack), 0.0015f, 4.0f),
            taperedTime(panel(s.decay), 0.002f, 10.0f),
            panel(s.sustain),
            taperedTime(panel(s.release), 0.002f, 10.0f));

    // spec: 0.1 - 30 Hz
    lfoInc = expLaw(panel(s.lfoRate), 0.1f, 30.0f) / rateInt;

    // Spec: 0 - 5 s, on a 2M audio-taper pot (the bender board's PORTAMENTO TIME). The RC
    // takes about three time constants to arrive.
    const float tau = taperedTime(panel(s.portaTime), 0.0f, 5.0f) / 3.0f;
    portaCoef = tau < 0.0005f ? 1.0f : onePoleCoef(tau, rateInt);

    range        = s.range;
    transposeOct = (float) (s.transpose - Transpose::Mid);
    tuneOct      = s.tune / 1200.0f;

    if (! primed)
    {
        cur = tgt;
        volume = tgt.volume;
        primed = true;
    }
}

//------------------------------------------------------------------------------ keyboard

// Upstream's keyDown() and playKey() for one voice. `legato`: the envelope goes on.
void Engine::noteOn(float pitchOctaves, bool legato)
{
    keyTarget = pitchOctaves;
    glide = settings.portaMode == Porta::On
         || (settings.portaMode == Porta::Auto && legato);
    if (! glide) keyCv = keyTarget;

    // the CPU resets the clock on every key with the envelope on LFO trigger
    if (! legato && settings.envTrig == EnvTrig::Lfo)
    {
        lfo.restart();
        clockWasHigh = false;
    }

    if (! gate || ! legato) triggerEnvelope();
    gate = true;
}

void Engine::noteOff()
{
    gate = false;
    env.release();
}

void Engine::triggerEnvelope()
{
    env.trigger();

    // The envelope's capacitor charging, and the VCA opening, draw a gulp of current: the
    // rail dips for a few tens of milliseconds, and pitch and cutoff dip with it.
    sag += 1.0f;
}

//------------------------------------------------------------------------------ audio

// The modulator, and the RANDOM data the CPU writes each time it sees the clock go high.
Lfo::Tick Engine::tickLfo()
{
    const Lfo::Tick lt = lfo.process(lfoInc, settings.lfoWave, rng);
    const bool high = lfo.clockHigh();
    if (high && ! clockWasHigh) lfo.setRandom(rng.bipolar());
    clockWasHigh = high;
    return lt;
}

// A voice that does not sound: the modulator alone runs on.
void Engine::idle(int numSamples)
{
    for (int i = 0; i < numSamples * factor; ++i) tickLfo();
}

float Engine::tick()
{
    // The envelope's LFO trigger is wired from the modulator through the trigger
    // generator, not through the CPU, so it is on time.
    const Lfo::Tick lt = tickLfo();
    if (settings.envTrig == EnvTrig::Lfo && gate && lt.cycleStart)
        triggerEnvelope();

    // portamento: an RC on the keyboard CV - fast at first, slowing as it arrives
    if (glide) keyCv += (keyTarget - keyCv) * portaCoef;
    else       keyCv = keyTarget;

    auto smooth = [this] (float& v, float t) { v += (t - v) * smoothCoef; };
    smooth(cur.cutoffLog, tgt.cutoffLog);
    smooth(cur.k, tgt.k);
    smooth(cur.pw, tgt.pw);
    smooth(cur.pulse, tgt.pulse);
    smooth(cur.saw, tgt.saw);
    smooth(cur.sub, tgt.sub);
    smooth(cur.noise, tgt.noise);

    const float e = env.process();
    gateLevel += ((gate ? 1.0f : 0.0f) - gateLevel) * gateCoef;

    //---------------------------------------------------------------- the analog
    // Thermal drift: a couple of cents, wandering over seconds. Enough that two notes are
    // never quite the same; not enough to sound out of tune.
    if (--driftCountdown <= 0)
    {
        driftCountdown = (int) (rateInt * (0.3f + 0.9f * rng.uniform()));
        driftTarget = rng.noise() * 0.0012f;
    }
    drift += (driftTarget - drift) * driftCoef;

    // And faster, much smaller: the expo converter's own noise, a fraction of a cent.
    jitter += (rng.noise() * 0.004f - jitter) * jitterCoef;

    // The rail: sags on envelope triggers and on the oscillator's edges switching, and
    // carries a trace of mains ripple that grows as it sags. The regulator corrects a STEADY
    // load - so `regulated`, a slow copy of the sag, is taken off it: only changes in load
    // move the rail. Without that a high note, all edges, would sit permanently flat.
    sag -= sag * sagCoef;
    regulated += (sag - regulated) * regulatorCoef;
    const float dip = sag - regulated;

    ripplePhase += rippleInc;
    if (ripplePhase >= 1.0f) ripplePhase -= 1.0f;
    const float ripple = std::sin(2.0f * (float) pi * ripplePhase) * (1.0f + std::fabs(dip));
    const float rail = dip + 0.05f * ripple;

    //---------------------------------------------------------------- VCO
    // The RANGE data the CPU writes: 1 V at 16' to 4 V at 2', plus any KEY TRANSPOSE shift,
    // within the D/A converter's 0 - 5 V. 8' (2 V) is the reference.
    const float rangeV = clamp((float) (range + 1) + (float) shift / 12.0f, 0.0f, 5.0f);

    const float keyed = keyCv + transposeOct;
    const float lfoPitch = lt.value * (tgt.vcoModOct + modLever * tgt.modDepthOct);
    const float pitch = keyed + (rangeV - 2.0f) + tuneOct + bend * tgt.bendOct + lfoPitch
                      + drift + jitter - 0.0015f * rail;
    const float dt = std::min(middleC * std::exp2(pitch) / rateInt, 0.45f);

    float pwmAmount = 1.0f;
    if (settings.pwmSource == PwmSource::Lfo)      pwmAmount = 0.5f * (lt.value + 1.0f);
    else if (settings.pwmSource == PwmSource::Env) pwmAmount = e;

    // spec: 50% down to 0% - at the top the pulse vanishes
    const float width = 0.5f * (1.0f - cur.pw * pwmAmount);

    Vco::Levels levels;
    levels.pulse = cur.pulse;
    levels.saw = cur.saw;
    levels.sub = cur.sub;
    levels.subType = settings.subType;

    //---------------------------------------------------------------- MIXER
    const float mixed = vco.process(dt, width, levels) + cur.noise * rng.noise();
    sag += 0.01f * vco.lastEdgeEnergy();

    const float coupled = mixed - mixX1 + mixCoef * mixY1;
    mixX1 = mixed;
    mixY1 = coupled;

    //---------------------------------------------------------------- VCF
    const float fLog = cur.cutoffLog
                     + e * tgt.envOct
                     + lt.value * tgt.vcfModOct
                     + keyed * tgt.kybd
                     + bend * tgt.bendVcfOct
                     - 0.03f * rail;

    const float fc = clamp(std::exp2(fLog), 5.0f, maxFc);
    const float g = std::tan((float) pi * fc / rateInt);

    // A trace of thermal noise at the input, so the filter can start to self-oscillate
    // from silence as the real one does.
    const float filtered = vcf.process(0.5f * coupled + 1.0e-5f * rng.noise(), g, cur.k);

    //---------------------------------------------------------------- VCA (BA662A)
    const float amp = settings.vcaMode == VcaMode::Gate ? gateLevel : e;
    return softClip(filtered * amp);
}

void Engine::render(float* out, int numSamples)
{
    for (int i = 0; i < numSamples; ++i)
    {
        for (int r = 0; r < factor; ++r)
            decimator.push(tick());

        const float y = decimator.output();

        const float hp = y - dcX1 + dcCoef * dcY1;
        dcX1 = y;
        dcY1 = hp;

        volume += (tgt.volume - volume) * volumeCoef;
        out[i] = hp * volume;
    }
}

} // namespace sh101
