// Vibez.cpp - the lopsided throb of a lamp and four photocells, for standalone MPCs.
//
// SPDX-License-Identifier: MIT
//
// The DSP (and the signal-flow picture) lives in src/vibez_engine.h, the parameter list in src/vibez_params.h.
// This file only maps parameters and the MPC's transport to the engine.
//
// Threads: no worker threads, no host calls of our own (the one exception is gc_preset_report.h's short report
// after a preset pick). prepare() / reset() may come from the UI thread, so they only leave a note.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "vibez_engine.h"
#include "vibez_params.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

using namespace vibp;

class Vibez : public mpc::Plugin
{
public:
    Vibez() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        auto knob = [&](const char* id, const char* name, float def, const char* unit = "") {
            addParam(floatParam(id, name, 0.0f, 100.0f, def, unit, 1));
        };
        addParam(floatParam("level", "Level", -24.0f, 12.0f, 0.0f, "", 1));
        // the pedal's face
        knob("speed", "Speed", 55.0f);
        knob("volume", "Volume", 70.0f);
        addParam(choiceParam("mode", "Mode", { "Chorus", "Vibrato" }, 0));
        knob("intensity", "Intensity", 70.0f);
        addParam(boolParam("engage", "Engage", true));
        // our deck
        knob("mix", "Mix", 100.0f);
        knob("throb", "Throb", 50.0f);
        knob("drive", "Drive", 25.0f);
        knob("stereo", "Stereo", 0.0f);
        addParam(floatParam("tone", "Tone", -100.0f, 100.0f, 0.0f, "", 0));
        addParam(boolParam("sync", "Sync", false));
        addParam(choiceParam("division", "Division", std::vector<std::string>(kDivName, kDivName + kNumDivs), 4));
        knob("ramp", "Ramp", 10.0f);
        // BENT: every one is inert while Bend is down
        knob("b_flicker", "Flicker", 0.0f);
        knob("b_sticky", "Sticky Cell", 0.0f);
        knob("b_feed", "Feedback", 0.0f);
        knob("b_mains", "Mains", 0.0f);
        knob("b_audio", "Audio Lamp", 0.0f);
        knob("b_starve", "Starve", 0.0f);
        addParam(choiceParam("b_caps", "Caps", { "STOCK", "TINY", "HUGE" }, 0));
        addParam(boolParam("b_bend", "Bend", false));
        if (numParams() != kNumParams) mpc::log("Vibez: parameter count mismatch");
        addPrograms();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 48000.0, std::memory_order_release);
    }

    void reset() override { resetPending_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        const double newFs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (newFs > 0.0) { engine_.prepare(newFs); resetPending_.store(false); ready_ = true; }
        if (!ready_) { engine_.prepare(ctx.sampleRate); ready_ = true; }
        if (resetPending_.exchange(false, std::memory_order_acq_rel)) engine_.reset();

        vibez::Settings s;
        s.speedHz = speedHz(get(kSpeed));
        s.rampSec = rampSec(get(kRamp));
        s.intensity = get(kIntensity) * 0.01f;
        s.throb = get(kThrob) * 0.01f;
        s.drive = get(kDrive) * 0.01f;
        s.stereo = get(kStereo) * 0.01f;
        s.tone = get(kTone) * 0.01f;
        s.volume = volumeGain(get(kVolume));
        s.level = std::pow(10.0f, get(kLevel) * 0.05f);        // once per block
        s.mix = get(kMix) * 0.01f;
        s.vibrato = getInt(kMode) == 1;
        s.engage = getBool(kEngage);
        s.sync = getBool(kSync);
        const int d = getInt(kDivision);
        s.divQuarters = kDivQuarters[d < 0 ? 0 : (d >= kNumDivs ? kNumDivs - 1 : d)];
        const mpc::Transport& t = ctx.transport;
        if (t.valid && t.tempoValid) s.bpm = t.bpm;
        s.playing = t.valid && t.playing && t.ppqValid;
        s.ppq = t.ppqPos;
        s.bend = getBool(kBend);
        s.flicker = get(kBFlicker) * 0.01f;
        s.sticky = get(kBSticky) * 0.01f;
        s.feed = get(kBFeed) * 0.01f;
        s.mains = get(kBMains) * 0.01f;
        s.audioLamp = get(kBAudio) * 0.01f;
        s.starve = get(kBStarve) * 0.01f;
        s.caps = getInt(kBCaps);

        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        engine_.process(s, inL, inR, outL, outR, ctx.numFrames);
    }

    static float speedHz(float v) { return 0.5f * std::pow(15.2f, v * 0.01f); }          // 0.5 .. 7.6 Hz
    static float rampSec(float v) { return 0.03f + (v * 0.01f) * (v * 0.01f) * 3.5f; }   // treadle inertia
    static float volumeGain(float v) { return (v / 70.0f) * (v / 70.0f); }               // 70 = unity

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[32];
        const int iv = (int)std::lround(v);
        switch (index)
        {
            case kLevel: std::snprintf(buf, sizeof buf, "%+.1f dB", (double)v); break;
            case kSpeed: std::snprintf(buf, sizeof buf, "%.2f Hz", (double)speedHz(v)); break;
            case kVolume: case kIntensity: std::snprintf(buf, sizeof buf, "%.1f", (double)v * 0.1); break;
            case kMix: case kThrob: case kDrive: std::snprintf(buf, sizeof buf, "%d %%", iv); break;
            case kStereo: std::snprintf(buf, sizeof buf, "%d deg", (int)std::lround(v * 1.8f)); break;
            case kTone:
                if (iv == 0) { out = "Flat"; return true; }
                std::snprintf(buf, sizeof buf, "%s %d", iv < 0 ? "Dark" : "Bright", iv < 0 ? -iv : iv); break;
            case kRamp: std::snprintf(buf, sizeof buf, "%.2f s", (double)rampSec(v)); break;
            case kBFlicker: case kBSticky: case kBFeed: case kBMains: case kBAudio: case kBStarve:
                if (iv <= 0) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%d %%", iv); break;
            default: return false;
        }
        out = buf;
        return true;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Vibez";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('V', 'i', 'b', 'z');   // == "uid" in plugin.json
        i.version = 1000;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = false;
        i.tailSamples = 0;
        return i;
    }

    void addPrograms()
    {
        std::vector<float> def((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) def[(size_t)i] = param(i).def;
        struct KV { int p; float v; };
        auto prog = [&](const char* name, std::initializer_list<KV> kv) {
            std::vector<float> v = def;
            for (const KV& x : kv) v[(size_t)x.p] = x.v;
            addProgram(name, v);
        };
        prog("Init", {});
        prog("Slow Tide", { { kSpeed, 22 }, { kIntensity, 90 }, { kThrob, 70 } });
        prog("Deep Water", { { kMode, 1 }, { kSpeed, 42 }, { kIntensity, 80 }, { kThrob, 55 }, { kTone, -25 } });
        prog("Smoke Room Keys", { { kSpeed, 48 }, { kIntensity, 55 }, { kDrive, 40 }, { kTone, -15 }, { kStereo, 40 } });
        prog("Spinning Cabinet", { { kSpeed, 92 }, { kIntensity, 60 }, { kThrob, 30 }, { kStereo, 70 }, { kRamp, 50 } });
        prog("Fuzz Front", { { kSpeed, 50 }, { kIntensity, 85 }, { kDrive, 85 }, { kThrob, 65 }, { kTone, -20 } });
        prog("Drum Breathing", { { kSync, 1 }, { kDivision, 2 }, { kIntensity, 85 }, { kThrob, 75 }, { kDrive, 30 } });
        prog("Quarter Throb", { { kSync, 1 }, { kDivision, 4 }, { kIntensity, 95 }, { kThrob, 85 } });
        prog("Dub Triplet Wobble", { { kSync, 1 }, { kDivision, 8 }, { kMode, 1 }, { kIntensity, 60 }, { kTone, -40 }, { kStereo, 50 } });
        prog("Wide Lamp Pad", { { kSpeed, 35 }, { kIntensity, 75 }, { kStereo, 100 }, { kThrob, 35 }, { kTone, 20 }, { kMix, 90 } });
        prog("Seasick Sample", { { kMode, 1 }, { kSpeed, 62 }, { kIntensity, 100 }, { kThrob, 80 }, { kDrive, 15 } });
        prog("Gentle Shimmer", { { kSpeed, 60 }, { kIntensity, 35 }, { kThrob, 20 }, { kTone, 35 }, { kStereo, 60 }, { kMix, 80 } });
        prog("Half Bar Swell", { { kSync, 1 }, { kDivision, 1 }, { kIntensity, 100 }, { kThrob, 45 }, { kStereo, 30 } });
        prog("Bent: Loose Bulb", { { kBend, 1 }, { kBFlicker, 80 }, { kBMains, 25 }, { kSpeed, 45 } });
        prog("Bent: Sticky Cell", { { kBend, 1 }, { kBSticky, 75 }, { kBAudio, 55 }, { kSpeed, 66 }, { kIntensity, 90 } });
        prog("Bent: Howling Box", { { kBend, 1 }, { kBFeed, 80 }, { kSpeed, 30 }, { kIntensity, 95 }, { kBCaps, 1 } });
        prog("Bent: Brownout", { { kBend, 1 }, { kBStarve, 85 }, { kBCaps, 2 }, { kBMains, 40 }, { kDrive, 50 }, { kLevel, -2 } });
    }

    vibez::Engine engine_;
    std::atomic<double> pendingFs_{ 0.0 };
    std::atomic<bool> resetPending_{ false };
    bool ready_ = false;
};

GC_PLUGIN_ENTRY(Vibez)
