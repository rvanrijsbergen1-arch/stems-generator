// TestProject.h - writes a synthetic, deliberately messy "FL Studio Split mixer tracks" export of a hard dance track:
// 150 BPM, F#m, 32 bars. Used by the tests and for demos.
// Tracks: named ones (Kick, Bass, Clap, Lead, ...), unnamed ones (Insert 7 = hats, Insert 9 = screech),
// a pure bus (Kick Group = Kick + Kick Tail), a mixed bus (Drum Bus = Clap + Perc + Insert 7), a reverb return,
// a silent ghost kick and the Master.
#pragma once
#include "../Source/engine/Wav.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <string>

namespace sg::testproject
{
constexpr int sr = 44100;
constexpr double bpm = 150.0, beat = 60.0 / bpm, bar = 4 * beat;
constexpr int bars = 32;
const size_t total = (size_t) (bars * bar * sr) + sr;   // + 1 s tail
constexpr double pi = 3.14159265358979323846;

inline Audio blank() { Audio a; a.sampleRate = sr; a.left.assign (total, 0); a.right.assign (total, 0); return a; }
inline double hz (int midi) { return 440.0 * std::pow (2.0, (midi - 69) / 12.0); }
inline size_t at (double sec) { return (size_t) (sec * sr); }
inline std::mt19937 rng (7);
inline float noise() { return std::uniform_real_distribution<float> (-1, 1) (rng); }

inline void addMono (Audio& a, size_t i, float v, float pan = 0.0f)
{
    if (i >= total) return;
    a.left[i] += v * (1.0f - std::max (0.0f, pan));
    a.right[i] += v * (1.0f + std::min (0.0f, pan));
}

// chords per bar: F#m D A E (root midi)
const int chordRoot[4] = { 54, 50, 57, 52 };
const bool chordMinor[4] = { true, false, false, false };
const int melody[16] = { 66, 69, 73, 71, 69, 66, 64, 66, 69, 71, 73, 76, 73, 71, 69, 66 };

inline void kick (Audio& a, double t, bool tailOnly)
{
    double ph = 0;
    for (size_t k = 0; k < at (0.38); ++k)
    {
        const double x = (double) k / sr;
        const double f = 55.0 + 3000.0 * std::exp (-x * 60.0);
        ph += 2 * pi * f / sr;
        const double env = std::exp (-x * (tailOnly ? 6.0 : 25.0));
        double v = std::sin (ph) * env;
        if (tailOnly) v = std::tanh (4.0 * v) * 0.5 * (x > 0.03 ? 1.0 : x / 0.03);
        addMono (a, at (t) + k, (float) (v * 0.8));
    }
}
/** latency > 0: the Kick Group has a plugin with that much latency and a low-shelf EQ; FL delays everything else in
    the master to match (plugin delay compensation), but the separately exported tracks are not delayed. */
inline int makeTestProject (const fs::path& dir, bool processed, const std::string& prefix = "Night Rave 150BPM F#m_", int latency = 0)
{
    fs::create_directories (dir);
    rng.seed (7);

    std::map<std::string, Audio> t;
    for (auto n : { "Kick", "Kick Tail", "Bass", "Insert 7", "Clap", "Perc", "Lead", "Insert 9", "Chords", "Pad", "Piano",
                    "Vox", "Riser", "Atmos", "Reverb", "Ghost Kick" })
        t[n] = blank();

    const int dropFrom = 20, buildFrom = 16, breakFrom = 8;
    for (int b = 0; b < bars; ++b)
    {
        const double t0 = b * bar;
        const int c = b % 4;
        for (int q = 0; q < 4; ++q)
        {
            const double tb = t0 + q * beat;
            if (b >= dropFrom)
            {
                kick (t["Kick"], tb, false);
                kick (t["Kick Tail"], tb, true);
                // reverse bass on the offbeat
                for (size_t k = 0; k < at (beat * 0.5); ++k)
                {
                    const double x = (double) k / sr;
                    const double env = std::min (1.0, x / (beat * 0.45));
                    addMono (t["Bass"], at (tb + beat * 0.5) + k, (float) (0.5 * env * std::sin (2 * pi * hz (chordRoot[c] - 24) * x)));
                }
                // hats on the offbeat + 16ths
                for (int s = 0; s < 4; ++s)
                {
                    const double ts = tb + s * beat / 4;
                    const float lvl = s == 2 ? 0.35f : 0.15f;
                    float prev = 0;
                    for (size_t k = 0; k < at (0.04); ++k)
                    {
                        const float n = noise();
                        const float hp = n - prev; prev = n;
                        addMono (t["Insert 7"], at (ts) + k, hp * lvl * (float) std::exp (-(double) k / sr * 90.0), 0.2f);
                    }
                }
                if (q % 2 == 1)
                {
                    // clap: band-passed noise
                    float y1 = 0, y2 = 0;
                    for (size_t k = 0; k < at (0.18); ++k)
                    {
                        const double x = (double) k / sr;
                        const float n = noise();
                        const float w = (float) (2 * pi * 1500.0 / sr);
                        const float y = n * 0.15f + 2 * 0.97f * std::cos (w) * y1 - 0.97f * 0.97f * y2;
                        y2 = y1; y1 = y;
                        addMono (t["Clap"], at (tb) + k, (float) (y * 0.25 * std::exp (-x * 22.0)));
                    }
                }
                // perc: tom-ish hits on the "and" of 2 and 4
                if (q == 1 || q == 3)
                    for (size_t k = 0; k < at (0.12); ++k)
                    {
                        const double x = (double) k / sr;
                        addMono (t["Perc"], at (tb + beat * 0.75) + k, (float) (0.35 * std::sin (2 * pi * (220 + 300 * std::exp (-x * 40)) * x) * std::exp (-x * 30)), -0.3f);
                    }
            }
            if (b >= buildFrom && b < dropFrom)
            {
                const int div = b < buildFrom + 2 ? 2 : 4;
                for (int s = 0; s < div; ++s)
                {
                    float y1 = 0, y2 = 0;
                    for (size_t k = 0; k < at (0.08); ++k)
                    {
                        const float n = noise();
                        const float w = (float) (2 * pi * 1800.0 / sr);
                        const float y = n * 0.15f + 2 * 0.96f * std::cos (w) * y1 - 0.96f * 0.96f * y2;
                        y2 = y1; y1 = y;
                        addMono (t["Clap"], at (tb + s * beat / div) + k, (float) (y * 0.2 * std::exp (-(double) k / sr * 35.0)));
                    }
                }
            }
        }

        // lead melody (drop + last half of the break), supersaw, wide
        if (b >= dropFrom || (b >= breakFrom + 4 && b < buildFrom))
            for (int n = 0; n < 4; ++n)
            {
                const int note = melody[(b * 4 + n) % 16];
                const double ts = t0 + n * beat;
                for (size_t k = 0; k < at (beat * 0.95); ++k)
                {
                    const double x = (double) k / sr;
                    double l = 0, r = 0;
                    for (int v = 0; v < 5; ++v)
                    {
                        const double d = 1.0 + (v - 2) * 0.006;
                        const double ph1 = std::fmod (hz (note) * d * x + v * 0.13, 1.0), ph2 = std::fmod (hz (note) * (2 - d) * x + v * 0.37, 1.0);
                        l += 2 * ph1 - 1; r += 2 * ph2 - 1;
                    }
                    const double env = std::min (1.0, x / 0.005) * (b >= dropFrom ? 1.0 : 0.5);
                    const double g = 0.035 * env;
                    if (at (ts) + k < total) { t["Lead"].left[at (ts) + k] += (float) (l * g); t["Lead"].right[at (ts) + k] += (float) (r * g); }
                }
            }
        // screech (unnamed): FM with pitch bends, drop only, every other bar
        if (b >= dropFrom && b % 2 == 1)
        {
            double ph = 0, mph = 0;
            for (size_t k = 0; k < at (bar * 0.9); ++k)
            {
                const double x = (double) k / sr;
                const double f = hz (78) * std::pow (2.0, (std::sin (2 * pi * 1.5 * x) * 7.0) / 12.0);
                mph += 2 * pi * f * 1.5 / sr;
                ph += 2 * pi * f / sr + 0.004 * 3.0 * std::sin (mph) * (1 + std::sin (2 * pi * 3 * x));
                const double v = std::tanh (9.0 * std::sin (ph + 3.5 * std::sin (mph)));
                addMono (t["Insert 9"], at (t0) + k, (float) (0.18 * v), 0.1f);
            }
        }
        // chords: held saws in the break and the drop
        if (b >= breakFrom && b < buildFrom + 2 || b >= dropFrom)
        {
            const int notes[3] = { chordRoot[c], chordRoot[c] + (chordMinor[c] ? 3 : 4), chordRoot[c] + 7 };
            for (size_t k = 0; k < at (bar * 0.98); ++k)
            {
                const double x = (double) k / sr;
                double l = 0, r = 0;
                for (int n = 0; n < 3; ++n)
                {
                    l += std::sin (2 * pi * hz (notes[n]) * x) + 0.3 * std::sin (4 * pi * hz (notes[n]) * x);
                    r += std::sin (2 * pi * hz (notes[n]) * 1.003 * x) + 0.3 * std::sin (4 * pi * hz (notes[n]) * 1.003 * x);
                }
                const double env = std::min (1.0, x / 0.02) * std::min (1.0, (bar * 0.98 - x) / 0.02);
                if (at (t0) + k < total) { t["Chords"].left[at (t0) + k] += (float) (0.06 * l * env); t["Chords"].right[at (t0) + k] += (float) (0.06 * r * env); }
            }
        }
        // pad: slow, wide, intro + break
        if (b < buildFrom)
        {
            const int notes[3] = { chordRoot[c] - 12, chordRoot[c] - 12 + (chordMinor[c] ? 3 : 4), chordRoot[c] - 5 };
            for (size_t k = 0; k < at (bar); ++k)
            {
                const double x = (double) k / sr;
                double l = 0, r = 0;
                for (int n = 0; n < 3; ++n) { l += std::sin (2 * pi * hz (notes[n]) * x); r += std::sin (2 * pi * hz (notes[n]) * 1.004 * x + 1.0); }
                const double env = 0.5 - 0.5 * std::cos (2 * pi * x / bar);
                if (at (t0) + k < total) { t["Pad"].left[at (t0) + k] += (float) (0.07 * l * env); t["Pad"].right[at (t0) + k] += (float) (0.07 * r * env); }
            }
        }
        // piano: decaying tones, break
        if (b >= breakFrom && b < buildFrom)
            for (int n = 0; n < 4; ++n)
            {
                const int note = melody[(b * 4 + n) % 16] - 12;
                for (size_t k = 0; k < at (beat * 1.5); ++k)
                {
                    const double x = (double) k / sr;
                    const double v = (std::sin (2 * pi * hz (note) * x) + 0.4 * std::sin (4 * pi * hz (note) * x) + 0.2 * std::sin (6 * pi * hz (note) * x)) * std::exp (-x * 4.0) * std::min (1.0, x / 0.002);
                    addMono (t["Piano"], at (t0 + n * beat) + k, (float) (0.22 * v), -0.15f);
                }
            }
        // vocals: a glottal pulse through two formants, phrases in the break and every 4th drop bar
        if ((b >= breakFrom && b < buildFrom && b % 2 == 0) || (b >= dropFrom && b % 4 == 0))
        {
            float a1 = 0, a2 = 0, b1 = 0, b2 = 0;
            for (size_t k = 0; k < at (bar * 0.75); ++k)
            {
                const double x = (double) k / sr;
                const double f0 = hz (61 + (int) (x / beat) % 3 * 2) * (1 + 0.01 * std::sin (2 * pi * 5.5 * x));
                const double ph = std::fmod (f0 * x, 1.0);
                const float src = (float) (ph < 0.4 ? std::sin (pi * ph / 0.4) : 0.0) + 0.02f * noise();
                const double fa = 700 + 200 * std::sin (2 * pi * 0.7 * x), fb = 1700 + 400 * std::sin (2 * pi * 0.5 * x);
                const float wa = (float) (2 * pi * fa / sr), wb = (float) (2 * pi * fb / sr);
                const float ya = src * 0.08f + 2 * 0.985f * std::cos (wa) * a1 - 0.985f * 0.985f * a2; a2 = a1; a1 = ya;
                const float yb = src * 0.06f + 2 * 0.98f * std::cos (wb) * b1 - 0.98f * 0.98f * b2; b2 = b1; b1 = yb;
                const double env = std::min (1.0, x / 0.03) * std::min (1.0, (bar * 0.75 - x) / 0.05);
                addMono (t["Vox"], at (t0) + k, (float) ((ya + yb) * 0.02 * env));
            }
        }
    }
    // riser: noise sweep over the build
    {
        float lp = 0;
        const size_t s0 = at (buildFrom * bar), n = at (4 * bar);
        for (size_t k = 0; k < n; ++k)
        {
            const double x = (double) k / (double) n;
            const float c = (float) (0.02 + 0.6 * x * x);
            lp += c * (noise() - lp);
            t["Riser"].left[s0 + k] += (float) (lp * 0.4 * x);
            t["Riser"].right[s0 + k] += (float) (lp * 0.4 * x * 0.9);
        }
        // and an impact at the drop
        for (size_t k = 0; k < at (1.2); ++k)
        {
            const double x = (double) k / sr;
            addMono (t["Riser"], at (dropFrom * bar) + k, (float) (0.4 * std::sin (2 * pi * (40 + 80 * std::exp (-x * 5)) * x) * std::exp (-x * 3) + 0.15 * noise() * std::exp (-x * 8)));
        }
    }
    // atmos: quiet wide filtered noise all through
    {
        float l = 0, r = 0;
        for (size_t k = 0; k < total - (size_t) sr; ++k)
        {
            l += 0.03f * (noise() - l);
            r += 0.03f * (noise() - r);
            t["Atmos"].left[k] = l * 0.25f;
            t["Atmos"].right[k] = r * 0.25f;
        }
    }
    // reverb return: a few feedback delays fed by lead + chords + piano
    {
        const size_t d[4] = { 1559, 1877, 2251, 2719 };
        std::vector<float> buf[4];
        for (int i = 0; i < 4; ++i) buf[i].assign (d[i], 0.0f);
        size_t pos[4] = {};
        for (size_t k = 0; k < total; ++k)
        {
            const float in = 0.15f * (0.5f * (t["Lead"].left[k] + t["Lead"].right[k]) + 0.5f * (t["Chords"].left[k] + t["Chords"].right[k]) + t["Piano"].left[k]);
            float out[4];
            for (int i = 0; i < 4; ++i) out[i] = buf[i][pos[i]];
            const float sum = out[0] + out[1] + out[2] + out[3];
            for (int i = 0; i < 4; ++i)
            {
                buf[i][pos[i]] = in + 0.7f * (out[i] - 0.5f * sum);   // Householder feedback: stable
                pos[i] = (pos[i] + 1) % d[i];
            }
            t["Reverb"].left[k] = 0.5f * (out[0] + out[2]);
            t["Reverb"].right[k] = 0.5f * (out[1] + out[3]);
        }
    }

    // buses
    Audio kickGroup = blank(), drumBus = blank(), master = blank();
    for (size_t k = 0; k < total; ++k)
    {
        // kick group: both layers + a gentle saturation (bus processing)
        const size_t src = k >= (size_t) latency ? k - (size_t) latency : total;
        const float kl = src < total ? t["Kick"].left[src] + t["Kick Tail"].left[src] : 0.0f;
        kickGroup.left[k] = kickGroup.right[k] = (float) std::tanh (1.2 * kl) / 1.1f;
        drumBus.left[k] = t["Clap"].left[k] + t["Perc"].left[k] + t["Insert 7"].left[k];
        drumBus.right[k] = t["Clap"].right[k] + t["Perc"].right[k] + t["Insert 7"].right[k];
    }
    if (latency > 0)
    {
        // an EQ on the group (one-pole low shelf: more weight below ~200 Hz)
        float lp = 0;
        const float a = 1.0f - std::exp (-2.0f * 3.14159265f * 200.0f / sr);
        for (size_t k = 0; k < total; ++k)
        {
            lp += a * (kickGroup.left[k] - lp);
            kickGroup.left[k] = kickGroup.right[k] = kickGroup.left[k] + 0.5f * lp;
        }
    }
    for (size_t k = 0; k < total; ++k)
    {
        double l = kickGroup.left[k], r = kickGroup.right[k];
        const size_t d = k >= (size_t) latency ? k - (size_t) latency : total;   // compensated: delayed like the group
        if (d < total)
        {
            l += drumBus.left[d]; r += drumBus.right[d];
            for (auto n : { "Bass", "Lead", "Insert 9", "Chords", "Pad", "Piano", "Vox", "Riser", "Atmos", "Reverb" })
            { l += t[n].left[d]; r += t[n].right[d]; }
        }
        if (processed) { l = std::tanh (l * 1.3) / 1.2; r = std::tanh (r * 1.3) / 1.2; }
        master.left[k] = (float) l; master.right[k] = (float) r;
    }
    t["Kick Group"] = kickGroup;
    t["Drum Bus"] = drumBus;
    t["Master"] = master;

    for (auto& [n, a] : t)
    {
        const auto f = dir / fs::u8path (prefix + n + ".wav");
        if (! writeWav (f, a, SampleFormat::Float32)) { std::printf ("write failed: %s\n", f.u8string().c_str()); return 1; }
    }
    std::printf ("%zu tracks written to %s\n", t.size(), dir.u8string().c_str());
    return 0;
}
} // namespace sg::testproject
