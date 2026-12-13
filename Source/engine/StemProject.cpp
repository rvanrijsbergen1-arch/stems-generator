#include "StemProject.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <ctime>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <thread>

namespace sg
{
namespace
{
constexpr double excerptRate = 11025.0;
constexpr double excerptWindow = 8.0;

std::string lower (std::string s)
{
    for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
    return s;
}

/** "Insert 2" before "Insert 10". */
bool naturalLess (const std::string& a, const std::string& b)
{
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size())
    {
        if (std::isdigit ((unsigned char) a[i]) && std::isdigit ((unsigned char) b[j]))
        {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && std::isdigit ((unsigned char) a[i2])) ++i2;
            while (j2 < b.size() && std::isdigit ((unsigned char) b[j2])) ++j2;
            const auto na = std::stoull ("0" + a.substr (i, std::min<size_t> (i2 - i, 18)));
            const auto nb = std::stoull ("0" + b.substr (j, std::min<size_t> (j2 - j, 18)));
            if (na != nb) return na < nb;
            i = i2; j = j2;
            continue;
        }
        const char ca = (char) std::tolower ((unsigned char) a[i]), cb = (char) std::tolower ((unsigned char) b[j]);
        if (ca != cb) return ca < cb;
        ++i; ++j;
    }
    return a.size() - i < b.size() - j;
}

double dot (const std::vector<float>& a, const std::vector<float>& b)
{
    double s = 0;
    const size_t n = std::min (a.size(), b.size());
    for (size_t i = 0; i < n; ++i) s += (double) a[i] * b[i];
    return s;
}

/** Adds a track into L/R, shifted by `offset` samples (positive = later), within [0, len). */
void addShifted (std::vector<float>& L, std::vector<float>& R, const Audio& a, int offset, size_t len, float gain = 1.0f)
{
    for (size_t i = 0; i < a.frames(); ++i)
    {
        const long d = (long) i + offset;
        if (d < 0) continue;
        if ((size_t) d >= len) break;
        L[(size_t) d] += a.left[i] * gain;
        R[(size_t) d] += a.right[i] * gain;
    }
}

/** Share of `ref` that `x` explains per frequency (latency, EQ and phase do not count as a difference). */
double coherentShare (const std::vector<float>& refL, const std::vector<float>& refR, const std::vector<float>& xL, const std::vector<float>& xR, int rate)
{
    Audio ra, xa;
    ra.sampleRate = xa.sampleRate = rate;
    ra.left = refL; ra.right = refR; xa.left = xL; xa.right = xR;
    const double sec = (double) refL.size() / rate;
    const auto r = excerpt (ra, 0.0, sec, 11025), x = excerpt (xa, 0.0, sec, 11025);
    size_t fr = 0, fx = 0;
    const auto SR = stft (r, 1024, 512, fr), SX = stft (x, 1024, 512, fx);
    const size_t frames = std::min (fr, fx), bins = 513;
    double num = 0, den = 0;
    for (size_t b = 0; b < bins; ++b)
    {
        std::complex<double> c = 0;
        double pr = 0, px = 0;
        for (size_t f = 0; f < frames; ++f)
        {
            const auto u = SR[f * bins + b], v = SX[f * bins + b];
            c += std::complex<double> (std::conj (v) * u);
            pr += std::norm (u); px += std::norm (v);
        }
        den += pr;
        if (px > 0) num += std::norm (c) / px;
    }
    return den > 0 ? num / den : 0.0;
}

std::string fmtDb (double db)
{
    char b[32];
    std::snprintf (b, sizeof b, "%.1f dB", db);
    return b;
}

std::string fmtTime (double sec)
{
    const int s = (int) std::lround (sec);
    char b[32];
    std::snprintf (b, sizeof b, "%d:%02d", s / 60, s % 60);
    return b;
}

std::string bpmText (double bpm)
{
    if (bpm <= 0) return {};
    char b[32];
    if (std::abs (bpm - std::round (bpm)) < 0.01) std::snprintf (b, sizeof b, "%d", (int) std::lround (bpm));
    else std::snprintf (b, sizeof b, "%.1f", bpm);
    return b;
}

/** Runs fn(i) for i in [0, n) on all cores; `tick` (on the calling thread) gets the number done so far and may
    return false to stop early. Returns false when stopped. */
bool parallelFor (size_t n, const std::function<void (size_t)>& fn, const std::function<bool (size_t)>& tick)
{
    std::atomic<size_t> next { 0 }, done { 0 };
    std::atomic<bool> stop { false };
    const size_t workers = std::max<size_t> (1, std::min<size_t> (n, std::max (1u, std::thread::hardware_concurrency())));
    std::vector<std::thread> pool;
    for (size_t w = 0; w < workers; ++w)
        pool.emplace_back ([&] {
            for (size_t i; ! stop && (i = next++) < n;) { fn (i); ++done; }
        });
    bool ok = true;
    while (done < n)
    {
        if (tick && ! tick (done)) { stop = true; ok = false; break; }
        std::this_thread::sleep_for (std::chrono::milliseconds (40));
    }
    for (auto& t : pool) t.join();
    return ok;
}

fs::path uniquePath (const fs::path& p)
{
    std::error_code ec;
    if (! fs::exists (p, ec)) return p;
    const auto stem = p.stem().u8string(), ext = p.extension().u8string();
    for (int i = 2; i < 1000; ++i)
    {
        auto q = p.parent_path() / fs::u8path (stem + " (" + std::to_string (i) + ")" + ext);
        if (! fs::exists (q, ec)) return q;
    }
    return p;
}
} // namespace

// ------------------------------------------------------------------------------------------------ templates
std::vector<Template> builtInTemplates()
{
    using S = Stem;
    std::vector<Template> t;
    t.push_back ({ "Full (every stem)", {
        { "KICK", { S::Kick } }, { "BASS", { S::Bass } }, { "DRUMS & PERC", { S::Perc } }, { "HATS & CYMBALS", { S::Hats } },
        { "CLAPS & SNARES", { S::Claps } }, { "LEADS", { S::Leads } }, { "SCREECHES", { S::Screeches } }, { "CHORDS", { S::Chords } },
        { "PADS", { S::Pads } }, { "PIANO", { S::Piano } }, { "VOCALS", { S::Vocals } }, { "FX", { S::FX } }, { "ATMOS", { S::Atmos } },
        { "SENDS", { S::Returns } } }, false });
    t.push_back ({ "Label delivery", {
        { "KICK", { S::Kick } }, { "BASS", { S::Bass } }, { "DRUMS", { S::Perc, S::Hats, S::Claps } },
        { "LEADS", { S::Leads, S::Screeches } }, { "CHORDS", { S::Chords, S::Piano } }, { "PADS", { S::Pads, S::Atmos } },
        { "VOCALS", { S::Vocals } }, { "FX", { S::FX, S::Returns } } }, false });
    t.push_back ({ "DJ edit (5 stems)", {
        { "KICK & BASS", { S::Kick, S::Bass } }, { "DRUMS", { S::Perc, S::Hats, S::Claps } },
        { "MELODY", { S::Leads, S::Screeches, S::Chords, S::Pads, S::Piano } }, { "VOCALS", { S::Vocals } },
        { "FX", { S::FX, S::Atmos, S::Returns } } }, false });
    auto ghost = t[0];
    ghost.name = "Ghostproduction (every stem + master)";
    ghost.includeMaster = true;
    t.push_back (ghost);
    t.push_back ({ "Remix pack", {
        { "KICK", { S::Kick } }, { "BASS", { S::Bass } }, { "DRUMS", { S::Perc, S::Hats, S::Claps } },
        { "LEADS", { S::Leads } }, { "SCREECHES", { S::Screeches } }, { "CHORDS", { S::Chords, S::Piano } },
        { "PADS", { S::Pads } }, { "VOCALS", { S::Vocals } }, { "FX", { S::FX, S::Atmos, S::Returns } } }, false });
    return t;
}

std::string Template::serialise() const
{
    std::string s = "name=" + name + "\nmaster=" + (includeMaster ? "1" : "0") + "\n";
    for (const auto& o : outputs)
    {
        s += std::string (o.enabled ? "out=" : "off=") + o.name + ":";
        for (size_t i = 0; i < o.stems.size(); ++i) s += (i ? "," : "") + std::string (stemShortName (o.stems[i]));
        s += "\n";
    }
    return s;
}

std::optional<Template> Template::deserialise (const std::string& text)
{
    Template t;
    std::istringstream ss (text);
    for (std::string line; std::getline (ss, line);)
    {
        if (! line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind ("name=", 0) == 0) t.name = line.substr (5);
        else if (line.rfind ("master=", 0) == 0) t.includeMaster = line.substr (7) == "1";
        else if (line.rfind ("out=", 0) == 0 || line.rfind ("off=", 0) == 0)
        {
            OutputDef o;
            o.enabled = line[1] == 'u';
            const auto body = line.substr (4);
            const auto colon = body.rfind (':');
            if (colon == std::string::npos) continue;
            o.name = body.substr (0, colon);
            std::istringstream st (body.substr (colon + 1));
            for (std::string w; std::getline (st, w, ',');)
                if (auto s = stemFromName (w); s != Stem::Unassigned) o.stems.push_back (s);
            if (! o.name.empty() && ! o.stems.empty()) t.outputs.push_back (o);
        }
    }
    if (t.name.empty() || t.outputs.empty()) return std::nullopt;
    return t;
}

// ------------------------------------------------------------------------------------------------ scanning
bool StemProject::scanFolder (const fs::path& dir, const LearnedNames* learned, Progress progress)
{
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator (dir, ec))
        if (e.is_regular_file (ec) && lower (e.path().extension().u8string()) == ".wav") files.push_back (e.path());
    folder = dir;
    if (files.empty())
    {
        list.clear();
        warnings = { "No WAV files in this folder. In FL Studio: File > Export > WAV, tick \"Split mixer tracks\"." };
        return false;
    }
    const auto keepFolder = dir;
    const bool ok = scanFiles (files, learned, std::move (progress));
    folder = keepFolder;
    return ok;
}

bool StemProject::scanFiles (const std::vector<fs::path>& in, const LearnedNames* learned, Progress progress)
{
    list.clear();
    excerpts.clear();
    warnings.clear();
    master = -1; rate = 0; frames = 0; bpm = 0; key.clear(); name.clear(); coverage = -1;

    std::vector<fs::path> files;
    for (const auto& f : in) if (lower (f.extension().u8string()) == ".wav") files.push_back (f);
    std::sort (files.begin(), files.end(), [] (const fs::path& a, const fs::path& b) { return naturalLess (a.filename().u8string(), b.filename().u8string()); });
    if (files.empty()) { warnings.push_back ("No WAV files found."); return false; }
    folder = files.front().parent_path();

    std::vector<std::string> fileNames;
    for (const auto& f : files) fileNames.push_back (f.filename().u8string());
    const auto names = cleanTrackNames (fileNames);
    // project name = what the file names share
    {
        const std::string first = fs::u8path (fileNames[0]).stem().u8string();
        if (files.size() > 1 && names[0].size() < first.size())
        {
            std::string p = first.substr (0, first.size() - names[0].size());
            while (! p.empty() && (p.back() == ' ' || p.back() == '_' || p.back() == '-')) p.pop_back();
            name = p;
        }
        if (name.empty()) name = folder.filename().u8string();
    }
    for (size_t i = 0; i < files.size(); ++i)
    {
        Track t;
        t.file = files[i];
        t.name = names[i];
        list.push_back (std::move (t));
    }
    if (! analyseAll (learned, progress)) { list.clear(); return false; }
    detectRelations (progress);

    // tempo + key: name first, then the audio
    bpm = bpmFromName (name);
    if (bpm <= 0) bpm = bpmFromName (folder.filename().u8string());
    if (bpm <= 0)
    {
        std::vector<const Features*> drums, all;
        for (int i = 0; i < (int) list.size(); ++i)
        {
            const auto& t = list[(size_t) i];
            if (! t.error.empty() || i == master || t.role == Role::Silent) continue;
            all.push_back (&t.features);
            if (t.stem == Stem::Kick || t.stem == Stem::Claps || t.stem == Stem::Hats || t.stem == Stem::Perc) drums.push_back (&t.features);
        }
        bpm = estimateBpm (drums.size() >= 1 ? drums : all);
        if (bpm <= 0 && master >= 0) bpm = estimateBpm ({ &list[(size_t) master].features });
    }
    key = keyFromName (name);
    if (key.empty())
    {
        std::vector<const Features*> mel;
        for (const auto& t : list)
            if (t.error.empty() && t.role == Role::Normal && (t.stem == Stem::Leads || t.stem == Stem::Chords || t.stem == Stem::Pads
                                                                || t.stem == Stem::Piano || t.stem == Stem::Bass || t.stem == Stem::Vocals))
                mel.push_back (&t.features);
        key = estimateKey (mel);
    }
    {
        std::string mixed;
        int count = 0;
        for (const auto& t : list)
            if (t.error.empty() && t.role != Role::Silent && ! t.nameInfo.alsoNamed.empty())
                mixed += (count++ ? ", " : "") + t.name;
        if (count > 0)
            warnings.push_back ((count == 1 ? "\"" + mixed + "\" seems to hold more than one kind of sound" : mixed + " seem to hold more than one kind of sound")
                                + ": one mixer track can only become one stem. Give each sound its own mixer track in FL for separate stems.");
    }
    resolve();
    if (progress) progress (1.0f, "Done");
    return true;
}

bool StemProject::analyseAll (const LearnedNames* learned, const Progress& progress)
{
    // sample rate: the most common one
    std::map<int, int> rates;
    for (auto& t : list)
    {
        if (! readWavInfo (t.file, t.info, t.error)) continue;
        ++rates[t.info.sampleRate];
    }
    for (const auto& [r, n] : rates) if (rate == 0 || n > rates[rate]) rate = r;

    const size_t n = list.size();
    // pass 1: analysis (all cores)
    std::vector<uint64_t> lengths (n, 0);
    const bool ok1 = parallelFor (n, [&] (size_t i) {
        auto& t = list[i];
        if (! t.error.empty()) return;
        if (t.info.sampleRate != rate)
        {
            t.error = "sample rate " + std::to_string (t.info.sampleRate) + " Hz (the others are " + std::to_string (rate) + " Hz)";
            return;
        }
        Audio a;
        if (! readWav (t.file, a, t.error)) return;
        t.features = analyse (a);
        lengths[i] = a.frames();
    }, [&] (size_t done) {
        return ! progress || progress (0.75f * (float) done / (float) n, "Listening to " + list[std::min (done, n - 1)].name);
    });
    if (! ok1) return false;
    for (auto l : lengths) frames = std::max (frames, l);
    // excerpt windows: up to 4 x 8 s, chosen so that every track that plays is heard in at least one of them
    std::vector<double> windows;
    {
        size_t slots = 0;
        for (const auto& t : list) slots = std::max (slots, t.features.coarseRms.size());
        std::vector<std::vector<bool>> on (n, std::vector<bool> (slots, false));
        for (size_t i = 0; i < n; ++i)
        {
            const auto& c = list[i].features.coarseRms;
            if (! list[i].error.empty() || c.empty()) continue;
            const float mx = *std::max_element (c.begin(), c.end());
            if (mx < 1e-4f) continue;
            for (size_t k = 0; k < c.size(); ++k) on[i][k] = c[k] > mx * 0.03f;
        }
        const size_t w = (size_t) (excerptWindow / 0.5);
        std::vector<bool> covered (n, false), used (slots + 1, false);
        // first: the loudest part of the master (a drop), so what is missing there is heard
        for (size_t i = 0; i < n; ++i)
        {
            const auto& c = list[i].features.coarseRms;
            if (! list[i].error.empty() || c.size() < w || guessFromName (list[i].name).role != Role::Master) continue;
            double run = 0, best = -1;
            size_t bestStart = 0;
            for (size_t k = 0; k < c.size(); ++k)
            {
                run += (double) c[k] * c[k];
                if (k >= w) run -= (double) c[k - w] * c[k - w];
                if (k + 1 >= w && run > best) { best = run; bestStart = k + 1 - w; }
            }
            windows.push_back ((double) bestStart * 0.5);
            for (size_t k = bestStart; k < bestStart + w && k < slots; ++k) used[k] = true;
            for (size_t t2 = 0; t2 < n; ++t2)
            {
                int cnt = 0;
                for (size_t k = bestStart; k < bestStart + w && k < slots; ++k) cnt += on[t2][k] ? 1 : 0;
                if (cnt >= 2) covered[t2] = true;
            }
            break;
        }
        for (int pick = 0; pick < 4; ++pick)
        {
            double best = 0;
            size_t bestStart = 0;
            for (size_t st = 0; st + std::min (w, slots) <= slots; ++st)
            {
                bool overlap = false;
                for (size_t k = st; k < st + w && k < slots; ++k) overlap = overlap || used[k];
                if (overlap) continue;
                double fresh = 0, all = 0;
                for (size_t i = 0; i < n; ++i)
                {
                    int cnt = 0;
                    for (size_t k = st; k < st + w && k < slots; ++k) cnt += on[i][k] ? 1 : 0;
                    if (cnt >= 2) { all += 1; if (! covered[i]) fresh += 1; }
                }
                const double score = fresh * 1000 + all;
                if (score > best) { best = score; bestStart = st; }
            }
            if (best < 1000 && ! windows.empty()) break;   // nothing new to hear
            if (best <= 0) break;
            windows.push_back ((double) bestStart * 0.5);
            for (size_t k = bestStart; k < bestStart + w && k < slots; ++k) used[k] = true;
            for (size_t i = 0; i < n; ++i)
            {
                int cnt = 0;
                for (size_t k = bestStart; k < bestStart + w && k < slots; ++k) cnt += on[i][k] ? 1 : 0;
                if (cnt >= 2) covered[i] = true;
            }
        }
        if (windows.empty()) windows.push_back (0.0);
    }
    // pass 2: excerpts
    excerpts.assign (n, {});
    const bool ok2 = parallelFor (n, [&] (size_t i) {
        auto& t = list[i];
        if (! t.error.empty() || t.features.peakDb < -70) return;
        Audio a;
        std::string err;
        if (! readWav (t.file, a, err)) return;
        for (double w0 : windows)
        {
            const auto part = excerpt (a, w0, excerptWindow, (int) excerptRate);
            excerpts[i].insert (excerpts[i].end(), part.begin(), part.end());
        }
    }, [&] (size_t done) {
        return ! progress || progress (0.75f + 0.2f * (float) done / (float) n, "Comparing " + list[std::min (done, n - 1)].name);
    });
    if (! ok2) return false;
    // guesses
    for (auto& t : list)
    {
        t.nameInfo = guessFromName (t.name);
        if (! t.error.empty()) { t.role = Role::Normal; continue; }
        t.role = t.nameInfo.role;
        if (t.features.peakDb < -70) t.role = Role::Silent;
        t.sound = guessFromSound (t.features);
        t.suggestion = combine (t.nameInfo, t.sound);
        Stem learnedStem;
        if (learned != nullptr && learned->lookup (t.name, learnedStem))
        {
            t.suggestion = { learnedStem, 0.99f, "your earlier choice" };
            t.learned = true;
        }
        t.stem = t.suggestion.stem;
    }
    // the master: by name (the loudest one if several)
    for (int i = 0; i < (int) n; ++i)
        if (list[(size_t) i].role == Role::Master && list[(size_t) i].error.empty())
            if (master < 0 || list[(size_t) i].features.rmsDb > list[(size_t) master].features.rmsDb) master = i;
    for (int i = 0; i < (int) n; ++i)
        if (i != master && list[(size_t) i].role == Role::Master) list[(size_t) i].role = Role::Duplicate;
    if (n > 0 && rates.size() > 1) warnings.push_back ("Not every file has the same sample rate; the odd ones out are skipped.");
    {
        // a fixed-point export cuts everything above 0 dB off: in the tracks that is lost for good
        std::string clipped;
        int count = 0;
        for (const auto& t : list)
            if (t.error.empty() && ! t.info.isFloat && t.features.clippedSamples >= 50 && guessFromName (t.name).role != Role::Master)
                clipped += (count++ ? ", " : "") + t.name;
        if (count > 0)
            warnings.push_back (std::to_string (count) + (count == 1 ? " track goes" : " tracks go") + " over 0 dB in your " +
                                std::to_string (list.front().info.bitsPerSample) + "-bit export and " + (count == 1 ? "is" : "are") + " cut off there (" + clipped +
                                "). Export again from FL Studio as 32-bit float WAV to keep them clean.");
    }
    return true;
}

void StemProject::detectRelations (const Progress& progress)
{
    // Which tracks are made of which: compared per frequency (short-time spectra), so plugin latency, EQ, phase
    // and polarity on a bus do not hide the relation. For every track: the best linear fit from the others, per
    // frequency bin; the part each other track explains is its "share".
    const int n = (int) list.size();
    const size_t N = 1024, hop = 512, bins = N / 2 + 1;
    std::vector<bool> active ((size_t) n, false);
    std::vector<std::vector<std::complex<float>>> spec ((size_t) n);
    size_t frames = 0;
    {
        const double minEnergy = excerptRate * excerptWindow * 1e-7;   // ~ -70 dBFS RMS
        for (int i = 0; i < n; ++i)
            active[(size_t) i] = ! excerpts[(size_t) i].empty() && list[(size_t) i].role != Role::Silent
                                 && dot (excerpts[(size_t) i], excerpts[(size_t) i]) > minEnergy;
        std::vector<size_t> fr ((size_t) n, 0);
        parallelFor ((size_t) n, [&] (size_t i) { if (active[i]) spec[i] = stft (excerpts[i], N, hop, fr[i]); }, {});
        frames = SIZE_MAX;
        for (int i = 0; i < n; ++i) if (active[(size_t) i]) frames = std::min (frames, fr[(size_t) i]);
        if (frames == SIZE_MAX || frames == 0) { excerpts.clear(); return; }
    }
    // cross-spectra of every pair, summed over time: C[b][i][j] = sum conj(S_i) S_j
    std::vector<int> idx;                       // active tracks
    for (int i = 0; i < n; ++i) if (active[(size_t) i]) idx.push_back (i);
    const size_t m = idx.size();
    std::vector<std::complex<double>> C (bins * m * m);
    auto cx = [&] (size_t b, size_t x, size_t y) -> std::complex<double>& { return C[(b * m + x) * m + y]; };
    parallelFor (m, [&] (size_t x) {
        const auto& sx = spec[(size_t) idx[x]];
        for (size_t y = x; y < m; ++y)
        {
            const auto& sy = spec[(size_t) idx[y]];
            for (size_t b = 0; b < bins; ++b)
            {
                std::complex<double> acc = 0;
                for (size_t f = 0; f < frames; ++f)
                {
                    const auto p = std::conj (sx[f * bins + b]) * sy[f * bins + b];
                    acc += std::complex<double> (p.real(), p.imag());
                }
                cx (b, x, y) = acc;
            }
        }
    }, [&] (size_t done) { return ! progress || progress (0.95f + 0.03f * (float) done / (float) std::max<size_t> (1, m), "Finding buses"); });
    for (size_t b = 0; b < bins; ++b)
        for (size_t x = 0; x < m; ++x)
            for (size_t y = 0; y < x; ++y) cx (b, x, y) = std::conj (cx (b, y, x));
    spec.clear();

    std::vector<int> pos ((size_t) n, -1);
    for (size_t x = 0; x < m; ++x) pos[(size_t) idx[x]] = (int) x;
    std::vector<double> E (m, 0.0);
    for (size_t x = 0; x < m; ++x) for (size_t b = 0; b < bins; ++b) E[x] += cx (b, x, x).real();

    // share of j's energy that k alone explains (coherence, weighted by j's spectrum)
    auto pairShare = [&] (size_t j, size_t k) {
        double s = 0;
        for (size_t b = 0; b < bins; ++b)
        {
            const double pk = cx (b, k, k).real();
            if (pk > 0) s += std::norm (cx (b, k, j)) / pk;
        }
        return E[j] > 0 ? s / E[j] : 0.0;
    };
    struct Fit { double explained = 0; std::vector<std::pair<int, double>> shares; };   // (track, share)
    // j explained by the tracks in `cands` (track indices): per bin least squares, B ~ sum_k H_k S_k
    auto fit = [&] (int jt, const std::vector<int>& candTracks) {
        Fit out;
        const size_t j = (size_t) pos[(size_t) jt];
        const size_t K = candTracks.size();
        if (K == 0 || E[j] <= 0) return out;
        std::vector<size_t> c (K);
        for (size_t k = 0; k < K; ++k) c[k] = (size_t) pos[(size_t) candTracks[k]];
        std::vector<double> share (K, 0.0);
        std::vector<std::complex<double>> R (K * K), r (K), h (K);
        for (size_t b = 0; b < bins; ++b)
        {
            double tr = 0;
            for (size_t x = 0; x < K; ++x)
            {
                for (size_t y = 0; y < K; ++y) R[x * K + y] = cx (b, c[x], c[y]);
                r[x] = cx (b, c[x], j);
                tr += R[x * K + x].real();
            }
            if (tr <= 0) continue;
            const double lam = 1e-4 * tr / (double) K + 1e-12;
            for (size_t x = 0; x < K; ++x) R[x * K + x] += lam;
            // Gaussian elimination with partial pivoting (K <= 16)
            std::vector<std::complex<double>> A (R), v (r);
            bool ok = true;
            for (size_t col = 0; col < K && ok; ++col)
            {
                size_t piv = col;
                for (size_t row = col + 1; row < K; ++row) if (std::abs (A[row * K + col]) > std::abs (A[piv * K + col])) piv = row;
                if (std::abs (A[piv * K + col]) < 1e-30) { ok = false; break; }
                if (piv != col) { for (size_t y = 0; y < K; ++y) std::swap (A[col * K + y], A[piv * K + y]); std::swap (v[col], v[piv]); }
                for (size_t row = col + 1; row < K; ++row)
                {
                    const auto f = A[row * K + col] / A[col * K + col];
                    if (f == std::complex<double> (0)) continue;
                    for (size_t y = col; y < K; ++y) A[row * K + y] -= f * A[col * K + y];
                    v[row] -= f * v[col];
                }
            }
            if (! ok) continue;
            for (size_t x = K; x-- > 0;)
            {
                auto s = v[x];
                for (size_t y = x + 1; y < K; ++y) s -= A[x * K + y] * h[y];
                h[x] = s / A[x * K + x];
            }
            // <H_k S_k, B> = H_k * sum S_k conj(B) = H_k * conj(r_k)
            for (size_t x = 0; x < K; ++x) share[x] += (h[x] * std::conj (r[x])).real();
        }
        for (size_t x = 0; x < K; ++x)
        {
            out.explained += share[x] / E[j];
            out.shares.push_back ({ candTracks[x], share[x] / E[j] });
        }
        out.explained = std::clamp (out.explained, 0.0, 1.0);
        return out;
    };
    // the strongest candidates for j (by their pair share), never the master or excluded ones
    auto candidatesFor = [&] (int jt, const std::set<int>& exclude, size_t maxK) {
        std::vector<std::pair<double, int>> v;
        const size_t j = (size_t) pos[(size_t) jt];
        for (size_t x = 0; x < m; ++x)
        {
            const int kt = idx[x];
            if (kt == jt || kt == master || exclude.count (kt)) continue;
            const double s = pairShare (j, x);
            if (s > 0.01) v.push_back ({ s, kt });
        }
        std::sort (v.rbegin(), v.rend());
        if (v.size() > maxK) v.resize (maxK);
        std::vector<int> out;
        for (const auto& p : v) out.push_back (p.second);
        return out;
    };
    constexpr double memberShare = 0.005;   // quiet hats in a loud drum bus still count (each part is checked both ways)

    // a master without "master" in its name: the loudest track that is made of (nearly) everything:
    // at least 4 kinds of sound, low end (kick or bass) and something on top
    if (master < 0)
    {
        int best = -1;
        for (int jt : idx)
        {
            if (list[(size_t) jt].role != Role::Normal) continue;
            const auto f = fit (jt, candidatesFor (jt, {}, 16));
            if (f.explained < 0.85) continue;
            std::set<Stem> kinds;
            int members = 0;
            for (const auto& [k, s] : f.shares) if (s >= memberShare) { kinds.insert (list[(size_t) k].stem); ++members; }
            const bool low = kinds.count (Stem::Kick) || kinds.count (Stem::Bass);
            bool top = false;
            for (auto k : kinds) top = top || (k != Stem::Kick && k != Stem::Bass && k != Stem::Perc && k != Stem::Hats && k != Stem::Claps && k != Stem::Unassigned);
            if (members < 4 || kinds.size() < 4 || ! low || ! top) continue;
            if (best < 0 || E[(size_t) pos[(size_t) jt]] > E[(size_t) pos[(size_t) best]]) best = jt;
        }
        if (best >= 0)
        {
            master = best;
            list[(size_t) best].role = Role::Master;
            warnings.push_back ("\"" + list[(size_t) best].name + "\" sounds like the full mix: used as the master for the sum check.");
        }
    }

    // how much of the master the tracks explain: what is missing goes straight to the Master in FL
    coverage = -1;
    if (master >= 0 && pos[(size_t) master] >= 0)
    {
        coverage = fit (master, candidatesFor (master, {}, 16)).explained;
        if (coverage < 0.85)
        {
            const int pct = (int) std::lround ((1.0 - coverage) * 100.0);
            warnings.push_back ("About " + std::to_string (std::max (pct, 1)) + "% of your master is in none of the exported tracks: "
                                "probably channels that go straight to the Master in FL Studio. Route them to a mixer track "
                                "(Channel Rack: select them, click a free mixer track, Ctrl+Shift+L) and export again.");
        }
    }

    // latency: how much each track is early / late against the master (plugin delay compensation is in the
    //    master but not in the separately exported tracks)
    if (master >= 0 && ! excerpts[(size_t) master].empty())
    {
        const int maxLag = (int) (0.02 * excerptRate);   // plugin latency (lookahead, linear phase): up to 20 ms
        // compared on the changes of the signal (a high-pass): low notes give a broad, vague peak, the attacks a sharp one
        auto edges = [] (const std::vector<float>& x) {
            std::vector<float> d (x.size(), 0.0f);
            for (size_t k = 2; k < x.size(); ++k) d[k] = x[k] - 2.0f * x[k - 1] + x[k - 2];
            return d;
        };
        const auto masterEdges = edges (excerpts[(size_t) master]);
        parallelFor ((size_t) n, [&] (size_t i) {
            auto& t = list[i];
            t.offset = 0;
            t.offsetKnown = false;
            if ((int) i == master || ! active[i]) return;
            // a reverb / delay return is a late copy of other sounds by nature: never "aligned"
            if (t.role == Role::Return) { t.offsetKnown = true; return; }
            double strength = 0, atZero = 0;
            const int lag = bestLag (masterEdges, edges (excerpts[i]), maxLag, strength, atZero);
            double rawStrength = 0, rawAtZero = 0;
            const int rawLag = bestLag (excerpts[(size_t) master], excerpts[i], maxLag, rawStrength, rawAtZero);
            if (std::abs (strength) < 0.03 && std::abs (rawStrength) < 0.05) return;   // too little of it in the master to tell
            // known only when both comparisons point the same way (both no shift, or the same shift)
            if (std::abs (lag - rawLag) > 1) return;
            t.offsetKnown = true;
            // b late by `lag` -> shift the track by -lag (in project samples): only when the sharp (attacks) and the
            // plain comparison agree, and the shift is clearly better than no shift
            if (lag != 0 && std::abs (lag - rawLag) <= 1 && std::abs (strength) > 1.2 * std::abs (atZero) && std::abs (rawStrength) > std::abs (rawAtZero))
                t.offset = (int) std::lround (-(double) lag * (double) rate / excerptRate);
        }, {});
        // plugin delay compensation delays every track that goes straight to the master by the same amount: when
        // most measured tracks agree on one shift, a track whose own measurement was vague (low notes, noise)
        // gets it too, if it fits that track at least as well as no shift
        std::map<int, int> votes;
        int measured = 0;
        for (int i = 0; i < n; ++i) if (list[(size_t) i].offsetKnown && list[(size_t) i].role != Role::Return) { ++measured; if (list[(size_t) i].offset != 0) ++votes[list[(size_t) i].offset]; }
        int common = 0, commonVotes = 0;
        for (const auto& [o, v] : votes) if (v > commonVotes) { common = o; commonVotes = v; }
        // neighbouring values (88 / 92) count for the same shift
        int near = 0;
        const int tolC = (int) std::lround (2.0 * rate / excerptRate);
        for (const auto& [o, v] : votes) if (std::abs (o - common) <= tolC) near += v;
        if (common != 0 && near >= 3 && near * 2 >= measured)
        {
            const int lagC = (int) std::lround (-(double) common * excerptRate / (double) rate);
            auto corrAt = [&] (const std::vector<float>& a, const std::vector<float>& b, int L) {
                double sum = 0;
                for (size_t k = 0; k < a.size(); ++k)
                {
                    const long j2 = (long) k + L;
                    if (j2 >= 0 && (size_t) j2 < b.size()) sum += (double) a[k] * b[(size_t) j2];
                }
                return sum;
            };
            parallelFor ((size_t) n, [&] (size_t i) {
                auto& t = list[i];
                if ((int) i == master || ! active[i] || t.role == Role::Return || t.offset != 0) return;
                // a track that clearly sits at 0 (both comparisons agree) stays there
                const auto& mx = excerpts[(size_t) master];
                const double c0 = corrAt (mx, excerpts[i], 0), cC = corrAt (mx, excerpts[i], lagC);
                if (cC > 0 && cC >= c0) { t.offset = common; t.offsetKnown = true; }
            }, {});
        }
    }

    // 1. what every track is made of (direct parts, checked both ways)
    std::map<int, std::vector<std::pair<int, double>>> members;
    std::map<int, double> explainedBy;
    std::vector<int> work;
    for (int jt : idx) if (jt != master && list[(size_t) jt].role != Role::Sidechain) work.push_back (jt);
    for (size_t x = 0; x < work.size(); ++x)
    {
        const int jt = work[x];
        if (progress) progress (0.98f + 0.02f * (float) x / (float) work.size(), "Finding buses");
        const auto f = fit (jt, candidatesFor (jt, {}, 14));
        explainedBy[jt] = f.explained;
        auto& mem = members[jt];
        for (const auto& [k, sh] : f.shares)
        {
            if (sh < memberShare) continue;
            // k really is inside j: k itself is (mostly) explained by j and j's other parts
            std::vector<int> back { jt };
            for (const auto& [k2, s2] : f.shares) if (k2 != k && s2 >= memberShare) back.push_back (k2);
            const double verify = fit (k, back).explained;
            if (std::getenv ("SG_DEBUG")) std::fprintf (stderr, "  %s <- %s share %.3f verify %.3f\n", list[(size_t) jt].name.c_str(), list[(size_t) k].name.c_str(), sh, verify);
            if (verify >= 0.45) mem.push_back ({ k, sh });
        }
        if (std::getenv ("SG_DEBUG")) std::fprintf (stderr, "%s explained %.3f\n", list[(size_t) jt].name.c_str(), f.explained);
    }
    // 2. direction. A bus can never sound earlier than what goes into it (plugin latency only adds up), and
    //    a part shows up as "made of" its parent (part = parent minus the other parts) - keep the direction
    //    with more parts.
    const int tol = (int) std::lround (2.0 * rate / excerptRate);   // two excerpt samples
    auto canContain = [&] (int j, int k) {
        const auto& a1 = list[(size_t) j];
        const auto& b1 = list[(size_t) k];
        if (! a1.offsetKnown || ! b1.offsetKnown) return true;
        return a1.offset <= b1.offset + tol;   // j (later or equal) can hold k
    };
    std::map<int, std::vector<int>> direct;
    for (auto& [j, mem] : members)
        for (const auto& [k, sh] : mem)
        {
            if (! canContain (j, k)) continue;
            const auto it = members.find (k);
            bool back = false;
            if (it != members.end())
                for (const auto& [k2, s2] : it->second) back = back || (k2 == j && canContain (k, j));
            if (back)
            {
                // both look like "made of" the other: the bus is the one its parts explain well (a part is only
                // half explained by its bus, the rest of the bus being other parts); then the one with more parts
                const double ej = explainedBy[j], ek = explainedBy[k];
                if (std::abs (ej - ek) >= 0.1) { if (ej < ek) continue; }
                else
                {
                    size_t mj = 0, mk = 0;
                    for (const auto& [x, y] : mem) mj += canContain (j, x) ? 1 : 0;
                    for (const auto& [x, y] : it->second) mk += canContain (k, x) ? 1 : 0;
                    if (mj < mk || (mj == mk && sh < 0.5)) continue;
                }
            }
            direct[j].push_back (k);
        }
    // 3. buses: two or more parts (or one, when the name says bus). Parts that are themselves parts of another
    //    part are left to that one (Leads Full holds the Sylenths; chordsnleads holds Leads Full, not the Sylenths).
    for (const auto& [j, parts] : direct)
    {
        auto& t = list[(size_t) j];
        std::set<int> sub;
        for (int k : parts)
        {
            const auto it = direct.find (k);
            // only a real sub-bus (well explained by its own parts) takes its parts away
            if (it != direct.end() && it->second.size() >= 2 && explainedBy[k] >= 0.7) for (int g : it->second) sub.insert (g);
        }
        std::vector<int> mm;
        for (int k : parts) if (! sub.count (k)) mm.push_back (k);
        const double ex = explainedBy[j];
        if ((mm.size() >= 2 && ex >= 0.7) || (t.role == Role::Bus && ! mm.empty() && ex >= 0.6))
        {
            t.role = Role::Bus;
            t.busMembers = mm;
        }
    }
    // safety net: a quiet plain track that is in no bus, but whose sound lives in one bus (with that bus's other
    // parts it is explained well) belongs to that bus
    for (int kt : work)
    {
        auto& t = list[(size_t) kt];
        if (t.role == Role::Bus) continue;
        bool inBus = false;
        for (const auto& b2 : list) for (int mbr : b2.busMembers) inBus = inBus || mbr == kt;
        if (inBus) continue;
        const auto cands = candidatesFor (kt, {}, 6);
        for (int jt : cands)
        {
            auto& bus = list[(size_t) jt];
            if (bus.role != Role::Bus || ! canContain (jt, kt)) continue;
            std::vector<int> back { jt };
            for (int mbr : bus.busMembers) back.push_back (mbr);
            auto withK = bus.busMembers;
            withK.push_back (kt);
            // k is mostly explained by the bus and its parts, and adding k explains more of the bus
            if (fit (kt, back).explained >= 0.4 && fit (jt, bus.busMembers).explained + 0.005 < fit (jt, withK).explained)
            {
                bus.busMembers.push_back (kt);
                break;
            }
        }
    }
    // 4. doubles: a plain track explained by exactly one other one, both ways
    for (int jt : work)
    {
        auto& t = list[(size_t) jt];
        if (t.role == Role::Bus || explainedBy[jt] < 0.9) continue;
        const auto cands = candidatesFor (jt, {}, 2);
        if (cands.empty()) continue;
        const int k = cands.front();
        if (list[(size_t) k].role == Role::Bus || list[(size_t) k].sameAs == jt) continue;
        if (fit (jt, { k }).explained < 0.9 || fit (k, { jt }).explained < 0.9) continue;
        t.sameAs = k;
    }
    for (auto& t : list)
        if (t.role == Role::Bus && t.busMembers.empty()) t.role = Role::Normal;   // nothing else plays it: a normal track
    // a "double" the master hears only once is a bus of one track: use one of them
    if (master >= 0)
        for (int jt : idx)
        {
            auto& t = list[(size_t) jt];
            if (t.sameAs < 0 || t.role != Role::Normal) continue;
            const auto f = fit (master, { jt });
            const auto g = fit (master, { t.sameAs });
            // the master holds this sound at about the level of one copy, not two: one of them is a bus of the other
            const auto both = fit (master, { jt, t.sameAs });
            (void) f; (void) g;
            double hOne = 0;
            for (const auto& [k, s] : both.shares) hOne += s;
            const double one = std::max (f.explained, g.explained);
            if (one > 0 && hOne <= one * 1.15)
            {
                t.role = Role::Bus;
                t.busMembers = { t.sameAs };
                t.sameAs = -1;
            }
        }

    excerpts.clear();
    excerpts.shrink_to_fit();
}

std::string StemProject::suggestedTitle() const
{
    std::vector<std::string> words;
    std::string cur;
    for (char c : name)
    {
        if (c == ' ' || c == '_') { if (! cur.empty()) words.push_back (cur); cur.clear(); }
        else cur += c;
    }
    if (! cur.empty()) words.push_back (cur);
    std::string out;
    for (size_t i = 0; i < words.size(); ++i)
    {
        const std::string w = words[i], lw = lower (w);
        const bool number = ! w.empty() && std::all_of (w.begin(), w.end(), [] (char c) { return std::isdigit ((unsigned char) c) || c == '.'; });
        if (lw == "bpm" || lw == "final" || lw == "master" || lw == "mixdown" || lw == "v1" || lw == "v2" || lw == "v3" || lw == "-") continue;
        if (lw.size() > 3 && lw.compare (lw.size() - 3, 3, "bpm") == 0 && std::isdigit ((unsigned char) lw[0])) continue;
        if (number && bpmFromName (w) > 0) continue;
        if (! keyFromName (w).empty()) continue;
        if ((lw == "minor" || lw == "major" || lw == "min" || lw == "maj") && i > 0) continue;
        out += (out.empty() ? "" : " ") + w;
    }
    return out.empty() ? name : out;
}

// ------------------------------------------------------------------------------------------------ resolve
void StemProject::resolve()
{
    const int n = (int) list.size();
    for (int i = 0; i < n; ++i)
    {
        auto& t = list[(size_t) i];
        t.busOf = -1;
        t.note.clear();
        t.include = true;
        if (! t.error.empty()) { t.include = false; t.note = "Can't use: " + t.error; }
        else if (i == master) { t.include = false; t.note = "Master: used to check that the stems add up to your mix"; }
        else if (t.role == Role::Silent) { t.include = false; t.note = "Silent: skipped"; }
        else if (t.role == Role::Sidechain) { t.include = false; t.note = "Sidechain trigger: it only ducks other tracks, so it is not exported"; }
        else if (t.role == Role::Duplicate) { t.include = false; t.note = "Second master/mix file: skipped"; }
    }

    // buses: leaves = the plain tracks a bus is made of
    std::function<void (int, std::set<int>&, int)> leaves = [&] (int b, std::set<int>& out, int depth) {
        if (depth > 8) return;
        for (int m : list[(size_t) b].busMembers)
        {
            if (list[(size_t) m].role == Role::Bus && ! list[(size_t) m].busMembers.empty()) leaves (m, out, depth + 1);
            else out.insert (m);
        }
    };
    std::vector<int> buses;
    for (int i = 0; i < n; ++i) if (list[(size_t) i].role == Role::Bus && list[(size_t) i].error.empty()) buses.push_back (i);
    std::map<int, std::set<int>> leafSets;
    for (int b : buses) leaves (b, leafSets[b], 0);
    std::sort (buses.begin(), buses.end(), [&] (int a, int b) { return leafSets[a].size() > leafSets[b].size(); });

    std::set<int> covered;   // leaves already played by a chosen bus
    for (int b : buses)
    {
        auto& bus = list[(size_t) b];
        const auto& ls = leafSets[b];
        // which kinds of sound the bus holds: a sub-bus with a clear name ("Leads Full") counts as that kind,
        // tracks with a vague name ("Sylenth1 #4", a guess from the sound) do not decide anything
        std::set<Stem> stems;
        std::function<void (int, int)> kinds = [&] (int node, int depth) {
            const auto& t = list[(size_t) node];
            if (t.userChangedStem) { if (t.stem != Stem::Unassigned) stems.insert (t.stem); return; }
            const bool clearName = t.nameInfo.guess.stem != Stem::Unassigned && t.nameInfo.guess.stem != Stem::Returns
                                   && t.nameInfo.guess.confidence >= 0.8f && t.nameInfo.alsoNamed.empty();
            if (t.role == Role::Bus && ! t.busMembers.empty() && depth < 8)
            {
                if (clearName && depth > 0) { stems.insert (t.nameInfo.guess.stem); return; }
                if (clearName) stems.insert (t.nameInfo.guess.stem);
                for (int mb : t.busMembers) kinds (mb, depth + 1);
                return;
            }
            if (t.stem != Stem::Unassigned && (t.learned || t.suggestion.confidence >= 0.8f)) stems.insert (t.stem);
        };
        if (bus.userChangedStem) stems.insert (bus.stem);
        else kinds (b, 0);
        std::string names;
        for (int mb : bus.busMembers) names += (names.empty() ? "" : ", ") + list[(size_t) mb].name;
        bool alreadyCovered = ! ls.empty();
        for (int l : ls) if (! covered.count (l)) alreadyCovered = false;

        if (alreadyCovered)
        {
            bus.include = false;
            bus.note = "Bus inside a bigger bus that is used: skipped";
        }
        else if (stems.size() <= 1)
        {
            // one kind of sound: keep the bus (with its processing), drop its tracks
            if (! stems.empty() && ! bus.userChangedStem) bus.stem = *stems.begin();
            bus.note = "Bus of " + names + ": used instead of its tracks, so its processing is kept";
            for (int l : ls)
            {
                covered.insert (l);
                auto& leaf = list[(size_t) l];
                if (leaf.include) { leaf.include = false; leaf.busOf = b; leaf.note = "Plays through bus \"" + bus.name + "\" (that one is used)"; }
            }
            // sub-buses of this bus (at any depth) are not needed either
            std::function<void (int, int)> subs = [&] (int node, int depth) {
                for (int mb : list[(size_t) node].busMembers)
                {
                    auto& sb = list[(size_t) mb];
                    if (sb.role != Role::Bus || depth > 8) continue;
                    sb.include = false; sb.busOf = b; sb.note = "Inside bus \"" + bus.name + "\": skipped";
                    subs (mb, depth + 1);
                }
            };
            subs (b, 0);
        }
        else
        {
            bus.include = false;
            bus.note = "Bus of different sounds (" + names + "): its tracks are used one by one; effects on the bus itself are not in the stems";
        }
    }

    for (int i = 0; i < n; ++i)
    {
        auto& t = list[(size_t) i];
        if (t.include && t.sameAs >= 0 && list[(size_t) t.sameAs].include)
            t.note = "Sounds the same as \"" + list[(size_t) t.sameAs].name + "\" - doubled on purpose? If not, switch one off";
        if (t.include && t.role == Role::Return && t.note.empty()) t.note = "Send effect (reverb / delay)";
        if (t.include && t.offset != 0 && t.note.empty() && rate > 0)
        {
            char b[96];
            std::snprintf (b, sizeof b, "Moved %.1f ms to line up with your master (plugin latency)", 1000.0 * t.offset / rate);
            t.note = b;
        }
        if (t.include && t.note.empty() && ! t.nameInfo.alsoNamed.empty() && ! t.userChangedStem)
        {
            std::string other;
            for (auto st : t.nameInfo.alsoNamed) other += (other.empty() ? "" : " / ") + std::string (stemShortName (st));
            t.note = "Also " + other + " on this mixer track? They share one insert, so they stay in one stem. "
                     "Give each its own mixer track in FL for separate stems";
        }
        if (t.userInclude.has_value())
        {
            const bool was = t.include;
            t.include = *t.userInclude && t.error.empty();
            if (was != t.include) t.note = t.include ? "Switched on by you" : "Switched off by you";
        }
        if (t.include && t.stem == Stem::Unassigned && t.note.empty()) t.note = "In no stem yet: choose one";
    }
}

void StemProject::setStem (int i, Stem s)
{
    if (i < 0 || i >= (int) list.size()) return;
    list[(size_t) i].stem = s;
    list[(size_t) i].userChangedStem = true;
    resolve();
}

void StemProject::setInclude (int i, std::optional<bool> inc)
{
    if (i < 0 || i >= (int) list.size()) return;
    list[(size_t) i].userInclude = inc;
    resolve();
}

void StemProject::setMaster (int i)
{
    if (master >= 0 && master < (int) list.size()) list[(size_t) master].role = Role::Normal;
    master = i >= 0 && i < (int) list.size() ? i : -1;
    if (master >= 0) list[(size_t) master].role = Role::Master;
    resolve();
}

std::vector<int> StemProject::unassigned() const
{
    std::vector<int> u;
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].include && list[(size_t) i].stem == Stem::Unassigned) u.push_back (i);
    return u;
}

// ------------------------------------------------------------------------------------------------ plan
Stem StemProject::effectiveStem (const Track& t, const Settings& s) const
{
    if (t.role != Role::Return) return t.stem;
    switch (s.sends)
    {
        case SendsMode::OwnStem: return Stem::Returns;
        case SendsMode::IntoFx: return Stem::FX;
        case SendsMode::PerStem: default: return t.stem == Stem::Unassigned ? Stem::Returns : t.stem;
    }
}

std::vector<PlannedStem> StemProject::makePlan (const Settings& s) const
{
    std::vector<OutputDef> outs = s.tmpl.outputs;
    if (s.kickAndBassTogether)
    {
        int k = -1, b = -1;
        for (int i = 0; i < (int) outs.size(); ++i)
        {
            const auto& st = outs[(size_t) i].stems;
            if (std::find (st.begin(), st.end(), Stem::Kick) != st.end()) k = i;
            if (std::find (st.begin(), st.end(), Stem::Bass) != st.end()) b = i;
        }
        if (k >= 0 && b >= 0 && k != b)
        {
            auto& ko = outs[(size_t) k];
            for (auto st : outs[(size_t) b].stems) ko.stems.push_back (st);
            ko.name = "KICK & BASS";
            ko.enabled = ko.enabled || outs[(size_t) b].enabled;
            outs.erase (outs.begin() + b);
        }
    }
    auto outputOf = [&] (Stem st) -> int {
        for (int i = 0; i < (int) outs.size(); ++i)
            for (auto x : outs[(size_t) i].stems) if (x == st) return i;
        // a category the template has no place for: sends and atmos go with the FX
        if (st == Stem::Returns || st == Stem::Atmos)
            for (int i = 0; i < (int) outs.size(); ++i)
                for (auto x : outs[(size_t) i].stems) if (x == Stem::FX) return i;
        return -1;
    };
    std::vector<PlannedStem> plan (outs.size());
    for (size_t i = 0; i < outs.size(); ++i)
    {
        plan[i].name = outs[i].name;
        plan[i].colour = outs[i].stems.empty() ? 0xffa020f0 : stemColour (outs[i].stems.front());
    }
    for (int i = 0; i < (int) list.size(); ++i)
    {
        const auto& t = list[(size_t) i];
        if (! t.include) continue;
        const Stem st = effectiveStem (t, s);
        if (st == Stem::Unassigned) continue;
        const int o = outputOf (st);
        if (o >= 0 && outs[(size_t) o].enabled) plan[(size_t) o].tracks.push_back (i);
    }
    plan.erase (std::remove_if (plan.begin(), plan.end(), [] (const PlannedStem& p) { return p.tracks.empty(); }), plan.end());
    return plan;
}

// ------------------------------------------------------------------------------------------------ names
std::string StemProject::sanitise (const std::string& in)
{
    std::string s;
    for (char c : in)
    {
        const unsigned char u = (unsigned char) c;
        if (u < 32 || std::string ("\\/:*?\"<>|").find (c) != std::string::npos) continue;
        s += c;
    }
    while (! s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    size_t a = 0;
    while (a < s.size() && s[a] == ' ') ++a;
    return s.substr (a);
}

std::string StemProject::fileName (const Settings& st, int number, const std::string& stem)
{
    char nn[16] = "";
    if (number > 0) std::snprintf (nn, sizeof nn, "%02d", std::min (number, 999));
    const std::map<std::string, std::string> fields = {
        { "{artist}", StemProject::sanitise (st.artist) }, { "{title}", StemProject::sanitise (st.title) }, { "{nn}", nn },
        { "{stem}", StemProject::sanitise (stem) }, { "{bpm}", bpmText (st.bpm) }, { "{key}", StemProject::sanitise (st.key) } };
    // segments split on " - "; a segment with an empty field is left out
    std::vector<std::string> segs;
    std::string pat = st.pattern.empty() ? Settings().pattern : st.pattern;
    for (size_t pos = 0;;)
    {
        const auto d = pat.find (" - ", pos);
        segs.push_back (pat.substr (pos, d == std::string::npos ? std::string::npos : d - pos));
        if (d == std::string::npos) break;
        pos = d + 3;
    }
    std::string out;
    for (auto seg : segs)
    {
        bool empty = false;
        for (const auto& [tok, val] : fields)
            for (size_t p; (p = seg.find (tok)) != std::string::npos;)
            {
                if (val.empty()) empty = true;
                seg.replace (p, tok.size(), val);
            }
        // "{nn} {stem}" with no number: just the stem
        while (! seg.empty() && seg.front() == ' ') seg.erase (seg.begin());
        while (! seg.empty() && seg.back() == ' ') seg.pop_back();
        if (seg.empty() || (empty && seg.find_first_not_of (' ') != std::string::npos && seg.find (stem) == std::string::npos)) continue;
        out += (out.empty() ? "" : " - ") + seg;
    }
    out = sanitise (out);
    return out.empty() ? sanitise (std::string (nn) + " " + stem) : out;
}

// ------------------------------------------------------------------------------------------------ export
ExportResult StemProject::exportStems (const Settings& s, Progress progress) const
{
    ExportResult r;
    const auto plan = makePlan (s);
    if (plan.empty()) { r.error = "Nothing to export: no track is in a stem."; return r; }
    if (rate <= 0 || frames == 0) { r.error = "No audio."; return r; }
    const size_t len = (size_t) frames;
    r.lengthSec = (double) len / rate;
    const bool align = s.alignToMaster && master >= 0;
    auto shiftOf = [&] (int ti) { return align ? list[(size_t) ti].offset : 0; };

    std::string base;
    {
        Settings b = s;
        b.pattern = "{artist} - {title}";
        base = fileName (b, 0, "");
        if (base.empty()) base = sanitise (name);
        if (base.empty()) base = "Stems";
        base += " - Stems";
    }
    std::error_code ec;
    const fs::path outDir = s.outputFolder.empty() ? folder : s.outputFolder;
    fs::create_directories (outDir, ec);
    r.wavFolder = uniquePath (outDir / fs::u8path (base));
    r.zipFile = uniquePath (outDir / fs::u8path (base + ".zip"));
    if (! fs::create_directories (r.wavFolder, ec)) { r.error = "Can't create the folder " + r.wavFolder.u8string(); return r; }

    std::vector<float> sumL (len, 0.0f), sumR (len, 0.0f), stL, stR;
    const bool wantNormal = s.headroom != Headroom::Minus6, wantHeadroom = s.headroom != Headroom::Off;
    const int steps = (int) plan.size() * (wantHeadroom ? 2 : 1) + 3;
    int step = 0;
    auto tick = [&] (const std::string& what) { return ! progress || progress ((float) step / (float) steps, what); };

    // headroom: one gain for all stems so that the full mix peaks at -6 dBFS (only ever down)
    float gain = 1.0f;
    fs::path headroomFolder;
    const std::string headroomName = "-6 dB headroom";
    if (wantHeadroom)
    {
        std::vector<float> mixL (len, 0.0f), mixR (len, 0.0f);
        for (const auto& p : plan)
        {
            if (! tick ("Measuring the peak of your mix")) { r.error = "Cancelled"; fs::remove_all (r.wavFolder, ec); return r; }
            for (int ti : p.tracks)
            {
                Audio a;
                std::string err;
                if (! readWav (list[(size_t) ti].file, a, err)) continue;
                addShifted (mixL, mixR, a, shiftOf (ti), len);
            }
            ++step;
        }
        double peak = 0;
        for (size_t i = 0; i < len; ++i) peak = std::max ({ peak, (double) std::abs (mixL[i]), (double) std::abs (mixR[i]) });
        r.mixPeakDb = toDb (peak);
        const double target = std::pow (10.0, -6.0 / 20.0);
        gain = peak > target ? (float) (target / peak) : 1.0f;
        r.headroomGainDb = toDb (gain);
        headroomFolder = wantNormal ? r.wavFolder / fs::u8path (headroomName) : r.wavFolder;
        if (wantNormal) fs::create_directories (headroomFolder, ec);
    }
    std::vector<float> scaledL, scaledR;

    std::vector<fs::path> written;
    std::vector<std::string> writtenNames;   // path inside the zip folder
    int number = 0;
    for (const auto& p : plan)
    {
        if (! tick ("Rendering " + p.name)) { r.error = "Cancelled"; fs::remove_all (r.wavFolder, ec); return r; }
        stL.assign (len, 0.0f);
        stR.assign (len, 0.0f);
        ExportedStem es;
        es.name = p.name;
        for (int ti : p.tracks)
        {
            const auto& t = list[(size_t) ti];
            Audio a;
            std::string err;
            if (! readWav (t.file, a, err)) { r.warnings.push_back ("Could not read " + t.name + ": " + err); continue; }
            addShifted (stL, stR, a, shiftOf (ti), len);
            es.tracks.push_back (t.name);
        }
        double peak = 0, ll = 0, rr = 0, lr = 0, side = 0;
        for (size_t i = 0; i < len; ++i)
        {
            peak = std::max ({ peak, (double) std::abs (stL[i]), (double) std::abs (stR[i]) });
            ll += (double) stL[i] * stL[i]; rr += (double) stR[i] * stR[i]; lr += (double) stL[i] * stR[i];
            const double sd = 0.5 * ((double) stL[i] - stR[i]);
            side += sd * sd;
            sumL[i] += stL[i]; sumR[i] += stR[i];
        }
        es.peakDb = toDb (peak);
        es.clipped = s.format == SampleFormat::Pcm24 && peak > 1.0;
        es.mono = ll > 0 && side < 1e-6 * (ll + rr);
        ++number;
        es.fileName = fileName (s, number, p.name) + ".wav";
        if (wantNormal)
        {
            const auto path = r.wavFolder / fs::u8path (es.fileName);
            WavWriter w;
            if (! w.open (path, rate, s.format) || ! w.write (stL.data(), stR.data(), len) || ! w.close())
            { r.error = "Writing " + es.fileName + " failed (disk full?)"; fs::remove_all (r.wavFolder, ec); return r; }
            if (es.clipped) r.warnings.push_back (p.name + " peaks at +" + fmtDb (es.peakDb) + ": it clips in 24-bit. Choose 32-bit float to keep it clean.");
            written.push_back (path);
            writtenNames.push_back (es.fileName);
        }
        if (wantHeadroom)
        {
            const std::string hn = fileName (s, number, p.name) + " (-6dB).wav";
            scaledL.resize (len); scaledR.resize (len);
            double hp = 0;
            for (size_t i = 0; i < len; ++i)
            {
                scaledL[i] = stL[i] * gain; scaledR[i] = stR[i] * gain;
                hp = std::max ({ hp, (double) std::abs (scaledL[i]), (double) std::abs (scaledR[i]) });
            }
            const auto path = headroomFolder / fs::u8path (hn);
            WavWriter w;
            if (! w.open (path, rate, s.format) || ! w.write (scaledL.data(), scaledR.data(), len) || ! w.close())
            { r.error = "Writing " + hn + " failed (disk full?)"; fs::remove_all (r.wavFolder, ec); return r; }
            if (! wantNormal)
            {
                es.fileName = hn;
                es.peakDb = toDb (hp);
                es.clipped = s.format == SampleFormat::Pcm24 && hp > 1.0;
                if (es.clipped) r.warnings.push_back (p.name + " still peaks at +" + fmtDb (es.peakDb) + " in the -6 dB version: choose 32-bit float.");
            }
            written.push_back (path);
            writtenNames.push_back (wantNormal ? headroomName + "/" + hn : hn);
            ++step;
        }
        r.stems.push_back (es);
        ++step;
    }
    stL.clear(); stL.shrink_to_fit(); stR.clear(); stR.shrink_to_fit();

    // master copy (ghostproduction)
    if (s.tmpl.includeMaster && master >= 0)
    {
        const auto& m = list[(size_t) master];
        const auto path = r.wavFolder / fs::u8path (fileName (s, 0, "MASTER") + ".wav");
        if (fs::copy_file (m.file, path, fs::copy_options::overwrite_existing, ec)) { written.push_back (path); writtenNames.push_back (path.filename().u8string()); }
        else r.warnings.push_back ("Could not copy the master file.");
    }

    // ---- sum check
    tick ("Checking the sum");
    {
        std::vector<float> refL (len, 0.0f), refR (len, 0.0f);
        bool haveRef = false;
        if (master >= 0)
        {
            Audio a;
            std::string err;
            if (readWav (list[(size_t) master].file, a, err))
            {
                for (size_t i = 0; i < std::min (len, a.frames()); ++i) { refL[i] = a.left[i]; refR[i] = a.right[i]; }
                haveRef = true;
            }
        }
        if (! haveRef)
        {
            // no master: everything that would have been in the mix (without the user's and template's choices)
            for (int i = 0; i < (int) list.size(); ++i)
            {
                const auto& t = list[(size_t) i];
                if (! t.error.empty() || i == master || t.role == Role::Silent || t.role == Role::Sidechain || t.role == Role::Duplicate) continue;
                if (t.role == Role::Bus || t.busOf >= 0)
                {
                    // count each sound once: a used bus instead of its tracks, or the tracks of a skipped bus
                    if (t.role == Role::Bus && ! t.include) continue;
                    if (t.busOf >= 0) continue;
                }
                Audio a;
                std::string err;
                if (! readWav (t.file, a, err)) continue;
                addShifted (refL, refR, a, shiftOf (i), len);
            }
        }
        double eRef = 0, eRes = 0, eSum = 0, cross = 0;
        for (size_t i = 0; i < len; ++i)
        {
            const double dl = (double) refL[i] - sumL[i], dr = (double) refR[i] - sumR[i];
            eRef += (double) refL[i] * refL[i] + (double) refR[i] * refR[i];
            eSum += (double) sumL[i] * sumL[i] + (double) sumR[i] * sumR[i];
            cross += (double) refL[i] * sumL[i] + (double) refR[i] * sumR[i];
            eRes += dl * dl + dr * dr;
        }
        auto& sc = r.sum;
        const double coherent = haveRef ? coherentShare (refL, refR, sumL, sumR, rate) : 1.0;
        sc.differenceDb = eRef > 0 ? (float) (10.0 * std::log10 (std::max (eRes, 1e-20) / eRef)) : 0.0f;
        sc.correlation = eRef > 0 && eSum > 0 ? (float) (cross / std::sqrt (eRef * eSum)) : 0.0f;

        // what is left out (plays, but is in no exported stem), loudest first
        std::set<int> exported;
        for (const auto& ps : plan) for (int ti : ps.tracks) exported.insert (ti);
        std::vector<std::pair<double, std::string>> left;
        for (int i = 0; i < (int) list.size(); ++i)
        {
            const auto& t = list[(size_t) i];
            if (exported.count (i) || i == master || ! t.error.empty() || t.role == Role::Silent || t.role == Role::Sidechain
                || t.role == Role::Duplicate || t.busOf >= 0 || (t.role == Role::Bus && ! t.include)) continue;
            left.push_back ({ t.features.rmsDb + 10.0 * std::log10 (std::max (1e-3f, t.features.activeRatio)), t.name });
        }
        bool disabled = false;
        for (const auto& o : s.tmpl.outputs) if (! o.enabled) disabled = true;
        std::sort (left.rbegin(), left.rend());
        const std::string vs = haveRef ? "your master" : "all playing tracks";
        if (sc.differenceDb <= -40.0f)
        {
            sc.verdict = haveRef ? SumCheck::Verdict::Perfect : SumCheck::Verdict::NoMaster;
            sc.text = "All stems together = " + vs + " (difference " + fmtDb (sc.differenceDb) + "). Nothing missing, nothing doubled.";
        }
        else if (haveRef && (sc.correlation >= 0.97f || coherent >= 0.9) && left.empty())
        {
            sc.verdict = SumCheck::Verdict::MasterProcessed;
            sc.text = "The stems add up to your master (match " + std::to_string ((int) std::lround (std::max ((double) sc.correlation, coherent) * 100)) + "%). "
                      "They are not bit-identical because the master has its own processing (limiter / EQ on the master channel).";
        }
        else
        {
            sc.verdict = SumCheck::Verdict::Mismatch;
            sc.text = "The stems do not add up to " + vs + " (difference " + fmtDb (sc.differenceDb) + ").";
            if (! left.empty())
            {
                sc.text += " Not in any stem:";
                for (size_t i = 0; i < std::min<size_t> (3, left.size()); ++i) sc.text += (i ? ", " : " ") + left[i].second;
                sc.text += ".";
            }
            if (disabled) sc.text += " Some stems are switched off in the template.";
            if (haveRef && left.empty() && ! disabled)
            {
                // where: per 5 s, low end (< ~150 Hz) and the rest, master against the stems
                auto lowpass = [&] (const std::vector<float>& L, const std::vector<float>& R) {
                    std::vector<float> o (len);
                    const float a = 1.0f - std::exp (-2.0f * 3.14159265f * 150.0f / (float) rate);
                    float y1 = 0, y2 = 0;
                    for (size_t i = 0; i < len; ++i) { y1 += a * (0.5f * (L[i] + R[i]) - y1); y2 += a * (y1 - y2); o[i] = y2; }
                    return o;
                };
                const auto ml = lowpass (refL, refR), sl = lowpass (sumL, sumR);
                const size_t seg = (size_t) rate * 5;
                std::vector<std::pair<double, double>> lowGaps, highGaps;
                for (size_t s0 = 0; s0 + seg <= len; s0 += seg)
                {
                    double em = 0, es = 0, hm = 0, hs = 0;
                    for (size_t i = s0; i < s0 + seg; ++i)
                    {
                        em += (double) ml[i] * ml[i]; es += (double) sl[i] * sl[i];
                        const double mh = 0.5 * (refL[i] + refR[i]) - ml[i], sh = 0.5 * (sumL[i] + sumR[i]) - sl[i];
                        hm += mh * mh; hs += sh * sh;
                    }
                    const double t0 = (double) s0 / rate, t1 = t0 + 5.0;
                    auto add = [] (std::vector<std::pair<double, double>>& g, double a1, double b1) {
                        if (! g.empty() && std::abs (g.back().second - a1) < 0.01) g.back().second = b1; else g.push_back ({ a1, b1 });
                    };
                    if (em > 1e-4 * seg && em > 4.0 * es) add (lowGaps, t0, t1);   // master 6 dB+ more low end
                    if (hm > 1e-4 * seg && hm > 4.0 * hs) add (highGaps, t0, t1);
                }
                auto ranges = [] (const std::vector<std::pair<double, double>>& g) {
                    std::string out;
                    for (size_t i = 0; i < g.size() && i < 4; ++i) out += (i ? ", " : "") + fmtTime (g[i].first) + "-" + fmtTime (g[i].second);
                    return out;
                };
                if (! lowGaps.empty())
                    sc.text += " The low end (kick / bass) of your master is missing from the tracks around " + ranges (lowGaps) +
                               ": a kick or bass that goes straight to the Master in FL Studio? Give it its own mixer track and export again.";
                else if (! highGaps.empty())
                    sc.text += " Part of your master is missing from the tracks around " + ranges (highGaps) +
                               ": channels that go straight to the Master in FL Studio? Route them to a mixer track and export again.";
                else
                    sc.text += " Part of your master may be in none of the tracks (channels that go straight to the Master in FL Studio?), "
                               "or the master has its own processing (limiter / clipper / EQ on the master channel).";
            }
            int doubles = 0;
            for (const auto& t : list) if (t.include && t.sameAs >= 0 && list[(size_t) t.sameAs].include) ++doubles;
            if (doubles > 0) sc.text += " Some tracks sound the same as another track: check for doubles.";
        }
        if (! haveRef) sc.verdict = sc.verdict == SumCheck::Verdict::Mismatch ? SumCheck::Verdict::Mismatch : SumCheck::Verdict::NoMaster;
    }
    ++step;

    // ---- info.txt
    {
        std::ostringstream o;
        o << "STEMS - " << (s.artist.empty() ? "" : s.artist + " - ") << (s.title.empty() ? name : s.title) << "\n";
        o << "============================================================\n";
        if (s.bpm > 0) o << "BPM:          " << bpmText (s.bpm) << "\n";
        if (! s.key.empty()) o << "Key:          " << s.key << "\n";
        o << "Length:       " << fmtTime (r.lengthSec) << "  (every stem starts at 0:00 and has the same length)\n";
        o << "Format:       WAV, " << (s.format == SampleFormat::Pcm24 ? "24-bit" : "32-bit float") << ", " << rate << " Hz, stereo\n";
        o << "Template:     " << s.tmpl.name << (s.kickAndBassTogether ? " (kick and bass together)" : "") << "\n";
        if (align)
        {
            int moved = 0, most = 0;
            for (const auto& e2 : plan) for (int ti : e2.tracks) if (list[(size_t) ti].offset != 0) { ++moved; most = std::max (most, std::abs (list[(size_t) ti].offset)); }
            if (moved > 0)
            {
                char b[160];
                std::snprintf (b, sizeof b, "Timing:       %d track(s) moved up to %.1f ms to line up with the master (plugin latency in FL Studio)\n", moved, 1000.0 * most / rate);
                o << b;
            }
        }
        if (wantHeadroom)
        {
            o << "Headroom:     " << (wantNormal ? "folder \"" + headroomName + "\": " : "") << "every stem " << fmtDb (r.headroomGainDb)
              << ", so the full mix peaks at " << fmtDb (r.mixPeakDb + r.headroomGainDb) << " (it peaked at " << fmtDb (r.mixPeakDb) << ")";
            if (r.headroomGainDb == 0.0f) o << " - already had 6 dB headroom, nothing changed";
            o << "\n";
        }
        o << "\n";
        o << "STEMS\n";
        for (const auto& e : r.stems)
        {
            o << "  " << e.fileName << "\n      peak " << fmtDb (e.peakDb) << (e.mono ? ", mono" : "") << (e.clipped ? ", CLIPS" : "") << "\n      from: ";
            for (size_t i = 0; i < e.tracks.size(); ++i) o << (i ? ", " : "") << e.tracks[i];
            o << "\n";
        }
        if (s.tmpl.includeMaster && master >= 0) o << "  " << fileName (s, 0, "MASTER") << ".wav  (the full master)\n";
        o << "\nSUM CHECK\n  " << r.sum.text << "\n";
        if (! r.warnings.empty())
        {
            o << "\nNOTES\n";
            for (const auto& w : r.warnings) o << "  - " << w << "\n";
        }
        o << "\nMade with Stems Generator by EPH SAMPLES - www.ephoric.nl\n";
        r.info = o.str();
    }

    // ---- zip
    if (! tick ("Packing the zip")) { r.error = "Cancelled"; fs::remove_all (r.wavFolder, ec); return r; }
    ZipWriter z;
    const std::string inZip = base + "/";
    bool ok = z.open (r.zipFile);
    for (size_t i = 0; i < written.size(); ++i)
        ok = ok && z.addFile (written[i], inZip + writtenNames[i]);
    ok = ok && z.addText (r.info, inZip + "info.txt");
    ok = ok && z.close();
    if (! ok)
    {
        r.error = z.error().empty() ? "Packing the zip failed" : z.error();
        fs::remove (r.zipFile, ec);
        return r;
    }
    if (! s.keepWavFolder) { fs::remove_all (r.wavFolder, ec); r.wavFolder.clear(); }
    else
    {
        std::ofstream info (r.wavFolder / "info.txt", std::ios::binary);
        info << r.info;
    }
    ++step;
    if (progress) progress (1.0f, "Done");
    r.ok = true;
    return r;
}
} // namespace sg
