// Command-line Stems Generator: scan a folder of exported mixer tracks, show what it found, export the stems zip.
//   sg_cli <folder> [--template <0..4>] [--kick-bass] [--float] [--sends perstem|own|fx] [--out <folder>]
//          [--artist <name>] [--title <name>] [--keep] [--scan-only]
#include "../Source/engine/StemProject.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

using namespace sg;

int main (int argc, char** argv)
{
    if (argc < 2) { std::printf ("usage: sg_cli <folder> [options]\n"); return 1; }
    Settings s;
    bool scanOnly = false;
    const auto templates = builtInTemplates();
    for (int i = 2; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&] { return i + 1 < argc ? std::string (argv[++i]) : std::string(); };
        if (a == "--template") s.tmpl = templates[(size_t) std::clamp (std::atoi (next().c_str()), 0, (int) templates.size() - 1)];
        else if (a == "--kick-bass") s.kickAndBassTogether = true;
        else if (a == "--float") s.format = SampleFormat::Float32;
        else if (a == "--sends") { const auto m = next(); s.sends = m == "own" ? SendsMode::OwnStem : m == "fx" ? SendsMode::IntoFx : SendsMode::PerStem; }
        else if (a == "--out") s.outputFolder = fs::u8path (next());
        else if (a == "--artist") s.artist = next();
        else if (a == "--title") s.title = next();
        else if (a == "--keep") s.keepWavFolder = true;
        else if (a == "--scan-only") scanOnly = true;
    }

    StemProject p;
    if (! p.scanFolder (fs::u8path (argv[1]), nullptr, [] (float, const std::string&) { return true; }))
    {
        for (const auto& w : p.scanWarnings()) std::printf ("%s\n", w.c_str());
        return 2;
    }
    std::printf ("project \"%s\"  %d Hz  %.1f s  BPM %.1f  key %s\n", p.projectName().c_str(), p.sampleRate(), p.lengthSec(),
                 p.detectedBpm(), p.detectedKey().empty() ? "?" : p.detectedKey().c_str());
    for (size_t i = 0; i < p.tracks().size(); ++i)
    {
        const auto& t = p.tracks()[i];
        const auto& f = t.features;
        std::printf ("%-3s %-14s %-16s %3d%% %-12s off%5d | %-40s | pk %5.1f act %.2f c %5.0f fl %.2f on %4.1f pc %.2f w %.2f lr %.2f ton %.2f sp %.2f | %s\n",
                     t.include ? "ON" : "-", t.name.c_str(), stemName (t.stem), (int) (t.suggestion.confidence * 100),
                     roleName (t.role), t.offset, t.suggestion.reason.c_str(), f.peakDb, f.activeRatio, f.centroidHz, f.flatness, f.onsetRate,
                     f.percussive, f.width, f.lrCorrelation, f.tonalStrength, f.centroidSpread, t.note.c_str());
        if (! t.busMembers.empty()) { std::printf ("      members:"); for (int m : t.busMembers) std::printf (" [%s]", p.tracks()[(size_t) m].name.c_str()); std::printf ("\n"); }
    }
    for (const auto& w : p.scanWarnings()) std::printf ("note: %s\n", w.c_str());
    if (scanOnly) return 0;

    if (s.artist.empty()) s.artist = "Ephoric";
    if (s.title.empty()) s.title = p.projectName();
    s.bpm = p.detectedBpm();
    s.key = p.detectedKey();
    std::printf ("\nplan (%s):\n", s.tmpl.name.c_str());
    for (const auto& ps : p.makePlan (s))
    {
        std::printf ("  %-16s <-", ps.name.c_str());
        for (int ti : ps.tracks) std::printf (" %s", p.tracks()[(size_t) ti].name.c_str());
        std::printf ("\n");
    }
    const auto r = p.exportStems (s, [] (float f, const std::string& w) { std::fprintf (stderr, "\r%3d%% %-40s", (int) (f * 100), w.c_str()); return true; });
    std::fprintf (stderr, "\n");
    if (! r.ok) { std::printf ("EXPORT FAILED: %s\n", r.error.c_str()); return 3; }
    std::printf ("\nzip: %s\n\n%s", r.zipFile.u8string().c_str(), r.info.c_str());
    return 0;
}
