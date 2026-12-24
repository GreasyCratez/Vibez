// The real plugin class behind its VST2 face, with a host that answers audioMasterGetTime (the MPC always has a
// tempo): synced settings follow it, the plugin asks nothing else of the host, every program renders sensibly.
#include "../src/Vibez.cpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static VstTimeInfo ti;
static int automates = 0;
static VstIntPtr host(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    if (op == audioMasterAutomate) ++automates;
    if (op == audioMasterGetTime) return reinterpret_cast<VstIntPtr>(&ti);
    return op == 1 ? 2400 : 0;
}

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<float> run(double bpm, int program, double sec, bool sync)
{
    AEffect* e = VSTPluginMain(host);
    e->dispatcher(e, effOpen, 0, 0, nullptr, 0.0f);
    e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, 44100.0f);
    e->dispatcher(e, effSetBlockSize, 0, 128, nullptr, 0.0f);
    e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0.0f);
    e->dispatcher(e, effSetProgram, 0, program, nullptr, 0.0f);
    if (sync) e->setParameter(e, vibp::kSync, 1.0f);
    std::memset(&ti, 0, sizeof ti);
    ti.tempo = bpm; ti.sampleRate = 44100.0;
    ti.flags = kVstTempoValid | kVstPpqPosValid | kVstTransportPlaying;
    const int total = (int)(sec * 44100.0);
    std::vector<float> out((size_t)total), L(128), R(128);
    for (int p = 0; p < total; p += 128)
    {
        const int n = std::min(128, total - p);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double)(p + i) / 44100.0;
            double v = 0;
            for (int h = 1; h <= 12; ++h) v += std::sin(2.0 * 3.141592653589793 * 220.0 * h * t) / h;
            L[(size_t)i] = R[(size_t)i] = (float)(0.2 * v);
        }
        ti.samplePos = p;
        ti.ppqPos = p * bpm / (60.0 * 44100.0);
        float* io[2] = { L.data(), R.data() };
        e->processReplacing(e, io, io, n);
        std::copy(L.begin(), L.begin() + n, out.begin() + p);
    }
    e->dispatcher(e, effClose, 0, 0, nullptr, 0.0f);
    return out;
}

int main()
{
    // synced to 120 BPM at 1/4 the throb repeats every 0.5 s; at 100 BPM every 0.6 s
    for (double bpm : { 120.0, 100.0 })
    {
        const std::vector<float> o = run(bpm, 0, 8.0, true);
        std::vector<double> env;
        for (size_t p = 0; p + 441 <= o.size(); p += 441)
        {
            double s = 0;
            for (size_t i = 0; i < 441; ++i) s += (double)o[p + i] * o[p + i];
            env.push_back(std::sqrt(s / 441));
        }
        double mean = 0;
        for (size_t i = 100; i < env.size(); ++i) mean += env[i];
        mean /= (double)(env.size() - 100);
        int bestLag = 0; double best = -1e9;
        for (int lag = 25; lag < 90; ++lag)
        {
            double c = 0;
            for (size_t i = 100; i + (size_t)lag < env.size(); ++i) c += (env[i] - mean) * (env[i + (size_t)lag] - mean);
            c /= (double)(env.size() - 100 - (size_t)lag);
            if (c > best) { best = c; bestLag = lag; }
        }
        const double period = bestLag * 0.01, want = 60.0 / bpm;
        std::printf("-- synced 1/4 at %.0f BPM through the plugin: throb every %.2f s (want %.2f)\n", bpm, period, want);
        CHECK(std::fabs(period - want) < 0.015, "period %.2f", period);
    }
    AEffect* e = VSTPluginMain(host);
    const int np = e->numPrograms;
    e->dispatcher(e, effClose, 0, 0, nullptr, 0.0f);
    for (int k = 0; k < np; ++k)
    {
        const std::vector<float> o = run(120.0, k, 3.0, false);
        double pk = 0, s = 0; bool finite = true;
        for (float x : o) { finite = finite && std::isfinite(x); pk = std::max(pk, (double)std::fabs(x)); s += (double)x * x; }
        const double r = std::sqrt(s / (double)o.size());
        CHECK(finite && pk < 0.99 && r > 0.02, "program %d: peak %.3f rms %.3f", k, pk, r);
    }
    std::printf("-- %d programs rendered\n", np);
    std::printf(fails ? "host_test: %d FAILURES\n" : "host_test: all passed\n", fails);
    return fails ? 1 : 0;
}
