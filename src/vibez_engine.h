// vibez_engine.h - the Vibez DSP: a lamp, four photocells and four staggered phase stages.
//
// SPDX-License-Identifier: MIT
//
// SIGNAL FLOW
//   in -> preamp (soft, asymmetric, antiderivative anti-aliased) -> stage 1 -> 2 -> 3 -> 4 -> CHORUS: (pre + wet) / 2
//                                                                                          VIBRATO: wet
//      -> Tone tilt -> VOLUME and Level -> Mix against the untouched input -> Engage crossfade (off = the input, bit exact)
//   LFO -> lamp drive (bias + intensity * sine) -> filament temperature (thermal lag) -> light (steep in temperature)
//       -> four photocells (fast to light, slow to dark) -> resistance (power law of light) -> each stage's frequency
//
// The phase stage is the discrete phase splitter as analysed in Darabundit, Wedelich and Bischoff, DAFx-19
// (digital grey-box model): unequal collector / emitter gains (alpha, beta) and a 1 uF emitter
// capacitor in series with the photocell turn the ideal all-pass into
//       H(s) = (alpha + beta) * ke * w0 / (s + w0)  -  beta          ke = Cdc / (Cdc + Cp)
//       w0   = (Cdc + Cp) / (Cp * Cdc * (R_ldr + 4.7k))
// which is one one-pole low-pass per stage (trapezoidal, prewarped, coefficient ramped every sample: nothing steps).
// Cp, alpha, beta and the cell resistance limits are the paper's measured values for one original unit.
// The lamp and cell time constants are our own model (docs/DESIGN.md).
//
// Realtime: no allocation anywhere; transcendentals only at control rate (every 16 samples).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vibez {

constexpr int kCtrl = 16;
constexpr int kStages = 4;
constexpr double kPi = 3.141592653589793;

constexpr double kCp[kStages]    = { 15e-9, 220e-9, 470e-12, 4.7e-9 };
constexpr double kAlpha[kStages] = { 1.01, 0.98, 0.97, 0.95 };
constexpr double kBeta[kStages]  = { 1.11, 1.09, 1.10, 1.09 };
constexpr double kRmin[kStages]  = { 12.7e3, 6.86e3, 7.69e3, 6.22e3 };
constexpr double kRmax[kStages]  = { 2.79e6, 2.59e6, 3.32e6, 4.16e6 };
constexpr double kCdc = 1e-6, kSeries = 4.7e3;
// each cell sits somewhere else round the bulb: its own light and speed (our reading)
constexpr double kCellGain[kStages]  = { 1.00, 0.94, 0.97, 0.90 };
constexpr double kCellSpeed[kStages] = { 1.00, 1.12, 0.90, 1.06 };
// lamp and photocell time constants, seconds (our model)
constexpr double kLampHeat = 0.016, kLampCool = 0.026, kCellOn = 0.007, kCellOff = 0.045;
constexpr double kLightPow = 3.0, kCellGamma = 0.85;

struct Settings
{
    float speedHz = 2.3f;      // free LFO speed (the treadle)
    float rampSec = 0.05f;     // treadle inertia
    float intensity = 0.7f;    // 0..1
    float throb = 0.5f;        // 0..1: lamp bias, how lopsided
    float drive = 0.25f;       // 0..1
    float stereo = 0.0f;       // 0..1 -> the second lamp 0..180 degrees behind
    float tone = 0.0f;         // -1..1
    float volume = 1.0f;       // gain
    float level = 1.0f;        // gain
    float mix = 1.0f;          // 0..1
    bool vibrato = false;
    bool engage = true;
    bool sync = false;
    double divQuarters = 1.0;
    double bpm = 120.0;
    bool playing = false;
    double ppq = 0.0;          // song position at the first sample of the block
    // BENT (all inert unless bend)
    bool bend = false;
    float flicker = 0, sticky = 0, feed = 0, mains = 0, audioLamp = 0, starve = 0;
    int caps = 0;              // 0 stock, 1 tiny, 2 huge
};

// the drive voltage on the bulb, the filament and the four cells for one side
struct Lamp
{
    double temp = 0.3;
    double cell[kStages] = { 0.05, 0.05, 0.05, 0.05 };
    double freq[kStages] = { 100, 100, 100, 100 };   // stage frequencies, Hz
    double light = 0.05;
};

inline double lampBias(double throb) { return 0.80 - 0.34 * throb; }
inline double lampSwing(double intensity) { return 0.56 * intensity; }

class Engine
{
public:
    void prepare(double sampleRate)
    {
        fs_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const double dt = kCtrl / fs_;
        heat_ = 1.0 - std::exp(-dt / kLampHeat);
        cool_ = 1.0 - std::exp(-dt / kLampCool);
        for (int n = 0; n < kStages; ++n)
        {
            on_[n] = 1.0 - std::exp(-dt / (kCellOn * kCellSpeed[n]));
            off_[n] = 1.0 - std::exp(-dt / (kCellOff * kCellSpeed[n]));
        }
        dcR_ = (float)std::exp(-2.0 * kPi * 8.0 / fs_);
        tiltA_ = (float)(1.0 - std::exp(-2.0 * kPi * 900.0 / fs_));
        smooth_ = (float)(1.0 - std::exp(-kCtrl / (0.012 * fs_)));
        engStep_ = (float)(1.0 / (0.008 * fs_));
        reset();
    }

    void reset()
    {
        for (auto& l : lamp_) l = Lamp{};
        for (auto& ch : ch_) ch = Chan{};
        phase_ = 0.0; logHz_ = 0.0; haveHz_ = false; mainsPh_ = 0.0; env_ = 0.0;
        count_ = 0; first_ = true; rng_ = 0x1234567u; flick_ = 0.0; flickTarget_ = 0.0; flickLeft_ = 0;
        engGain_ = -1.0f;
    }

    // inL / inR and outL / outR may be the same buffers
    void process(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        if (engGain_ < 0.0f) engGain_ = s.engage ? 1.0f : 0.0f;
        int done = 0;
        while (done < n)
        {
            if (count_ <= 0)
            {
                control(s, done);
                count_ = kCtrl;
            }
            const int m = std::min(count_, n - done);
            run(s, inL + done, inR + done, outL + done, outR + done, m);
            count_ -= m;
            done += m;
        }
    }

    // ----- for the tests -----------------------------------------------------------------------------------------
    double stageHz(int side, int stage) const { return lamp_[side].freq[stage]; }
    double lampLight(int side) const { return lamp_[side].light; }
    double cellResistance(int side, int stage) const { return resistance(stage, lamp_[side].cell[stage]); }
    double lfoHz() const { return curHz_; }
    double lfoPhase() const { return phase_; }
    void freeze(bool f) { frozen_ = f; }

private:
    struct Chan
    {
        float z[kStages] = {};           // the stage low-passes' states
        float G[kStages] = {}, dG[kStages] = {};
        float u1 = 0.0f, f1 = 1.0f;      // the preamp's anti-derivative memory
        float dcx = 0.0f, dcy = 0.0f;
        float tilt = 0.0f;
        float fbz = 0.0f;                // BENT feedback
    };

    static double resistance(int n, double c)
    {
        const double x = std::min(1.0, std::max(0.0, c));
        return 1.0 / (1.0 / kRmax[n] + std::pow(x, kCellGamma) / kRmin[n]);
    }

    float rnd()
    {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return (float)(rng_ >> 8) * (1.0f / 16777216.0f);
    }

    void control(const Settings& s, int offset)
    {
        const double dt = kCtrl / fs_;
        // ---- the LFO -------------------------------------------------------------------------------------------
        const double target = std::log(std::max(0.05, (double)s.speedHz));
        if (!haveHz_) { logHz_ = target; haveHz_ = true; }
        const double k = 1.0 - std::exp(-dt / std::max(0.02, (double)s.rampSec));
        logHz_ += (target - logHz_) * k;
        curHz_ = std::exp(logHz_);
        if (s.sync)
        {
            const double bpm = s.bpm > 20.0 && s.bpm < 999.0 ? s.bpm : 120.0;
            curHz_ = bpm / 60.0 / s.divQuarters;
            if (s.playing)
            {
                const double q = (s.ppq + offset * bpm / (60.0 * fs_)) / s.divQuarters;
                phase_ = q - std::floor(q);                // locked to the song position (the lamp rounds any jump)
            }
            else phase_ += curHz_ * dt;
        }
        else phase_ += curHz_ * dt;
        phase_ -= std::floor(phase_);

        // ---- BENT sources ----------------------------------------------------------------------------------------
        const bool bent = s.bend;
        if (bent && s.flicker > 0.0f)
        {
            if (--flickLeft_ <= 0) { flickTarget_ = rnd() < 0.55f ? rnd() : 0.0; flickLeft_ = 30 + (int)(rnd() * 220.0f); }
            flick_ += (flickTarget_ - flick_) * 0.5;
        }
        else flick_ = 0.0;
        double hum = 0.0;
        if (bent && s.mains > 0.0f)
        {
            mainsPh_ += 100.0 * dt; mainsPh_ -= std::floor(mainsPh_);
            hum = std::sin(2.0 * kPi * mainsPh_) * s.mains;
        }

        // ---- lamp and cells ----------------------------------------------------------------------------------------
        const bool two = s.stereo > 0.0005f;
        const double bias = lampBias(s.throb), swing = lampSwing(s.intensity);
        for (int side = 0; side < (two ? 2 : 1); ++side)
        {
            Lamp& l = lamp_[side];
            if (!frozen_)
            {
                double v = bias + swing * std::sin(2.0 * kPi * (phase_ - (side ? 0.5 * s.stereo : 0.0)));
                if (bent)
                {
                    v += 1.2 * s.audioLamp * env_;
                    v *= (1.0 - 0.85 * s.flicker * flick_) * (1.0 - 0.30 * s.starve);
                }
                v = std::max(0.0, v);
                const double p = v * v;                                   // power into the filament
                l.temp += (p - l.temp) * (p > l.temp ? heat_ : cool_);
                // light rises much faster than temperature; 1.0 = the brightest the stock lamp gets at full Intensity
                double light = std::pow(std::max(0.0, l.temp) / 1.45, kLightPow);
                if (bent) light *= std::max(0.0, 1.0 + 0.8 * hum);
                l.light = std::min(1.5, light);
                for (int i = 0; i < kStages; ++i)
                {
                    const double want = l.light * kCellGain[i];
                    double up = on_[i], dn = off_[i];
                    if (bent && i == 1 && s.sticky > 0.0f) { up /= 1.0 + 12.0 * s.sticky; dn /= 1.0 + 30.0 * s.sticky; }
                    l.cell[i] += (want - l.cell[i]) * (want > l.cell[i] ? up : dn);
                }
            }
            for (int i = 0; i < kStages; ++i)
            {
                double cp = kCp[i];
                if (bent && s.caps == 1) cp *= 0.12;
                if (bent && s.caps == 2) cp *= 8.0;
                const double r = resistance(i, l.cell[i]) + kSeries;
                l.freq[i] = (kCdc + cp) / (cp * kCdc * r) / (2.0 * kPi);
                const double f = std::min(0.45 * fs_, l.freq[i]);
                const double g = std::tan(kPi * f / fs_);
                const float G = (float)(g / (1.0 + g));
                Chan& c = ch_[side];
                if (first_) c.G[i] = G;
                c.dG[i] = (G - c.G[i]) / (float)kCtrl;
                ke_[i] = (float)((kAlpha[i] + kBeta[i]) * kCdc / (kCdc + cp));
            }
        }
        if (!two)                                              // one lamp: the right channel follows the left exactly
        {
            lamp_[1] = lamp_[0];
            for (int i = 0; i < kStages; ++i)
            {
                if (first_) ch_[1].G[i] = ch_[0].G[i];
                ch_[1].dG[i] = (ch_[0].G[i] + ch_[0].dG[i] * kCtrl - ch_[1].G[i]) / (float)kCtrl;
            }
        }

        // ---- smoothed controls ------------------------------------------------------------------------------------
        const float drive = std::max(0.0f, std::min(1.0f, s.drive));
        const float gain = 0.36f + 5.1f * drive * drive;
        const float tg[kNumSm] = { gain, 0.15f + (bent ? 1.1f * s.starve : 0.0f), s.vibrato ? 0.0f : 0.5f,
                                   s.tone, s.volume * s.level, s.mix, bent ? 0.55f * s.feed : 0.0f };
        for (int i = 0; i < kNumSm; ++i)
        {
            const float prev = first_ ? tg[i] : smEnd_[i];
            smEnd_[i] = first_ ? tg[i] : prev + (tg[i] - prev) * smooth_;
            if (!first_ && std::fabs(smEnd_[i] - tg[i]) < 1e-6f) smEnd_[i] = tg[i];
            sm_[i] = prev;
            dsm_[i] = (smEnd_[i] - prev) / (float)kCtrl;
        }
        first_ = false;
    }

    enum { kGain, kBiasSm, kDry, kTone, kOut, kMixSm, kFeed, kNumSm };

    // x -> soft asymmetric stage, unity gain for small signals
    static float shape(float u) { return u / std::sqrt(1.0f + u * u); }

    void run(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const bool bent = s.bend;
        const float engTarget = s.engage ? 1.0f : 0.0f;
        for (int j = 0; j < n; ++j)
        {
            float v[kNumSm];
            for (int i = 0; i < kNumSm; ++i) { v[i] = sm_[i]; sm_[i] += dsm_[i]; }
            if (engGain_ < engTarget) engGain_ = std::min(engTarget, engGain_ + engStep_);
            else if (engGain_ > engTarget) engGain_ = std::max(engTarget, engGain_ - engStep_);
            const float in[2] = { inL[j], inR[j] };
            float out[2];
            const float b = v[kBiasSm];
            const float root = std::sqrt(1.0f + b * b);
            const float sb = b / root;
            const float unity = 1.0f / (v[kGain] / (root * root * root));     // 1 / (g * s'(b))
            // drive adds level as well as dirt: a gentle make-up keeps it steady
            const float make = 1.0f + 0.11f * v[kGain] * v[kGain] / (1.0f + 0.06f * v[kGain] * v[kGain]);
            for (int c = 0; c < 2; ++c)
            {
                Chan& st = ch_[c];
                float x = in[c];
                if (!(x > -32.0f && x < 32.0f)) x = 0.0f;                     // NaN / runaway guard
                // preamp: first-order antiderivative anti-aliasing of u/sqrt(1+u^2), F = sqrt(1+u^2)
                const float u = x * v[kGain] + b;
                const float f = std::sqrt(1.0f + u * u);
                const float y = (u + st.u1) / (f + st.f1) - sb;
                st.u1 = u; st.f1 = f;
                const float raw = y * unity;
                st.dcy = raw - st.dcx + dcR_ * st.dcy;
                st.dcx = raw;
                const float pre = st.dcy * make;
                float w = pre + st.fbz * v[kFeed];
                for (int i = 0; i < kStages; ++i)
                {
                    st.G[i] += st.dG[i];
                    const float t = (w - st.z[i]) * st.G[i];
                    const float lp = t + st.z[i];
                    st.z[i] = lp + t;
                    w = ke_[i] * lp - (float)kBeta[i] * w;
                }
                st.fbz = bent ? w / (1.0f + 0.25f * w * w) : 0.0f;
                // CHORUS = dry + wet, VIBRATO = wet alone (dry = 0.5 or 0, glided)
                const float d = v[kDry];
                float fx = w * (0.72f * (1.0f - 2.0f * d) + d * 1.16f) + pre * d * 1.16f;
                // tilt round 900 Hz
                st.tilt += tiltA_ * (fx - st.tilt);
                const float lo = st.tilt, hi = fx - lo;
                const float t = v[kTone];
                fx = lo * (1.0f - 0.45f * t) + hi * (1.0f + (t > 0.0f ? 1.0f * t : 0.55f * t));
                fx *= v[kOut];
                float wetOut = x + (fx - x) * v[kMixSm];
                // nothing leaves the pedal above -1 dBFS
                const float a = std::fabs(wetOut);
                if (a > 0.72f) wetOut = std::copysign(0.72f + 0.17f * (a - 0.72f) / (a - 0.72f + 0.17f), wetOut);
                out[c] = engGain_ <= 0.0f ? in[c] : x + (wetOut - x) * engGain_;
            }
            if (bent)
            {
                const float m = 0.5f * (std::fabs(in[0]) + std::fabs(in[1]));
                if (m == m && m < 8.0f) env_ += (m - env_) * (m > env_ ? 0.004 : 0.0004);
            }
            outL[j] = out[0];
            outR[j] = out[1];
        }
    }

    double fs_ = 48000.0, heat_ = 0, cool_ = 0, on_[kStages] = {}, off_[kStages] = {};
    double phase_ = 0.0, logHz_ = 0.0, curHz_ = 1.0, mainsPh_ = 0.0, env_ = 0.0, flick_ = 0.0, flickTarget_ = 0.0;
    int flickLeft_ = 0, count_ = 0;
    bool haveHz_ = false, first_ = true, frozen_ = false;
    uint32_t rng_ = 0x1234567u;
    Lamp lamp_[2];
    Chan ch_[2];
    float ke_[kStages] = { 1, 1, 1, 1 };
    float sm_[kNumSm] = {}, dsm_[kNumSm] = {}, smEnd_[kNumSm] = {};
    float dcR_ = 0.999f, tiltA_ = 0.1f, smooth_ = 0.1f, engStep_ = 0.003f, engGain_ = -1.0f;
};

}  // namespace vibez
