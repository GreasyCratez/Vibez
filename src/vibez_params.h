// vibez_params.h - Vibez's parameter list.
//
// SPDX-License-Identifier: MIT
//
// PARAMETER ORDER IS FROZEN once released (saved projects, the skin and Q-Links depend on it). Only ever append.
// Order: 0 = Level (ours, harmless), the face controls in panel order (treadle, VOLUME, CHORUS/VIBRATO, INTENSITY),
// Engage (the POWER switch), then our deck controls, then the eight BENT parameters.

#pragma once

namespace vibp {

enum P
{
    kLevel,                                             // 0: output trim, dB
    kSpeed, kVolume, kMode, kIntensity, kEngage,        // the pedal's face
    kMix, kThrob, kDrive, kStereo, kTone, kSync, kDivision, kRamp,   // our deck
    kBFlicker, kBSticky, kBFeed, kBMains, kBAudio, kBStarve, kBCaps, kBend,   // BENT
    kNumParams
};

constexpr int kNumDivs = 10;
constexpr const char* kDivName[kNumDivs] = { "2/1", "1/1", "1/2", "1/4D", "1/4", "1/4T", "1/8D", "1/8", "1/8T", "1/16" };
constexpr double kDivQuarters[kNumDivs] = { 8.0, 4.0, 2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.25 };

}  // namespace vibp
