#pragma once
// The project: the exported tracks of one song (FL Studio "Split mixer tracks"), what each one is, and how they
// become stems. Pure C++17; the app and the command-line tool both drive this.
//
// 1. scan()      reads every WAV once: analysis, name + sound guess, silent / master / bus / duplicate detection,
//                BPM + key.
// 2. the user corrects stems in the review list (setStem / setInclude); resolve() re-applies the bus logic.
// 3. makePlan()  which tracks go into which output stem for the chosen template.
// 4. exportStems() renders every stem (same length, same start), checks the sum against the master, writes
//                info.txt and packs everything in one zip.
#include "Classifier.h"
#include "Zip.h"

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace sg
{
/** Return false to cancel. */
using Progress = std::function<bool (float fraction, const std::string& what)>;

struct Track
{
    fs::path file;
    std::string name;                // track name (file name without the project prefix)
    WavInfo info;
    std::string error;               // could not be read
    Features features;
    NameInfo nameInfo;
    Guess sound, suggestion;
    bool learned = false;            // suggestion came from the user's earlier corrections

    Role role = Role::Normal;
    Stem stem = Stem::Unassigned;    // current choice (suggestion, or the user's)
    bool userChangedStem = false;
    std::optional<bool> userInclude; // the user's override of `include`
    bool include = false;            // goes into a stem (after resolve())

    std::vector<int> busMembers;     // for a bus: the exported tracks it is made of
    int busOf = -1;                  // this track is played by bus busOf (whose sound is used instead)
    int sameAs = -1;                 // practically the same audio as this track
    int offset = 0;                  // samples to shift this track by to line up with the master (plugin latency)
    bool offsetKnown = false;        // the track is clearly in the master, so `offset` was measured
    std::string note;                // why it is in / out, for the UI
};

enum class SendsMode { PerStem, OwnStem, IntoFx };
/** Headroom for sites / labels that want "-6 dB": one gain for every stem, so the full mix peaks at -6 dBFS
    (never louder than produced; the balance between the stems stays exactly the same). */
enum class Headroom { Off, Minus6, Both };

struct OutputDef
{
    std::string name;                // "DRUMS"
    std::vector<Stem> stems;         // which categories go in
    bool enabled = true;
};

struct Template
{
    std::string name;
    std::vector<OutputDef> outputs;
    bool includeMaster = false;      // also put the master WAV in the zip (ghostproduction)
    std::string serialise() const;
    static std::optional<Template> deserialise (const std::string& text);
};

/** Full, Label delivery, DJ edit, Ghostproduction, Remix pack. */
std::vector<Template> builtInTemplates();

struct Settings
{
    Template tmpl = builtInTemplates().front();
    bool kickAndBassTogether = false;
    SendsMode sends = SendsMode::PerStem;
    SampleFormat format = SampleFormat::Pcm24;
    std::string artist, title, key;
    double bpm = 0;
    std::string pattern = "{artist} - {title} - {nn} {stem} - {bpm} BPM - {key}";
    fs::path outputFolder;           // empty: next to the tracks
    bool keepWavFolder = false;      // keep the loose WAVs next to the zip
    Headroom headroom = Headroom::Off;
    bool alignToMaster = true;       // shift tracks by the latency measured against the master
};

struct PlannedStem
{
    std::string name;
    uint32_t colour = 0;
    std::vector<int> tracks;
};

struct SumCheck
{
    enum class Verdict { Perfect, MasterProcessed, Mismatch, NoMaster };
    Verdict verdict = Verdict::NoMaster;
    float differenceDb = 0;          // residual vs reference, dB under the reference
    float correlation = 0;
    std::string text;
};

struct ExportedStem { std::string name, fileName; float peakDb = -200; bool clipped = false, mono = false; std::vector<std::string> tracks; };

struct ExportResult
{
    bool ok = false;
    std::string error;
    fs::path zipFile, wavFolder;
    std::vector<ExportedStem> stems;
    SumCheck sum;
    std::vector<std::string> warnings;
    std::string info;                // the info.txt text
    double lengthSec = 0;
    float mixPeakDb = -200;          // peak of all exported stems together
    float headroomGainDb = 0;        // gain of the -6 dB version (0 when not made)
};

class StemProject
{
public:
    /** Every .wav in a folder (not recursive), or a list of files. */
    bool scanFolder (const fs::path& folder, const LearnedNames* learned = nullptr, Progress progress = {});
    bool scanFiles (const std::vector<fs::path>& files, const LearnedNames* learned = nullptr, Progress progress = {});

    std::vector<Track>& tracks() { return list; }
    const std::vector<Track>& tracks() const { return list; }
    int masterIndex() const { return master; }
    int sampleRate() const { return rate; }
    double lengthSec() const { return rate > 0 ? (double) frames / rate : 0.0; }
    double detectedBpm() const { return bpm; }
    const std::string& detectedKey() const { return key; }
    const std::string& projectName() const { return name; }
    /** The project name without BPM / key / "final" clutter: "Night Rave 150BPM F#m" -> "Night Rave". */
    std::string suggestedTitle() const;
    const fs::path& sourceFolder() const { return folder; }
    const std::vector<std::string>& scanWarnings() const { return warnings; }
    /** Share of the master that the exported tracks explain (1 = all of it; -1 = no master). Below ~0.93 part of
        the song is routed straight to the Master in FL Studio and is in no track. */
    double masterCoverage() const { return coverage; }

    void setStem (int track, Stem s);              // user choice; re-resolves
    void setInclude (int track, std::optional<bool> include);
    void setMaster (int track);                    // -1 = none
    /** Re-applies bus / duplicate / role logic and the user's overrides to `include` and `note`. */
    void resolve();

    /** Tracks that play but are in no stem (and are not a bus/master/silent): shown as a warning. */
    std::vector<int> unassigned() const;

    std::vector<PlannedStem> makePlan (const Settings& s) const;
    ExportResult exportStems (const Settings& s, Progress progress = {}) const;

    /** "Artist - Title - 01 KICK - 150 BPM - F#m" (segments with an empty field are left out). */
    static std::string fileName (const Settings& s, int number, const std::string& stem);
    static std::string sanitise (const std::string& fileName);

private:
    bool analyseAll (const LearnedNames* learned, const Progress& progress);
    void detectRelations (const Progress& progress);
    Stem effectiveStem (const Track& t, const Settings& s) const;

    std::vector<Track> list;
    std::vector<std::vector<float>> excerpts;
    int master = -1, rate = 0;
    uint64_t frames = 0;
    double bpm = 0;
    std::string key, name;
    fs::path folder;
    std::vector<std::string> warnings;
    double coverage = -1;
};
} // namespace sg
