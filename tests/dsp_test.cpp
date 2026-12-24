// DSP measurements for Vibez, with limits. The printed numbers are the ones quoted in docs/DESIGN.md.
#include "vibez_engine.h"

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

using vibez::Engine;
using vibez::Settings;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

constexpr double FS = 44100.0;
constexpr double PI = 3.141592653589793;

static std::unique_ptr<Engine> make()
{
    auto e = std::make_unique<Engine>();
    e->prepare(FS);
    return e;
}

static void render(Engine& e, const Settings& s, const std::vector<float>& L, const std::vector<float>& R,
                   std::vector<float>& oL, std::vector<float>& oR, int block = 128)
{
    oL = L; oR = R;
    for (size_t p = 0; p < L.size(); p += (size_t)block)
    {
        const int n = (int)std::min((size_t)block, L.size() - p);
        Settings t = s;
        t.ppq = s.ppq + (double)p * s.bpm / (60.0 * FS);
        e.process(t, oL.data() + p, oR.data() + p, oL.data() + p, oR.data() + p, n);
    }
}

static std::vector<float> sine(double hz, double amp, double sec)
{
    std::vector<float> v((size_t)(sec * FS));
    for (size_t i = 0; i < v.size(); ++i) v[i] = (float)(amp * std::sin(2.0 * PI * hz * (double)i / FS));
    return v;
}

static std::vector<float> noise(double amp, double sec, unsigned seed = 1)
{
    std::mt19937 g(seed);
    std::uniform_real_distribution<float> u((float)-amp, (float)amp);
    std::vector<float> v((size_t)(sec * FS));
    for (auto& x : v) x = u(g);
    return v;
}

static double rms(const std::vector<float>& v, size_t a = 0)
{
    double s = 0;
    for (size_t i = a; i < v.size(); ++i) s += (double)v[i] * v[i];
    return std::sqrt(s / (double)(v.size() - a));
}

// the continuous-time chorus response |dry + wet| for a set of stage frequencies (the circuit analysis)
static double chorusDb(const double* f0, double f)
{
    std::complex<double> h(1.0, 0.0), s(0.0, 2.0 * PI * f);
    for (int i = 0; i < vibez::kStages; ++i)
    {
        const double ke = vibez::kCdc / (vibez::kCdc + vibez::kCp[i]);
        const double w = 2.0 * PI * f0[i];
        h *= -vibez::kBeta[i] + (vibez::kAlpha[i] + vibez::kBeta[i]) * ke * w / (s + w);
    }
    return 20.0 * std::log10(std::abs(1.0 + h) * 0.5 + 1e-9);
}

// the notches (local minima at least 6 dB below unity-ish) of the chorus response
static std::vector<double> notches(const double* f0)
{
    std::vector<double> out;
    const int N = 600;
    auto at = [](int i) { return 20.0 * std::pow(1000.0, (double)i / (N - 1)); };
    double a = chorusDb(f0, at(0)), b = chorusDb(f0, at(1));
    for (int i = 2; i < N; ++i)
    {
        const double c = chorusDb(f0, at(i));
        if (b < a && b <= c && b < -8.0) out.push_back(at(i - 1));
        a = b; b = c;
    }
    return out;
}

static void sweepRange()
{
    std::printf("-- notch sweep (chorus, throb 50 %%, 2 Hz)\n");
    double prevSpan = 0;
    for (float in : { 0.25f, 0.5f, 1.0f })
    {
        auto e = make();
        Settings s; s.speedHz = 2.0f; s.intensity = in; s.rampSec = 0.02f;
        std::vector<float> z(64, 0.0f);
        double lo[2] = { 1e9, 1e9 }, hi[2] = { 0, 0 }, rLo = 1e12, rHi = 0, rSum = 0;
        int cnt = 0;
        for (int b = 0; b < (int)(4 * FS / 64); ++b)
        {
            e->process(s, z.data(), z.data(), z.data(), z.data(), 64);
            if (b < (int)(1.5 * FS / 64)) continue;
            double f[4];
            for (int i = 0; i < 4; ++i) f[i] = e->stageHz(0, i);
            const double r = e->cellResistance(0, 0);
            rLo = std::min(rLo, r); rHi = std::max(rHi, r); rSum += r; ++cnt;
            auto n = notches(f);
            if (n.empty()) continue;
            lo[1] = std::min(lo[1], n.back()); hi[1] = std::max(hi[1], n.back());          // the main (upper) notch
            if (n.size() > 1) { lo[0] = std::min(lo[0], n.front()); hi[0] = std::max(hi[0], n.front()); }
        }
        std::printf("   intensity %3.0f %%: low notch %3.0f..%3.0f Hz, main notch %4.0f..%5.0f Hz, cell 1 %.0f k..%.0f k (mean %.0f k)\n",
                    in * 100.0, lo[0], hi[0], lo[1], hi[1], rLo / 1e3, rHi / 1e3, rSum / cnt / 1e3);
        const double span = std::log2(hi[1] / lo[1]);
        CHECK(span > prevSpan, "sweep must widen with Intensity (%.2f oct)", span);
        prevSpan = span;
    }
    CHECK(prevSpan > 2.0, "full Intensity sweeps %.2f octaves", prevSpan);
}

static void riseFall()
{
    std::printf("-- rise vs fall of the sweep (stage 1 frequency, 10..90 %% of its log range)\n");
    for (float hz : { 1.0f, 3.0f, 7.0f })
    {
        auto e = make();
        Settings s; s.speedHz = hz; s.intensity = 1.0f; s.rampSec = 0.02f;
        std::vector<float> z(16, 0.0f), tr;
        for (int b = 0; b < (int)(6 * FS / 16); ++b)
        {
            e->process(s, z.data(), z.data(), z.data(), z.data(), 16);
            if (b >= (int)(2 * FS / 16)) tr.push_back((float)std::log(e->stageHz(0, 0)));
        }
        float lo = 1e9f, hi = -1e9f;
        for (float v : tr) { lo = std::min(lo, v); hi = std::max(hi, v); }
        const float t1 = lo + 0.1f * (hi - lo), t9 = lo + 0.9f * (hi - lo);
        double rise = 0, fall = 0; int nr = 0, nf = 0, lastLow = -1, lastHigh = -1, state = 0;
        for (int i = 0; i < (int)tr.size(); ++i)
        {
            if (tr[(size_t)i] <= t1) { if (state == 1 && lastHigh >= 0) { fall += i - lastHigh; ++nf; } state = -1; lastLow = i; }
            else if (tr[(size_t)i] >= t9) { if (state == -1 && lastLow >= 0) { rise += i - lastLow; ++nr; } state = 1; lastHigh = i; }
        }
        const double k = 16.0 / FS * 1000.0;
        rise = rise / std::max(1, nr) * k; fall = fall / std::max(1, nf) * k;
        std::printf("   %.0f Hz: rise %.0f ms, fall %.0f ms (fall/rise %.2f), span %.2f oct\n", hz, rise, fall, fall / rise, (hi - lo) / std::log(2.0f));
        CHECK(nr > 2 && nf > 2 && fall > rise * 1.25, "%.0f Hz: the sweep must rise faster than it falls (%.0f / %.0f ms)", hz, rise, fall);
    }
}

// the discrete stages against the circuit analysis, lamp frozen
static void responseCheck()
{
    auto e = make();
    Settings s; s.intensity = 0.0f; s.drive = 0.0f;
    std::vector<float> z(4096, 0.0f);
    for (int i = 0; i < 40; ++i) e->process(s, z.data(), z.data(), z.data(), z.data(), 4096);
    std::fill(z.begin(), z.end(), 0.0f);
    double f0[4];
    for (int i = 0; i < 4; ++i) f0[i] = e->stageHz(0, i);
    std::printf("-- resting stage frequencies (Intensity 0): %.0f / %.1f / %.0f / %.0f Hz\n", f0[0], f0[1], f0[2], f0[3]);
    double ref = 0, worst = 0;
    for (double f : { 1000.0, 90.0, 200.0, 400.0, 700.0, 2000.0, 3000.0, 5000.0 })
    {
        const auto in = sine(f, 0.01, 1.0);
        std::vector<float> l, r;
        render(*e, s, in, in, l, r);
        const double got = 20.0 * std::log10(rms(l, l.size() / 2) / rms(in, in.size() / 2));
        const double want = chorusDb(f0, f);
        if (ref == 0) ref = got - want;
        if (want > -18.0) worst = std::max(worst, std::fabs(got - want - ref));
    }
    std::printf("   rendered vs circuit analysis: worst %.2f dB (8 tones, notches under -18 dB skipped)\n", worst);
    CHECK(worst < 1.2, "discrete model off by %.2f dB", worst);
}

static double vibratoCents(float intensity, float hz)
{
    auto e = make();
    Settings s; s.speedHz = hz; s.intensity = intensity; s.vibrato = true; s.drive = 0.0f; s.rampSec = 0.02f;
    const auto in = sine(1000.0, 0.1, 5.0);
    std::vector<float> l, r;
    render(*e, s, in, in, l, r);
    double worst = 0, last = -1;
    for (size_t i = (size_t)(2 * FS); i + 1 < l.size(); ++i)
        if (l[i] <= 0.0f && l[i + 1] > 0.0f)
        {
            const double t = (double)i + l[i] / (l[i] - l[i + 1]);
            if (last > 0) worst = std::max(worst, std::fabs(1200.0 * std::log2(FS / (t - last) / 1000.0)));
            last = t;
        }
    return worst;
}

static void vibrato()
{
    std::printf("-- vibrato pitch deviation on 1 kHz (peak)\n");
    for (float hz : { 1.0f, 3.0f, 7.0f })
    {
        const double a = vibratoCents(0.5f, hz), b = vibratoCents(1.0f, hz);
        std::printf("   %.0f Hz: %.0f cents at Intensity 50 %%, %.0f at 100 %%\n", hz, a, b);
        CHECK(b > 8.0 && b < 200.0, "vibrato depth %.0f cents at %.0f Hz", b, hz);
    }
    CHECK(vibratoCents(0.0f, 3.0f) < 1.0, "no vibrato at Intensity 0");
}

static void monoSum()
{
    for (float st : { 0.0f, 0.5f, 1.0f })
    {
        auto e = make();
        Settings s; s.stereo = st; s.speedHz = 2.3f;
        const auto in = noise(0.2, 8.0);
        std::vector<float> l, r, m;
        render(*e, s, in, in, l, r);
        m.resize(l.size());
        double diff = 0;
        for (size_t i = 0; i < l.size(); ++i) { m[i] = 0.5f * (l[i] + r[i]); diff = std::max(diff, (double)std::fabs(l[i] - r[i])); }
        const double loss = 20.0 * std::log10(rms(m, 4000) / std::sqrt(0.5 * (rms(l, 4000) * rms(l, 4000) + rms(r, 4000) * rms(r, 4000))));
        std::printf("-- stereo %3.0f %% (lamp offset %3.0f deg): mono sum %+.2f dB, L-R peak %.3f\n", st * 100.0, st * 180.0, loss, diff);
        CHECK(loss > -3.0, "mono sum loses %.1f dB", loss);
        if (st == 0.0f) CHECK(diff == 0.0, "mono in must stay mono at Stereo 0");
    }
}

static void thd()
{
    for (float dr : { 0.0f, 0.25f, 1.0f })
    {
        auto e = make();
        Settings s; s.intensity = 0.0f; s.drive = dr;
        const double f = 1000.0;
        const auto in = sine(f, 0.25, 6.0);
        std::vector<float> l, r;
        render(*e, s, in, in, l, r);
        const size_t a = (size_t)(5 * FS), n = (size_t)FS;
        double h1 = 0, hs = 0;
        for (int h = 1; h <= 10; ++h)
        {
            std::complex<double> acc = 0;
            for (size_t i = 0; i < n; ++i) acc += (double)l[a + i] * std::exp(std::complex<double>(0, -2.0 * PI * f * h * (double)i / FS));
            const double m = std::abs(acc) * 2.0 / (double)n;
            if (h == 1) h1 = m; else hs += m * m;
        }
        const double t = 100.0 * std::sqrt(hs) / h1;
        std::printf("-- THD at -12 dBFS 1 kHz, Drive %3.0f %%: %.2f %% (fundamental %+.1f dB)\n", dr * 100.0, t, 20.0 * std::log10(h1 / 0.25));
        if (dr == 0.25f) CHECK(t > 0.3 && t < 6.0, "THD %.2f %%", t);
        if (dr == 1.0f) CHECK(t > 8.0, "full Drive should be audibly dirty (%.2f %%)", t);
    }
}

static void safety()
{
    // bypass is the input, bit for bit (after the 8 ms fade)
    {
        auto e = make();
        Settings s; s.engage = false; s.drive = 1.0f; s.level = 2.0f; s.stereo = 1.0f;
        const auto in = noise(0.8, 1.0);
        std::vector<float> l, r;
        render(*e, s, in, in, l, r);
        bool same = true;
        for (size_t i = 0; i < in.size(); ++i) same = same && l[i] == in[i] && r[i] == in[i];
        CHECK(same, "bypass not bit exact");
    }
    // Bend off: the bend knobs change nothing
    {
        auto a = make(), b = make();
        Settings s; s.stereo = 0.4f;
        Settings t = s; t.flicker = t.sticky = t.feed = t.mains = t.audioLamp = t.starve = 1.0f; t.caps = 2;
        const auto in = noise(0.5, 2.0);
        std::vector<float> l1, r1, l2, r2;
        render(*a, s, in, in, l1, r1);
        render(*b, t, in, in, l2, r2);
        CHECK(l1 == l2 && r1 == r2, "Bend off is not bit identical");
    }
    // no clicks: engage, mode, stereo and knobs thrown about while a sine plays
    {
        auto e = make();
        Settings s; s.intensity = 0.8f;
        auto in = sine(220.0, 0.3, 6.0);
        std::vector<float> l = in, r = in;
        std::mt19937 g(7);
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        for (size_t p = 0; p < l.size(); p += 128)
        {
            if (p % (128 * 60) == 0)
            {
                s.engage = u(g) > 0.3f; s.vibrato = u(g) > 0.5f; s.drive = u(g) * 0.5f; s.stereo = u(g); s.intensity = u(g);
                s.tone = u(g) * 2 - 1; s.volume = 0.5f + u(g); s.mix = u(g); s.throb = u(g); s.speedHz = 0.5f + 7 * u(g);
            }
            const int n = (int)std::min<size_t>(128, l.size() - p);
            e->process(s, l.data() + p, r.data() + p, l.data() + p, r.data() + p, n);
        }
        double worst = 0;
        for (size_t i = 2000; i < l.size(); ++i) worst = std::max(worst, (double)std::fabs(l[i] - 2 * l[i - 1] + l[i - 2]));
        const double w = 2 * PI * 220.0 / FS, plain = 0.6 * w * w;
        std::printf("-- switching and knob jumps: largest 2nd difference %.1f x a clean sine's\n", worst / plain);
        CHECK(worst / plain < 12.0, "click: %.1f x", worst / plain);
    }
    // silence in, silence out (no DC, no self noise) and a random stress
    {
        auto e = make();
        Settings s; s.drive = 1.0f;
        std::vector<float> z((size_t)(2 * FS), 0.0f), l, r;
        render(*e, s, z, z, l, r);
        CHECK(rms(l, l.size() / 2) < 1e-5, "idle output %.2e", rms(l, l.size() / 2));
        auto in = sine(100.0, 0.7, 3.0);
        for (float& x : in) x += 0.2f;
        render(*e, s, in, in, l, r);
        double dc = 0;
        for (size_t i = l.size() / 2; i < l.size(); ++i) dc += l[i];
        CHECK(std::fabs(dc / (double)(l.size() / 2)) < 0.003, "DC %.4f", dc / (double)(l.size() / 2));
    }
    {
        std::mt19937 g(11);
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        auto e = make();
        const auto in = noise(0.9, 0.25);
        double peak = 0; bool finite = true;
        for (int k = 0; k < 160; ++k)
        {
            Settings s;
            s.speedHz = 0.5f + 7 * u(g); s.intensity = u(g); s.throb = u(g); s.drive = u(g); s.stereo = u(g); s.tone = 2 * u(g) - 1;
            s.volume = 2 * u(g); s.mix = u(g); s.vibrato = u(g) > 0.5f; s.sync = u(g) > 0.5f; s.playing = u(g) > 0.5f; s.ppq = u(g) * 99;
            s.bend = u(g) > 0.3f; s.flicker = u(g); s.sticky = u(g); s.feed = u(g); s.mains = u(g); s.audioLamp = u(g);
            s.starve = u(g); s.caps = (int)(u(g) * 2.99f);
            std::vector<float> l, r;
            render(*e, s, in, in, l, r, 32 + (int)(u(g) * 480));
            for (float x : l) { finite = finite && std::isfinite(x); peak = std::max(peak, (double)std::fabs(x)); }
        }
        std::printf("-- 40 s of random settings (bent too): peak %.3f\n", peak);
        CHECK(finite && peak <= 1.0, "stress: peak %.3f finite %d", peak, finite ? 1 : 0);
    }
}

static void tempo()
{
    // synced and playing: the LFO phase follows the song position exactly; over 60 s there is no drift
    auto e = make();
    Settings s; s.sync = true; s.divQuarters = 1.0 / 3.0; s.bpm = 93.0; s.playing = true;
    std::vector<float> z(128, 0.0f);
    double worst = 0;
    const int blocks = (int)(60 * FS / 128);
    for (int b = 0; b < blocks; ++b)
    {
        s.ppq = (double)b * 128 * s.bpm / (60.0 * FS);
        e->process(s, z.data(), z.data(), z.data(), z.data(), 128);
        // the phase was set at the last control tick of this block (16 samples before its end)
        const double q = (s.ppq + 112 * s.bpm / (60.0 * FS)) / s.divQuarters;
        double d = e->lfoPhase() - (q - std::floor(q));
        d -= std::floor(d + 0.5);
        worst = std::max(worst, std::fabs(d));
    }
    std::printf("-- tempo lock over 60 s at 93 BPM, 1/8T: worst phase error %.2e cycles, LFO %.4f Hz\n", worst, e->lfoHz());
    CHECK(worst < 1e-6, "sync drifts %.2e", worst);
    // free: the treadle's inertia
    auto f = make();
    Settings t; t.speedHz = 1.0f; t.rampSec = 1.0f;
    f->process(t, z.data(), z.data(), z.data(), z.data(), 128);
    t.speedHz = 6.0f;
    for (int b = 0; b < (int)(1.0 * FS / 128); ++b) f->process(t, z.data(), z.data(), z.data(), z.data(), 128);
    CHECK(f->lfoHz() > 2.0 && f->lfoHz() < 5.0, "ramp: %.2f Hz after one time constant", f->lfoHz());
}

static void cpu()
{
    for (float st : { 0.0f, 1.0f })
    {
        auto e = make();
        Settings s; s.stereo = st; s.drive = 0.7f; s.bend = st > 0; s.flicker = s.mains = s.feed = st;
        const auto in = noise(0.4, 1.0);
        std::vector<float> l, r;
        double best = 1e9;
        for (int k = 0; k < 5; ++k)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 4; ++i) render(*e, s, in, in, l, r);
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 4.0);
        }
        std::printf("-- CPU (%s): %.2f %% of one PC core at %.1f kHz\n", st > 0 ? "two lamps, bent" : "one lamp", best * 100.0, FS / 1000.0);
        CHECK(best < 0.03, "CPU %.2f %%", best * 100.0);
    }
}

int main()
{
    responseCheck();
    sweepRange();
    riseFall();
    vibrato();
    monoSum();
    thd();
    safety();
    tempo();
    cpu();
    std::printf(fails ? "dsp_test: %d FAILURES\n" : "dsp_test: all passed\n", fails);
    return fails ? 1 : 0;
}
