#include "Analysis.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <complex>
#include <numeric>

namespace sg
{
namespace
{
constexpr double pi = 3.14159265358979323846;

void fft (std::vector<std::complex<float>>& a, bool inverse = false)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = (inverse ? 2.0 : -2.0) * pi / (double) len;
        const std::complex<float> wl ((float) std::cos (ang), (float) std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<float> w (1.0f, 0.0f);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

std::vector<float> hann (size_t n)
{
    std::vector<float> w (n);
    for (size_t i = 0; i < n; ++i) w[i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) n));
    return w;
}

float median (std::vector<float> v)
{
    if (v.empty()) return 0;
    std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
    return v[v.size() / 2];
}

/** Magnitude spectrum of frame [start, start + n) of the mono mid signal. */
void spectrum (const Audio& a, size_t start, const std::vector<float>& win, std::vector<std::complex<float>>& buf, std::vector<float>& mag)
{
    const size_t n = win.size();
    buf.assign (n, {});
    for (size_t i = 0; i < n; ++i)
    {
        const size_t k = start + i;
        if (k < a.frames()) buf[i] = { 0.5f * (a.left[k] + a.right[k]) * win[i], 0.0f };
    }
    fft (buf);
    mag.resize (n / 2 + 1);
    for (size_t i = 0; i <= n / 2; ++i) mag[i] = std::abs (buf[i]);
}

std::vector<double> chromaProfileMajor() { return { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 }; }
std::vector<double> chromaProfileMinor() { return { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 }; }
const char* const pitchNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

double pearson (const double* a, const std::vector<double>& b, int rot)
{
    double ma = 0, mb = 0;
    for (int i = 0; i < 12; ++i) { ma += a[i]; mb += b[(size_t) i]; }
    ma /= 12; mb /= 12;
    double num = 0, da = 0, db = 0;
    for (int i = 0; i < 12; ++i)
    {
        const double x = a[(i + rot) % 12] - ma, y = b[(size_t) i] - mb;
        num += x * y; da += x * x; db += y * y;
    }
    return da > 0 && db > 0 ? num / std::sqrt (da * db) : 0.0;
}

std::string lower (std::string s)
{
    for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
    return s;
}
} // namespace

float toDb (double linear) { return linear > 1e-10 ? (float) (20.0 * std::log10 (linear)) : -200.0f; }

Features analyse (const Audio& a)
{
    Features f;
    const double sr = a.sampleRate > 0 ? a.sampleRate : 44100;
    const size_t total = a.frames();
    f.durationSec = (double) total / sr;
    if (total == 0) return f;

    // ---- sample peak, stereo
    double peak = 0, ll = 0, rr = 0, lr = 0, mid = 0, side = 0;
    for (size_t i = 0; i < total; ++i)
    {
        const double l = a.left[i], r = a.right[i];
        peak = std::max ({ peak, std::abs (l), std::abs (r) });
        ll += l * l; rr += r * r; lr += l * r;
        const double m = 0.5 * (l + r), s = 0.5 * (l - r);
        mid += m * m; side += s * s;
    }
    f.peakDb = toDb (peak);
    for (size_t i = 0; i < total; ++i)
        if (std::abs (a.left[i]) >= 0.99999f || std::abs (a.right[i]) >= 0.99999f) ++f.clippedSamples;
    f.lrCorrelation = ll > 0 && rr > 0 ? (float) (lr / std::sqrt (ll * rr)) : 1.0f;
    f.width = mid > 1e-12 ? (float) std::min (4.0, side / mid) : 0.0f;

    // ---- coarse RMS (0.5 s)
    const size_t coarse = (size_t) std::max (1.0, sr * 0.5);
    for (size_t s = 0; s < total; s += coarse)
    {
        double e = 0;
        const size_t end = std::min (total, s + coarse);
        for (size_t i = s; i < end; ++i) e += 0.5 * ((double) a.left[i] * a.left[i] + (double) a.right[i] * a.right[i]);
        f.coarseRms.push_back ((float) std::sqrt (e / (double) (end - s)));
    }
    if (peak < 1e-5) return f;   // silent (< -100 dBFS): nothing more to learn

    // ---- main STFT (~43 ms window, 50 % hop)
    size_t n = 1;
    while ((double) n < sr * 0.04) n <<= 1;
    const size_t hop = n / 2;
    const auto win = hann (n);
    const double binHz = sr / (double) n;
    const size_t frames = total / hop + 1;

    std::vector<std::complex<float>> buf;
    std::vector<float> mag, prevMag (n / 2 + 1, 0.0f);
    std::vector<float> frameRms (frames, 0), flux (frames, 0), centroid (frames, 0), flat (frames, 1);
    std::vector<std::array<double, numBands>> bandPow (frames);

    auto bandOf = [] (double hz) { return hz < 60 ? 0 : hz < 150 ? 1 : hz < 500 ? 2 : hz < 2000 ? 3 : hz < 6000 ? 4 : 5; };
    std::vector<int> bandIndex (n / 2 + 1);
    for (size_t k = 0; k <= n / 2; ++k) bandIndex[k] = bandOf ((double) k * binHz);

    for (size_t fr = 0; fr < frames; ++fr)
    {
        const size_t start = fr * hop;
        double e = 0;
        const size_t end = std::min (total, start + n);
        for (size_t i = start; i < end; ++i) { const double m = 0.5 * (a.left[i] + a.right[i]); e += m * m; }
        frameRms[fr] = (float) std::sqrt (e / (double) n);
        if (frameRms[fr] < 1e-6f) { std::fill (prevMag.begin(), prevMag.end(), 0.0f); continue; }

        spectrum (a, start, win, buf, mag);
        double pw = 0, cw = 0, logSum = 0, linSum = 0;
        int flatBins = 0;
        double fl = 0;
        for (size_t k = 1; k <= n / 2; ++k)
        {
            const double p = (double) mag[k] * mag[k];
            const double hz = (double) k * binHz;
            bandPow[fr][(size_t) bandIndex[k]] += p;
            if (hz >= 20 && hz <= 16000) { pw += p; cw += p * hz; }
            if (hz >= 100 && hz <= 10000) { logSum += std::log (p + 1e-12); linSum += p; ++flatBins; }
            const float d = std::log1p (mag[k]) - std::log1p (prevMag[k]);
            if (d > 0) fl += d;
        }
        flux[fr] = (float) fl;
        centroid[fr] = pw > 0 ? (float) (cw / pw) : 0.0f;
        if (flatBins > 0 && linSum > 0) flat[fr] = (float) (std::exp (logSum / flatBins) / (linSum / flatBins));
        prevMag = mag;
    }

    // ---- activity
    const float maxRms = *std::max_element (frameRms.begin(), frameRms.end());
    const float gate = std::max (maxRms * 0.005623f, 1e-4f);   // 45 dB under the loudest frame, never under -80 dBFS
    std::vector<size_t> active;
    for (size_t fr = 0; fr < frames; ++fr) if (frameRms[fr] >= gate) active.push_back (fr);
    f.activeRatio = (float) active.size() / (float) frames;
    if (active.empty()) return f;

    double e = 0;
    std::array<double, numBands> bands {};
    std::vector<float> cents, flats;
    std::array<double, 12> chroma {};
    for (auto fr : active)
    {
        e += (double) frameRms[fr] * frameRms[fr];
        for (int b = 0; b < numBands; ++b) bands[(size_t) b] += bandPow[fr][(size_t) b];
        cents.push_back (centroid[fr]);
        flats.push_back (flat[fr]);
    }
    f.rmsDb = toDb (std::sqrt (e / (double) active.size()));
    const double bt = std::accumulate (bands.begin(), bands.end(), 0.0);
    for (int b = 0; b < numBands; ++b) f.bands[(size_t) b] = bt > 0 ? (float) (bands[(size_t) b] / bt) : 0.0f;
    f.centroidHz = median (cents);
    {
        std::vector<float> c = cents;
        std::sort (c.begin(), c.end());
        const float lo = c[c.size() / 10], hi = c[c.size() * 9 / 10];
        f.centroidSpread = f.centroidHz > 0 ? (hi - lo) / f.centroidHz : 0.0f;
    }
    f.flatness = median (flats);
    // chroma from a long window (~0.19 s, ~5 Hz bins), 100..2100 Hz, each bin weighted by how close it is to a semitone
    {
        size_t nc = 1;
        while ((double) nc < sr * 0.18) nc <<= 1;
        const auto winC = hann (nc);
        const double hzC = sr / (double) nc;
        std::vector<int> pc (nc / 2 + 1, -1);
        std::vector<float> wt (nc / 2 + 1, 0.0f);
        for (size_t k = 1; k <= nc / 2; ++k)
        {
            const double hz = (double) k * hzC;
            if (hz < 100 || hz > 2100) continue;
            const double m = 12.0 * std::log2 (hz / 440.0) + 69.0;
            const double near = std::round (m);
            pc[k] = (((int) near % 12) + 12) % 12;
            wt[k] = (float) std::max (0.0, 1.0 - 2.0 * std::abs (m - near));
        }
        for (size_t start = 0; start + nc / 2 < total; start += nc / 2)
        {
            const size_t fr = std::min (frames - 1, start / hop);
            if (frameRms[fr] < gate) continue;
            spectrum (a, start, winC, buf, mag);
            for (size_t k = 1; k <= nc / 2; ++k)
                if (pc[k] >= 0) chroma[(size_t) pc[k]] += (double) mag[k] * mag[k] * wt[k];
        }
        for (auto& c : chroma) c = std::sqrt (c);
    }
    const double cmax = *std::max_element (chroma.begin(), chroma.end());
    const double csum = std::accumulate (chroma.begin(), chroma.end(), 0.0);
    for (int c = 0; c < 12; ++c) f.chroma[(size_t) c] = cmax > 0 ? (float) (chroma[(size_t) c] / cmax) : 0.0f;
    f.tonalStrength = csum > 0 ? (float) ((cmax / csum - 1.0 / 12.0) / (1.0 - 1.0 / 12.0)) : 0.0f;

    // ---- onsets: flux peaks over an adaptive threshold
    std::vector<size_t> onsets;
    const double hopSec = (double) hop / sr;
    for (size_t fr = 1; fr + 1 < frames; ++fr)
    {
        if (frameRms[fr] < gate && (fr + 1 >= frames || frameRms[fr + 1] < gate)) continue;
        if (flux[fr] < flux[fr - 1] || flux[fr] < flux[fr + 1]) continue;
        const size_t lo = fr > 12 ? fr - 12 : 0, hi = std::min (frames, fr + 13);
        std::vector<float> w (flux.begin() + (long) lo, flux.begin() + (long) hi);
        const float thr = median (w) * 1.6f + 0.02f * (float) (n / 2);
        if (flux[fr] <= thr) continue;
        if (! onsets.empty() && fr - onsets.back() < 3) continue;
        onsets.push_back (fr);
    }
    const double playSec = (double) active.size() * hopSec;
    f.onsetRate = playSec > 0 ? (float) ((double) onsets.size() / playSec) : 0.0f;

    // ---- percussive: how much is left 90..220 ms after a hit
    std::vector<float> decay;
    const size_t a0 = (size_t) std::max (1.0, std::round (0.09 / hopSec)), a1 = (size_t) std::max ((double) a0 + 1, std::round (0.22 / hopSec));
    for (auto on : onsets)
    {
        if (on + a1 >= frames) break;
        const float e0 = std::max ({ frameRms[on], on + 1 < frames ? frameRms[on + 1] : 0.0f });
        if (e0 <= gate) continue;
        double later = 0;
        for (size_t k = on + a0; k <= on + a1; ++k) later += frameRms[k];
        later /= (double) (a1 - a0 + 1);
        decay.push_back ((float) std::min (1.0, later / e0));
    }
    f.percussive = decay.size() >= 3 ? std::clamp (1.0f - median (decay), 0.0f, 1.0f) : 0.0f;

    // ---- finer onset envelope for the tempo (~10 ms)
    {
        size_t n2 = 1;
        while ((double) n2 < sr * 0.02) n2 <<= 1;
        const size_t hop2 = n2 / 2;
        const auto win2 = hann (n2);
        f.onsetHopSec = (double) hop2 / sr;
        std::vector<float> prev (n2 / 2 + 1, 0.0f);
        for (size_t s = 0; s < total; s += hop2)
        {
            spectrum (a, s, win2, buf, mag);
            double fl = 0;
            for (size_t k = 1; k <= n2 / 2; ++k)
            {
                const float d = std::log1p (10.0f * mag[k]) - std::log1p (10.0f * prev[k]);
                if (d > 0) fl += d;
            }
            prev = mag;
            f.onsetEnvelope.push_back ((float) fl);
        }
    }
    return f;
}

std::vector<float> excerpt (const Audio& a, double startSec, double lengthSec, int targetRate)
{
    const size_t outN = (size_t) std::max (0.0, lengthSec * targetRate);
    std::vector<float> out (outN, 0.0f);
    if (a.sampleRate <= 0) return out;
    const double step = (double) a.sampleRate / targetRate;
    for (size_t i = 0; i < outN; ++i)
    {
        // box average over one output period (simple anti-alias); identical processing for every track
        const double s0 = startSec * a.sampleRate + (double) i * step;
        const size_t b = (size_t) std::max (0.0, s0), en = (size_t) std::max (0.0, s0 + step);
        double acc = 0;
        size_t cnt = 0;
        for (size_t k = b; k < en && k < a.frames(); ++k) { acc += 0.5 * (a.left[k] + a.right[k]); ++cnt; }
        out[i] = cnt ? (float) (acc / (double) cnt) : 0.0f;
    }
    return out;
}

void fftInPlace (std::vector<std::complex<float>>& a, bool inverse) { fft (a, inverse); }

std::vector<std::complex<float>> stft (const std::vector<float>& x, size_t n, size_t hop, size_t& frames)
{
    frames = x.size() >= n ? (x.size() - n) / hop + 1 : 0;
    const size_t bins = n / 2 + 1;
    std::vector<std::complex<float>> out (frames * bins);
    const auto win = hann (n);
    std::vector<std::complex<float>> buf (n);
    for (size_t f = 0; f < frames; ++f)
    {
        for (size_t i = 0; i < n; ++i) buf[i] = { x[f * hop + i] * win[i], 0.0f };
        fft (buf);
        std::copy (buf.begin(), buf.begin() + (long) bins, out.begin() + (long) (f * bins));
    }
    return out;
}

int bestLag (const std::vector<float>& a, const std::vector<float>& b, int maxLag, double& strength, double& atZero)
{
    strength = atZero = 0;
    const size_t len = std::min (a.size(), b.size());
    if (len == 0) return 0;
    size_t n = 1;
    while (n < 2 * len) n <<= 1;
    std::vector<std::complex<float>> A (n), B (n);
    double ea = 0, eb = 0;
    for (size_t i = 0; i < len; ++i) { A[i] = { a[i], 0 }; B[i] = { b[i], 0 }; ea += (double) a[i] * a[i]; eb += (double) b[i] * b[i]; }
    if (ea <= 0 || eb <= 0) return 0;
    fft (A); fft (B);
    for (size_t i = 0; i < n; ++i) A[i] = std::conj (A[i]) * B[i];
    fft (A, true);
    // A[L] = sum a[i] * b[i + L] (times n): b[i + L] ~ a[i] means b is L samples late
    const double norm = (double) n * std::sqrt (ea * eb);
    int best = 0;
    double bestV = -1;
    for (int L = -maxLag; L <= maxLag; ++L)
    {
        const double v = A[(size_t) ((L % (long) n + (long) n) % (long) n)].real() / norm;
        if (L == 0) atZero = v;
        if (std::abs (v) > bestV) { bestV = std::abs (v); best = L; strength = v; }
    }
    return best;
}

double estimateBpm (const std::vector<const Features*>& tracks)
{
    double hop = 0;
    size_t len = 0;
    for (auto* t : tracks) if (t != nullptr && ! t->onsetEnvelope.empty()) { hop = t->onsetHopSec; len = std::max (len, t->onsetEnvelope.size()); }
    if (hop <= 0 || len < 200) return 0;

    std::vector<double> env (len, 0.0);
    for (auto* t : tracks)
    {
        if (t == nullptr || t->onsetEnvelope.empty() || std::abs (t->onsetHopSec - hop) > 1e-9) continue;
        // normalise each track so one loud layer does not drown the rest
        const double m = *std::max_element (t->onsetEnvelope.begin(), t->onsetEnvelope.end());
        if (m <= 0) continue;
        for (size_t i = 0; i < t->onsetEnvelope.size(); ++i) env[i] += t->onsetEnvelope[i] / m;
    }
    // remove the slow trend (local mean)
    std::vector<double> x (len);
    const size_t w = (size_t) std::max (1.0, 0.5 / hop);
    double run = 0;
    for (size_t i = 0; i < len; ++i)
    {
        run += env[i];
        if (i >= w) run -= env[i - w];
        x[i] = std::max (0.0, env[i] - run / (double) std::min (i + 1, w));
    }
    auto ac = [&] (double lag) {
        const size_t L = (size_t) lag;
        const double frac = lag - (double) L;
        double s = 0;
        for (size_t i = 0; i + L + 1 < len; ++i) s += x[i] * ((1 - frac) * x[i + L] + frac * x[i + L + 1]);
        return s / (double) (len - L);
    };
    double best = 0, bestBpm = 0;
    for (double bpm = 120.0; bpm <= 210.0; bpm += 0.25)
    {
        const double beat = 60.0 / bpm / hop;
        // a beat, its bar and half a beat: a straight 4/4 grid scores on all three
        const double score = ac (beat) + 0.5 * ac (beat * 2) + 0.5 * ac (beat * 4) + 0.25 * ac (beat * 0.5);
        if (score > best) { best = score; bestBpm = bpm; }
    }
    if (bestBpm <= 0) return 0;
    // refine around the best value
    for (double bpm = bestBpm - 0.25; bpm <= bestBpm + 0.25; bpm += 0.02)
    {
        const double beat = 60.0 / bpm / hop;
        const double score = ac (beat) + 0.5 * ac (beat * 2) + 0.5 * ac (beat * 4) + 0.25 * ac (beat * 0.5);
        if (score > best) { best = score; bestBpm = bpm; }
    }
    const double rounded = std::round (bestBpm);
    // hard dance tempos are whole numbers
    return std::abs (rounded - bestBpm) < 0.6 ? rounded : std::round (bestBpm * 10.0) / 10.0;
}

std::string estimateKey (const std::vector<const Features*>& tracks)
{
    double c[12] = {};
    double total = 0;
    for (auto* t : tracks)
    {
        if (t == nullptr || t->tonalStrength <= 0) continue;
        const double wgt = std::pow (10.0, t->rmsDb / 20.0) * t->activeRatio;
        for (int i = 0; i < 12; ++i) c[i] += t->chroma[(size_t) i] * wgt;
        total += wgt;
    }
    if (total <= 0) return {};
    const auto maj = chromaProfileMajor(), min = chromaProfileMinor();
    double best = -2;
    std::string key;
    for (int root = 0; root < 12; ++root)
    {
        const double cm = pearson (c, maj, root), cn = pearson (c, min, root);
        if (cm > best) { best = cm; key = pitchNames[root]; }
        if (cn > best) { best = cn; key = std::string (pitchNames[root]) + "m"; }
    }
    return best >= 0.55 ? key : std::string();
}

double bpmFromName (const std::string& name)
{
    const std::string s = lower (name);
    double candidate = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (! std::isdigit ((unsigned char) s[i]) || (i > 0 && std::isdigit ((unsigned char) s[i - 1]))) continue;
        size_t j = i;
        while (j < s.size() && (std::isdigit ((unsigned char) s[j]) || s[j] == '.')) ++j;
        const double v = std::atof (s.substr (i, j - i).c_str());
        size_t k = j;
        while (k < s.size() && (s[k] == ' ' || s[k] == '_' || s[k] == '-')) ++k;
        const bool tagged = s.compare (k, 3, "bpm") == 0;
        if (v >= 100 && v <= 230)
        {
            if (tagged) return v;
            if (candidate == 0 && j - i == 3) candidate = v;
        }
    }
    return candidate;
}

std::string keyFromName (const std::string& name)
{
    // tokens split on anything but letters, digits and '#'
    std::vector<std::string> tokens;
    std::string cur;
    for (char ch : name)
    {
        if (std::isalnum ((unsigned char) ch) || ch == '#') cur += ch;
        else { if (! cur.empty()) tokens.push_back (cur); cur.clear(); }
    }
    if (! cur.empty()) tokens.push_back (cur);
    for (size_t t = 0; t < tokens.size(); ++t)
    {
        const std::string& tok = tokens[t];
        if (tok.empty() || tok[0] < 'A' || tok[0] > 'G') continue;
        size_t p = 1;
        std::string acc;
        if (p < tok.size() && (tok[p] == '#' || tok[p] == 'b')) { acc = tok[p] == '#' ? "#" : "b"; ++p; }
        std::string rest = lower (tok.substr (p));
        bool minor = false, ok = false;
        if (rest == "m" || rest == "min" || rest == "minor") { minor = true; ok = true; }
        else if (rest == "maj" || rest == "major") ok = true;
        else if (rest.empty() && ! acc.empty()) ok = true;
        else if (rest.empty() && t + 1 < tokens.size())
        {
            const std::string nx = lower (tokens[t + 1]);
            if (nx == "minor" || nx == "min") { minor = true; ok = true; }
            else if (nx == "major" || nx == "maj") ok = true;
        }
        if (! ok) continue;
        int pc = std::string ("C D EF G A B").find (tok[0]) != std::string::npos ? (int) std::string ("C D EF G A B").find (tok[0]) : 0;
        if (acc == "#") pc = (pc + 1) % 12;
        if (acc == "b") pc = (pc + 11) % 12;
        return std::string (pitchNames[pc]) + (minor ? "m" : "");
    }
    return {};
}
} // namespace sg
