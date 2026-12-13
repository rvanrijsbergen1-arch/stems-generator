#pragma once
// Audio analysis for one track: level, activity, spectrum, onsets, stereo, chroma.
// Everything here is deterministic and cheap enough for 50+ tracks of 5 minutes.
#include "Wav.h"

#include <array>
#include <complex>
#include <string>
#include <vector>

namespace sg
{
/** Bands (fractions of the total energy): 0 sub <60 Hz, 1 low 60-150, 2 low-mid 150-500, 3 mid 500-2k,
    4 high 2k-6k, 5 air >6k. */
constexpr int numBands = 6;

struct Features
{
    double durationSec = 0;
    float peakDb = -200;          // sample peak, dBFS
    int clippedSamples = 0;       // samples at full scale (a fixed-point export that was cut off at 0 dBFS)
    float rmsDb = -200;           // RMS over the active part
    float activeRatio = 0;        // share of the time the track plays (frames within 45 dB of its loudest frame)
    std::array<float, numBands> bands {};
    float centroidHz = 0;         // mean spectral centroid of active frames
    float centroidSpread = 0;     // relative spread of the centroid over time (sweeps, risers)
    float flatness = 0;           // 0 tonal .. 1 noise
    float onsetRate = 0;          // onsets per second of playing time
    float percussive = 0;         // 0 sustained .. 1 short hits
    float width = 0;              // side / mid energy (0 = mono)
    float lrCorrelation = 1;      // 1 = mono
    std::array<float, 12> chroma {};   // pitch-class energy (C .. B), normalised
    float tonalStrength = 0;      // how peaky the chroma is (0 none .. 1 one note)

    // envelopes kept for project-wide estimates (BPM, best excerpt window)
    double onsetHopSec = 0;
    std::vector<float> onsetEnvelope;   // spectral flux, ~10 ms hops
    std::vector<float> coarseRms;       // RMS per 0.5 s
};

Features analyse (const Audio& audio);

/** Mono, 11025 Hz excerpt [startSec, startSec + lengthSec) (zero padded), for comparing tracks with each other. */
std::vector<float> excerpt (const Audio& audio, double startSec, double lengthSec, int targetRate = 11025);

/** In-place radix-2 FFT (size must be a power of two). */
void fftInPlace (std::vector<std::complex<float>>& a, bool inverse = false);

/** Short-time spectra of x (Hann window, size n, hop): frames x (n/2 + 1) bins, row by row. */
std::vector<std::complex<float>> stft (const std::vector<float>& x, size_t n, size_t hop, size_t& frames);

/** Lag (in samples) at which b lines up best with a, searched within +-maxLag; positive = b is late.
    `strength` = normalised correlation at that lag, `atZero` = at lag 0. */
int bestLag (const std::vector<float>& a, const std::vector<float>& b, int maxLag, double& strength, double& atZero);

/** Tempo from summed onset envelopes; 0 when unclear. Searches 120..210 BPM (hard dance), integer when close. */
double estimateBpm (const std::vector<const Features*>& tracks);

/** Key from chroma weighted by loudness, e.g. "F#m" / "A"; empty when unclear. */
std::string estimateKey (const std::vector<const Features*>& tracks);

/** BPM / key written in a name ("Track 150 BPM F#m", "my_tune_150bpm_Am"); 0 / empty when none. */
double bpmFromName (const std::string& name);
std::string keyFromName (const std::string& name);

float toDb (double linear);
} // namespace sg
