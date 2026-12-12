#include "StemProject.h"

#include <algorithm>
#include <cctype>
#include <cmath>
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

/** min |y - X a|^2, a >= 0, from the Gram matrix; coordinate descent. Returns a. */
std::vector<double> nnls (const std::vector<std::vector<double>>& G, const std::vector<double>& b)
{
    const size_t n = b.size();
    std::vector<double> a (n, 0.0), grad (b);   // grad = b - G a
    for (int sweep = 0; sweep < 300; ++sweep)
    {
        double change = 0;
        for (size_t k = 0; k < n; ++k)
        {
            if (G[k][k] <= 0) continue;
            const double next = std::max (0.0, a[k] + grad[k] / G[k][k]);
            const double d = next - a[k];
            if (d == 0) continue;
            for (size_t m = 0; m < n; ++m) grad[m] -= G[m][k] * d;
            a[k] = next;
            change = std::max (change, std::abs (d));
        }
        if (change < 1e-6) break;
    }
    return a;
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
            if (best < 1000 && pick > 0) break;   // nothing new to hear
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
    return true;
}

void StemProject::detectRelations (const Progress& progress)
{
    const int n = (int) list.size();
    std::vector<double> energy ((size_t) n, 0.0);
    std::vector<bool> active ((size_t) n, false);
    const double minEnergy = excerptRate * excerptWindow * 1e-7;   // ~ -70 dBFS RMS
    for (int i = 0; i < n; ++i)
    {
        if (excerpts[(size_t) i].empty()) continue;
        energy[(size_t) i] = dot (excerpts[(size_t) i], excerpts[(size_t) i]);
        active[(size_t) i] = energy[(size_t) i] > minEnergy && list[(size_t) i].role != Role::Silent;
    }
    // all pair products once
    std::vector<std::vector<double>> P ((size_t) n, std::vector<double> ((size_t) n, 0.0));
    parallelFor ((size_t) n, [&] (size_t ui) {
        const int i = (int) ui;
        if (! active[ui]) return;
        P[ui][ui] = energy[ui];
        for (int j = i + 1; j < n; ++j)
            if (active[(size_t) j]) P[ui][(size_t) j] = dot (excerpts[ui], excerpts[(size_t) j]);
    }, {});
    for (int i = 0; i < n; ++i) for (int j = i + 1; j < n; ++j) P[(size_t) j][(size_t) i] = P[(size_t) i][(size_t) j];
    int activeCount = 0;
    for (int i = 0; i < n; ++i) if (active[(size_t) i] && i != master) ++activeCount;

    struct Fit { double explained = 0; std::vector<int> members; };
    auto fitOf = [&] (int j) {
        Fit f;
        std::vector<std::pair<double, int>> cands;
        for (int k = 0; k < n; ++k)
        {
            if (k == j || ! active[(size_t) k] || k == master) continue;
            const double cosv = P[(size_t) k][(size_t) j] / std::sqrt (energy[(size_t) k] * energy[(size_t) j]);
            if (cosv > 0.03) cands.push_back ({ cosv, k });
        }
        std::sort (cands.rbegin(), cands.rend());
        if (cands.size() > 32) cands.resize (32);
        if (cands.empty()) return f;
        const size_t m = cands.size();
        std::vector<std::vector<double>> G (m, std::vector<double> (m));
        std::vector<double> b (m);
        for (size_t x = 0; x < m; ++x)
        {
            b[x] = P[(size_t) cands[x].second][(size_t) j];
            for (size_t y = 0; y < m; ++y) G[x][y] = P[(size_t) cands[x].second][(size_t) cands[y].second];
        }
        const auto a = nnls (G, b);
        double aGa = 0, ba = 0;
        for (size_t x = 0; x < m; ++x)
        {
            ba += b[x] * a[x];
            for (size_t y = 0; y < m; ++y) aGa += a[x] * G[x][y] * a[y];
        }
        const double residual = std::max (0.0, energy[(size_t) j] - 2 * ba + aGa);
        f.explained = 1.0 - residual / energy[(size_t) j];
        for (size_t x = 0; x < m; ++x)
            // a real part of j: played at a sensible gain and not lost in rounding (quiet hats in a loud drum bus count)
            if (a[x] >= 0.2 && a[x] * a[x] * G[x][x] >= 0.002 * energy[(size_t) j]) f.members.push_back (cands[x].second);
        return f;
    };

    // a master without "master" in its name: the loudest track that is made of (nearly) everything:
    // at least 4 kinds of sound, low end (kick or bass) and something on top
    if (master < 0)
    {
        int best = -1;
        for (int j = 0; j < n; ++j)
        {
            if (! active[(size_t) j] || list[(size_t) j].role != Role::Normal) continue;
            const auto f = fitOf (j);
            if (f.explained < 0.85 || f.members.size() < 4) continue;
            std::set<Stem> kinds;
            for (int m : f.members) kinds.insert (list[(size_t) m].stem);
            const bool low = kinds.count (Stem::Kick) || kinds.count (Stem::Bass);
            bool top = false;
            for (auto k : kinds) top = top || (k != Stem::Kick && k != Stem::Bass && k != Stem::Perc && k != Stem::Hats && k != Stem::Claps && k != Stem::Unassigned);
            if (kinds.size() < 4 || ! low || ! top) continue;
            if (best < 0 || energy[(size_t) j] > energy[(size_t) best]) best = j;
        }
        if (best >= 0)
        {
            master = best;
            list[(size_t) best].role = Role::Master;
            warnings.push_back ("\"" + list[(size_t) best].name + "\" sounds like the full mix: used as the master for the sum check.");
            activeCount = 0;
            for (int i = 0; i < n; ++i) if (active[(size_t) i] && i != master) ++activeCount;
        }
    }

    // how much of the master the tracks explain: what is missing goes straight to the Master in FL
    coverage = -1;
    if (master >= 0 && master < n && active[(size_t) master])
    {
        coverage = std::clamp (fitOf (master).explained, 0.0, 1.0);
        if (coverage < 0.93)
        {
            const int pct = (int) std::lround ((1.0 - coverage) * 100.0);
            warnings.push_back ("About " + std::to_string (std::max (pct, 1)) + "% of your master is in none of the exported tracks: "
                                "probably channels that go straight to the Master in FL Studio. Route them to a mixer track "
                                "(Channel Rack: select them, click a free mixer track, Ctrl+Shift+L) and export again.");
        }
    }

    for (int j = 0; j < n; ++j)
    {
        if (progress) progress (0.95f + 0.05f * (float) j / (float) std::max (1, n), "Finding buses");
        auto& t = list[(size_t) j];
        if (! active[(size_t) j] || j == master || t.role == Role::Sidechain) continue;
        const auto f = fitOf (j);
        if (f.explained < 0.8 || f.members.empty()) continue;
        if (f.members.size() >= 2 || t.role == Role::Bus)
        {
            t.role = Role::Bus;
            t.busMembers = f.members;
        }
        else if (f.members.size() == 1)
        {
            const int k = f.members[0];
            // the same audio twice (a copied track): both ways near-identical, not a track inside a bigger bus
            const double cosv = P[(size_t) j][(size_t) k] / std::sqrt (energy[(size_t) j] * energy[(size_t) k]);
            if (cosv >= 0.97 && list[(size_t) k].sameAs != j) t.sameAs = k;
        }
    }
    // a single-member "duplicate" of a track that is itself called a bus, or a "bus" whose fit found nothing:
    for (auto& t : list)
        if (t.role == Role::Bus && t.busMembers.empty()) t.role = Role::Normal;   // nothing else plays it: a normal track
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
        std::set<Stem> stems;
        for (int l : ls) if (list[(size_t) l].stem != Stem::Unassigned) stems.insert (list[(size_t) l].stem);
        std::string names;
        for (int l : ls) names += (names.empty() ? "" : ", ") + list[(size_t) l].name;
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
            // sub-buses of this bus are not needed either
            for (int m : bus.busMembers)
                if (list[(size_t) m].role == Role::Bus) { list[(size_t) m].include = false; list[(size_t) m].busOf = b; list[(size_t) m].note = "Inside bus \"" + bus.name + "\": skipped"; }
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
                for (size_t i = 0; i < std::min (len, a.frames()); ++i) { mixL[i] += a.left[i]; mixR[i] += a.right[i]; }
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
            const size_t n = std::min (len, a.frames());
            for (size_t i = 0; i < n; ++i) { stL[i] += a.left[i]; stR[i] += a.right[i]; }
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
                for (size_t k = 0; k < std::min (len, a.frames()); ++k) { refL[k] += a.left[k]; refR[k] += a.right[k]; }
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
        else if (haveRef && sc.correlation >= 0.97f && left.empty())
        {
            sc.verdict = SumCheck::Verdict::MasterProcessed;
            sc.text = "The stems add up to your master (match " + std::to_string ((int) std::lround (sc.correlation * 100)) + "%). "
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
                sc.text += " Part of your master is in none of the exported tracks: channels that go straight to the Master in FL Studio? "
                           "Route them to a mixer track and export again.";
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
