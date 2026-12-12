#pragma once
// Which stem a track belongs to: first from its name (hard dance vocabulary, English + Dutch), then from its sound.
// Names also reveal a track's role: master, bus/group, send/return (reverb, delay), sidechain trigger.
#include "Analysis.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace sg
{
enum class Stem : int
{
    Kick, Bass, Perc, Hats, Claps, Leads, Screeches, Chords, Pads, Piano, Vocals, FX, Atmos, Returns,
    Count,
    Unassigned = 100
};
constexpr int numStems = (int) Stem::Count;

const char* stemName (Stem s);          // "KICK", "HATS & CYMBALS", ... "UNASSIGNED"
const char* stemShortName (Stem s);     // one word for file names: "KICK", "HATS", ...
uint32_t stemColour (Stem s);           // 0xAARRGGBB
Stem stemFromName (const std::string& shortOrLongName);   // inverse of the two above; Unassigned when unknown

enum class Role : int
{
    Normal,     // an instrument track
    Master,     // the master / full mix: used for the sum check, never inside a stem
    Bus,        // a group / bus that other exported tracks also play through
    Return,     // a send effect (reverb / delay return)
    Sidechain,  // ghost kick / trigger: only there to duck other tracks
    Silent,     // nothing audible
    Duplicate   // the same audio as another track
};
const char* roleName (Role r);

struct Guess
{
    Stem stem = Stem::Unassigned;
    float confidence = 0;       // 0..1
    std::string reason;         // short, for the UI: "name: kick", "sound: low + punchy"
};

struct NameInfo
{
    Guess guess;
    Role role = Role::Normal;
    bool generic = false;       // "Insert 12", "Audio Track 3": the name says nothing
    std::vector<Stem> alsoNamed; // other kinds of sound in the same name ("Kick + Bass"): they share one insert
};

/** Name rules. `name` is a track name without the project prefix (see cleanTrackNames). */
NameInfo guessFromName (const std::string& name);

/** Sound rules (used when the name says nothing, and to confirm a name). */
Guess guessFromSound (const Features& f);

/** Combines both into the suggestion shown to the user. */
Guess combine (const NameInfo& name, const Guess& sound);

/** File names → track names: strips the extension and the part every file shares (the project name FL Studio
    puts in front, "My Tune_" / "My Tune - "). With a single file only the extension goes. */
std::vector<std::string> cleanTrackNames (const std::vector<std::string>& fileNames);

/** Splits camelCase and letters/digits, lowercases, keeps words: "KickTail2_FX" -> "kick tail 2 fx". */
std::string normaliseName (const std::string& name);

/** Remembers the user's own corrections ("Wobbly Thing" is a LEAD), keyed on the name without numbers. */
class LearnedNames
{
public:
    static std::string key (const std::string& trackName);
    bool lookup (const std::string& trackName, Stem& stem) const;
    void learn (const std::string& trackName, Stem stem);
    void forget (const std::string& trackName);
    size_t size() const { return names.size(); }
    std::string serialise() const;               // one "key<TAB>STEM" per line
    void deserialise (const std::string& text);
    bool load (const fs::path& file);
    bool save (const fs::path& file) const;

private:
    std::map<std::string, Stem> names;
};
} // namespace sg
