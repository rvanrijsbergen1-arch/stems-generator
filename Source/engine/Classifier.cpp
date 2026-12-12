#include "Classifier.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <sstream>

namespace sg
{
namespace
{
struct StemDef { Stem stem; const char* name; const char* shortName; uint32_t colour; };
const StemDef stemDefs[] = {
    { Stem::Kick,      "KICK",            "KICK",      0xffff4d6d },
    { Stem::Bass,      "BASS",            "BASS",      0xffff8c42 },
    { Stem::Perc,      "DRUMS & PERC",    "PERC",      0xffffc23f },
    { Stem::Hats,      "HATS & CYMBALS",  "HATS",      0xffd8e85a },
    { Stem::Claps,     "CLAPS & SNARES",  "CLAPS",     0xff7ee07a },
    { Stem::Leads,     "LEADS",           "LEADS",     0xffa020f0 },
    { Stem::Screeches, "SCREECHES",       "SCREECHES", 0xffe040fb },
    { Stem::Chords,    "CHORDS",          "CHORDS",    0xff3d8bff },
    { Stem::Pads,      "PADS",            "PADS",      0xff5ad1e8 },
    { Stem::Piano,     "PIANO",           "PIANO",     0xff9fb4ff },
    { Stem::Vocals,    "VOCALS",          "VOCALS",    0xffff6fb5 },
    { Stem::FX,        "FX",              "FX",        0xffc9a6ff },
    { Stem::Atmos,     "ATMOS",           "ATMOS",     0xff8f84b3 },
    { Stem::Returns,   "SENDS (REVERB & DELAY)", "SENDS", 0xff6c6490 },
};

enum class K { Stem, Role, Generic };
struct Keyword
{
    const char* word;
    K kind;
    Stem stem;
    Role role;
    bool wholeWord;     // must be a whole word (short words); otherwise also inside a word ("hardkick")
    float weight;
};

// Longer / more specific entries win over shorter ones ("bassdrum" is a kick, "sub drop" is an effect).
const Keyword keywords[] = {
    // kick
    { "kick", K::Stem, Stem::Kick, Role::Normal, false, 1.0f },     { "kik", K::Stem, Stem::Kick, Role::Normal, true, 0.9f },
    { "bassdrum", K::Stem, Stem::Kick, Role::Normal, false, 1.2f }, { "bass drum", K::Stem, Stem::Kick, Role::Normal, false, 1.2f },
    { "bd", K::Stem, Stem::Kick, Role::Normal, true, 0.8f },        { "punch", K::Stem, Stem::Kick, Role::Normal, false, 0.8f },
    { "tail", K::Stem, Stem::Kick, Role::Normal, true, 0.6f },      { "crunch", K::Stem, Stem::Kick, Role::Normal, false, 0.7f },
    { "kick roll", K::Stem, Stem::Kick, Role::Normal, false, 1.3f }, { "kickroll", K::Stem, Stem::Kick, Role::Normal, false, 1.3f },
    // bass
    { "bass", K::Stem, Stem::Bass, Role::Normal, false, 0.9f },     { "sub", K::Stem, Stem::Bass, Role::Normal, true, 0.8f },
    { "subbass", K::Stem, Stem::Bass, Role::Normal, false, 1.1f },  { "sub bass", K::Stem, Stem::Bass, Role::Normal, false, 1.1f },
    { "reese", K::Stem, Stem::Bass, Role::Normal, false, 1.0f },    { "808", K::Stem, Stem::Bass, Role::Normal, true, 0.8f },
    { "reverse bass", K::Stem, Stem::Bass, Role::Normal, false, 1.3f }, { "rev bass", K::Stem, Stem::Bass, Role::Normal, false, 1.3f },
    { "offbeat", K::Stem, Stem::Bass, Role::Normal, false, 0.8f },  { "low end", K::Stem, Stem::Bass, Role::Normal, false, 0.8f },
    { "baslijn", K::Stem, Stem::Bass, Role::Normal, false, 1.0f },
    // drums / perc
    { "perc", K::Stem, Stem::Perc, Role::Normal, false, 1.0f },     { "percussion", K::Stem, Stem::Perc, Role::Normal, false, 1.1f },
    { "drum", K::Stem, Stem::Perc, Role::Normal, false, 0.8f },     { "drums", K::Stem, Stem::Perc, Role::Normal, false, 0.85f },
    { "tom", K::Stem, Stem::Perc, Role::Normal, true, 0.9f },       { "toms", K::Stem, Stem::Perc, Role::Normal, true, 0.9f },
    { "shaker", K::Stem, Stem::Perc, Role::Normal, false, 1.0f },   { "tamb", K::Stem, Stem::Perc, Role::Normal, false, 0.9f },
    { "rim", K::Stem, Stem::Perc, Role::Normal, true, 0.9f },       { "rimshot", K::Stem, Stem::Perc, Role::Normal, false, 1.0f },
    { "conga", K::Stem, Stem::Perc, Role::Normal, false, 1.0f },    { "bongo", K::Stem, Stem::Perc, Role::Normal, false, 1.0f },
    { "clave", K::Stem, Stem::Perc, Role::Normal, false, 1.0f },    { "cowbell", K::Stem, Stem::Perc, Role::Normal, false, 1.0f },
    { "woodblock", K::Stem, Stem::Perc, Role::Normal, false, 1.0f }, { "top loop", K::Stem, Stem::Perc, Role::Normal, false, 1.0f },
    { "drum loop", K::Stem, Stem::Perc, Role::Normal, false, 1.1f }, { "beat", K::Stem, Stem::Perc, Role::Normal, true, 0.6f },
    { "loop", K::Stem, Stem::Perc, Role::Normal, true, 0.4f },
    // hats & cymbals
    { "hat", K::Stem, Stem::Hats, Role::Normal, false, 1.0f },      { "hats", K::Stem, Stem::Hats, Role::Normal, false, 1.0f },
    { "hihat", K::Stem, Stem::Hats, Role::Normal, false, 1.1f },    { "hi hat", K::Stem, Stem::Hats, Role::Normal, false, 1.1f },
    { "hh", K::Stem, Stem::Hats, Role::Normal, true, 0.9f },        { "oh", K::Stem, Stem::Hats, Role::Normal, true, 0.8f },
    { "ch", K::Stem, Stem::Hats, Role::Normal, true, 0.6f },        { "ride", K::Stem, Stem::Hats, Role::Normal, false, 1.0f },
    { "cymbal", K::Stem, Stem::Hats, Role::Normal, false, 1.0f },   { "crash", K::Stem, Stem::Hats, Role::Normal, false, 0.9f },
    { "splash", K::Stem, Stem::Hats, Role::Normal, false, 0.8f },   { "tops", K::Stem, Stem::Hats, Role::Normal, true, 0.7f },
    // claps & snares
    { "clap", K::Stem, Stem::Claps, Role::Normal, false, 1.0f },    { "claps", K::Stem, Stem::Claps, Role::Normal, false, 1.0f },
    { "snare", K::Stem, Stem::Claps, Role::Normal, false, 1.0f },   { "snr", K::Stem, Stem::Claps, Role::Normal, true, 0.9f },
    { "snap", K::Stem, Stem::Claps, Role::Normal, false, 0.9f },    { "roll", K::Stem, Stem::Claps, Role::Normal, true, 0.5f },
    { "snare roll", K::Stem, Stem::Claps, Role::Normal, false, 1.2f }, { "sn", K::Stem, Stem::Claps, Role::Normal, true, 0.6f },
    // leads
    { "lead", K::Stem, Stem::Leads, Role::Normal, false, 1.0f },    { "leads", K::Stem, Stem::Leads, Role::Normal, false, 1.0f },
    { "melody", K::Stem, Stem::Leads, Role::Normal, false, 0.9f },  { "mel", K::Stem, Stem::Leads, Role::Normal, true, 0.7f },
    { "melodie", K::Stem, Stem::Leads, Role::Normal, false, 0.9f }, { "hook", K::Stem, Stem::Leads, Role::Normal, false, 0.7f },
    { "supersaw", K::Stem, Stem::Leads, Role::Normal, false, 0.8f }, { "saw", K::Stem, Stem::Leads, Role::Normal, true, 0.6f },
    { "pluck", K::Stem, Stem::Leads, Role::Normal, false, 0.8f },   { "arp", K::Stem, Stem::Leads, Role::Normal, true, 0.8f },
    { "arpeggio", K::Stem, Stem::Leads, Role::Normal, false, 0.9f }, { "bell", K::Stem, Stem::Leads, Role::Normal, false, 0.7f },
    { "303", K::Stem, Stem::Leads, Role::Normal, true, 0.7f },      { "acid", K::Stem, Stem::Leads, Role::Normal, false, 0.7f },
    { "sylenth", K::Stem, Stem::Leads, Role::Normal, false, 0.5f }, { "serum", K::Stem, Stem::Leads, Role::Normal, false, 0.5f },
    { "spire", K::Stem, Stem::Leads, Role::Normal, false, 0.5f },   { "vital", K::Stem, Stem::Leads, Role::Normal, false, 0.5f },
    // screeches
    { "screech", K::Stem, Stem::Screeches, Role::Normal, false, 1.2f }, { "screach", K::Stem, Stem::Screeches, Role::Normal, false, 1.2f },
    { "scrch", K::Stem, Stem::Screeches, Role::Normal, false, 1.2f },   { "raw lead", K::Stem, Stem::Screeches, Role::Normal, false, 1.3f },
    { "rawlead", K::Stem, Stem::Screeches, Role::Normal, false, 1.3f }, { "distorted lead", K::Stem, Stem::Screeches, Role::Normal, false, 1.3f },
    { "dist lead", K::Stem, Stem::Screeches, Role::Normal, false, 1.3f }, { "zaag", K::Stem, Stem::Screeches, Role::Normal, false, 0.8f },
    // chords
    { "chord", K::Stem, Stem::Chords, Role::Normal, false, 1.0f },  { "chords", K::Stem, Stem::Chords, Role::Normal, false, 1.0f },
    { "akkoord", K::Stem, Stem::Chords, Role::Normal, false, 1.0f }, { "stab", K::Stem, Stem::Chords, Role::Normal, false, 0.9f },
    { "stabs", K::Stem, Stem::Chords, Role::Normal, false, 0.9f },  { "brass", K::Stem, Stem::Chords, Role::Normal, false, 0.8f },
    { "organ", K::Stem, Stem::Chords, Role::Normal, false, 0.8f },  { "guitar", K::Stem, Stem::Chords, Role::Normal, false, 0.8f },
    { "gitaar", K::Stem, Stem::Chords, Role::Normal, false, 0.8f }, { "harmony", K::Stem, Stem::Chords, Role::Normal, false, 0.7f },
    // pads
    { "pad", K::Stem, Stem::Pads, Role::Normal, false, 1.0f },      { "pads", K::Stem, Stem::Pads, Role::Normal, false, 1.0f },
    { "strings", K::Stem, Stem::Pads, Role::Normal, false, 0.9f },  { "string", K::Stem, Stem::Pads, Role::Normal, false, 0.9f },
    { "choir", K::Stem, Stem::Pads, Role::Normal, false, 0.9f },    { "koor", K::Stem, Stem::Pads, Role::Normal, false, 0.9f },
    { "orchestra", K::Stem, Stem::Pads, Role::Normal, false, 0.9f }, { "orch", K::Stem, Stem::Pads, Role::Normal, false, 0.8f },
    { "violin", K::Stem, Stem::Pads, Role::Normal, false, 0.9f },   { "cello", K::Stem, Stem::Pads, Role::Normal, false, 0.9f },
    { "warm", K::Stem, Stem::Pads, Role::Normal, true, 0.4f },
    // piano
    { "piano", K::Stem, Stem::Piano, Role::Normal, false, 1.1f },   { "keys", K::Stem, Stem::Piano, Role::Normal, false, 0.9f },
    { "rhodes", K::Stem, Stem::Piano, Role::Normal, false, 1.0f },  { "epiano", K::Stem, Stem::Piano, Role::Normal, false, 1.0f },
    { "grand", K::Stem, Stem::Piano, Role::Normal, true, 0.7f },
    // vocals
    { "lead vocal", K::Stem, Stem::Vocals, Role::Normal, false, 1.3f }, { "lead vox", K::Stem, Stem::Vocals, Role::Normal, false, 1.3f },
    { "vocal", K::Stem, Stem::Vocals, Role::Normal, false, 1.1f },  { "vocals", K::Stem, Stem::Vocals, Role::Normal, false, 1.1f },
    { "vox", K::Stem, Stem::Vocals, Role::Normal, false, 1.1f },    { "voc", K::Stem, Stem::Vocals, Role::Normal, true, 1.0f },
    { "acapella", K::Stem, Stem::Vocals, Role::Normal, false, 1.1f }, { "acap", K::Stem, Stem::Vocals, Role::Normal, false, 1.0f },
    { "adlib", K::Stem, Stem::Vocals, Role::Normal, false, 1.0f },  { "chant", K::Stem, Stem::Vocals, Role::Normal, false, 0.9f },
    { "shout", K::Stem, Stem::Vocals, Role::Normal, false, 0.9f },  { "scream", K::Stem, Stem::Vocals, Role::Normal, false, 0.9f },
    { "voice", K::Stem, Stem::Vocals, Role::Normal, false, 1.0f },  { "zang", K::Stem, Stem::Vocals, Role::Normal, false, 1.0f },
    { "mc", K::Stem, Stem::Vocals, Role::Normal, true, 0.9f },      { "spoken", K::Stem, Stem::Vocals, Role::Normal, false, 0.9f },
    { "verse", K::Stem, Stem::Vocals, Role::Normal, false, 0.6f },  { "chorus", K::Stem, Stem::Vocals, Role::Normal, false, 0.5f },
    { "vocal chop", K::Stem, Stem::Vocals, Role::Normal, false, 1.2f }, { "chop", K::Stem, Stem::Vocals, Role::Normal, false, 0.6f },
    // fx
    { "fx", K::Stem, Stem::FX, Role::Normal, false, 0.8f },         { "sfx", K::Stem, Stem::FX, Role::Normal, false, 0.9f },
    { "efx", K::Stem, Stem::FX, Role::Normal, false, 0.9f },        { "riser", K::Stem, Stem::FX, Role::Normal, false, 1.1f },
    { "rise", K::Stem, Stem::FX, Role::Normal, true, 0.9f },        { "uplifter", K::Stem, Stem::FX, Role::Normal, false, 1.1f },
    { "downlifter", K::Stem, Stem::FX, Role::Normal, false, 1.1f }, { "lifter", K::Stem, Stem::FX, Role::Normal, false, 1.0f },
    { "sweep", K::Stem, Stem::FX, Role::Normal, false, 1.0f },      { "whoosh", K::Stem, Stem::FX, Role::Normal, false, 1.1f },
    { "swoosh", K::Stem, Stem::FX, Role::Normal, false, 1.1f },     { "impact", K::Stem, Stem::FX, Role::Normal, false, 1.1f },
    { "boom", K::Stem, Stem::FX, Role::Normal, false, 0.9f },       { "noise", K::Stem, Stem::FX, Role::Normal, false, 0.8f },
    { "reverse", K::Stem, Stem::FX, Role::Normal, false, 0.7f },    { "transition", K::Stem, Stem::FX, Role::Normal, false, 1.0f },
    { "sub drop", K::Stem, Stem::FX, Role::Normal, false, 1.4f },   { "subdrop", K::Stem, Stem::FX, Role::Normal, false, 1.4f },
    { "reverse crash", K::Stem, Stem::FX, Role::Normal, false, 1.4f }, { "laser", K::Stem, Stem::FX, Role::Normal, false, 1.0f },
    { "siren", K::Stem, Stem::FX, Role::Normal, false, 1.0f },      { "air horn", K::Stem, Stem::FX, Role::Normal, false, 1.2f },
    { "effect", K::Stem, Stem::FX, Role::Normal, false, 0.8f },     { "effecten", K::Stem, Stem::FX, Role::Normal, false, 0.8f },
    { "zap", K::Stem, Stem::FX, Role::Normal, true, 0.9f },         { "drop fx", K::Stem, Stem::FX, Role::Normal, false, 1.3f },
    // atmos
    { "atmos", K::Stem, Stem::Atmos, Role::Normal, false, 1.1f },   { "atmo", K::Stem, Stem::Atmos, Role::Normal, false, 1.0f },
    { "atmosphere", K::Stem, Stem::Atmos, Role::Normal, false, 1.1f }, { "ambience", K::Stem, Stem::Atmos, Role::Normal, false, 1.1f },
    { "ambient", K::Stem, Stem::Atmos, Role::Normal, false, 1.0f }, { "amb", K::Stem, Stem::Atmos, Role::Normal, true, 0.9f },
    { "texture", K::Stem, Stem::Atmos, Role::Normal, false, 1.0f }, { "drone", K::Stem, Stem::Atmos, Role::Normal, false, 1.0f },
    { "soundscape", K::Stem, Stem::Atmos, Role::Normal, false, 1.1f }, { "field", K::Stem, Stem::Atmos, Role::Normal, false, 0.8f },
    { "rain", K::Stem, Stem::Atmos, Role::Normal, true, 0.8f },     { "vinyl", K::Stem, Stem::Atmos, Role::Normal, false, 0.8f },
    { "crackle", K::Stem, Stem::Atmos, Role::Normal, false, 0.8f },
    // roles
    { "master", K::Role, Stem::Unassigned, Role::Master, false, 2.0f }, { "mixdown", K::Role, Stem::Unassigned, Role::Master, false, 2.0f },
    { "full mix", K::Role, Stem::Unassigned, Role::Master, false, 2.0f }, { "stereo out", K::Role, Stem::Unassigned, Role::Master, false, 2.0f },
    { "bus", K::Role, Stem::Unassigned, Role::Bus, true, 2.0f },        { "buss", K::Role, Stem::Unassigned, Role::Bus, true, 2.0f },
    { "group", K::Role, Stem::Unassigned, Role::Bus, false, 2.0f },     { "grp", K::Role, Stem::Unassigned, Role::Bus, true, 2.0f },
    { "submix", K::Role, Stem::Unassigned, Role::Bus, false, 2.0f },    { "sub mix", K::Role, Stem::Unassigned, Role::Bus, false, 2.0f },
    { "glue", K::Role, Stem::Unassigned, Role::Bus, false, 1.5f },      { "sum", K::Role, Stem::Unassigned, Role::Bus, true, 1.5f },
    { "reverb", K::Role, Stem::Unassigned, Role::Return, false, 2.0f }, { "verb", K::Role, Stem::Unassigned, Role::Return, false, 2.0f },
    { "delay", K::Role, Stem::Unassigned, Role::Return, false, 2.0f },  { "dly", K::Role, Stem::Unassigned, Role::Return, true, 2.0f },
    { "echo", K::Role, Stem::Unassigned, Role::Return, false, 1.8f },   { "return", K::Role, Stem::Unassigned, Role::Return, false, 2.0f },
    { "send", K::Role, Stem::Unassigned, Role::Return, true, 2.0f },    { "plate", K::Role, Stem::Unassigned, Role::Return, false, 1.5f },
    { "hall", K::Role, Stem::Unassigned, Role::Return, true, 1.5f },    { "galm", K::Role, Stem::Unassigned, Role::Return, false, 2.0f },
    { "sidechain", K::Role, Stem::Unassigned, Role::Sidechain, false, 2.5f }, { "side chain", K::Role, Stem::Unassigned, Role::Sidechain, false, 2.5f },
    { "sc", K::Role, Stem::Unassigned, Role::Sidechain, true, 2.5f },   { "ghost", K::Role, Stem::Unassigned, Role::Sidechain, false, 2.5f },
    { "trigger", K::Role, Stem::Unassigned, Role::Sidechain, false, 2.5f }, { "ducking", K::Role, Stem::Unassigned, Role::Sidechain, false, 2.5f },
    { "duck", K::Role, Stem::Unassigned, Role::Sidechain, true, 2.5f },
    // names that say nothing
    { "insert", K::Generic, Stem::Unassigned, Role::Normal, true, 0 },  { "track", K::Generic, Stem::Unassigned, Role::Normal, true, 0 },
    { "audio", K::Generic, Stem::Unassigned, Role::Normal, true, 0 },   { "channel", K::Generic, Stem::Unassigned, Role::Normal, true, 0 },
    { "untitled", K::Generic, Stem::Unassigned, Role::Normal, false, 0 }, { "unnamed", K::Generic, Stem::Unassigned, Role::Normal, false, 0 },
    { "sampler", K::Generic, Stem::Unassigned, Role::Normal, true, 0 }, { "new", K::Generic, Stem::Unassigned, Role::Normal, true, 0 },
};

bool matches (const Keyword& k, const std::vector<std::string>& words, const std::string& joined)
{
    const std::string w = k.word;
    if (w.find (' ') != std::string::npos) return joined.find (" " + w + " ") != std::string::npos
                                               || (! k.wholeWord && joined.find (w) != std::string::npos);
    for (const auto& word : words)
    {
        if (word == w) return true;
        if (! k.wholeWord && w.size() >= 3 && word.find (w) != std::string::npos) return true;
    }
    return false;
}

float clamp01 (float x) { return std::clamp (x, 0.0f, 1.0f); }
/** 1 inside [lo, hi], falling linearly to 0 at lo - soft / hi + soft. */
float within (float x, float lo, float hi, float soft)
{
    if (x >= lo && x <= hi) return 1.0f;
    const float d = x < lo ? lo - x : x - hi;
    return clamp01 (1.0f - d / soft);
}
} // namespace

const char* stemName (Stem s)
{
    for (const auto& d : stemDefs) if (d.stem == s) return d.name;
    return "UNASSIGNED";
}
const char* stemShortName (Stem s)
{
    for (const auto& d : stemDefs) if (d.stem == s) return d.shortName;
    return "UNASSIGNED";
}
uint32_t stemColour (Stem s)
{
    for (const auto& d : stemDefs) if (d.stem == s) return d.colour;
    return 0xff5a5274;
}
Stem stemFromName (const std::string& n)
{
    for (const auto& d : stemDefs) if (n == d.name || n == d.shortName) return d.stem;
    return Stem::Unassigned;
}

const char* roleName (Role r)
{
    switch (r)
    {
        case Role::Master: return "master";
        case Role::Bus: return "bus / group";
        case Role::Return: return "send effect";
        case Role::Sidechain: return "sidechain trigger";
        case Role::Silent: return "silent";
        case Role::Duplicate: return "duplicate";
        default: return "track";
    }
}

std::string normaliseName (const std::string& name)
{
    std::string out;
    char prev = 0;
    for (char c : name)
    {
        const unsigned char u = (unsigned char) c;
        const bool alnum = std::isalnum (u) || u >= 0x80;
        if (! alnum) { if (! out.empty() && out.back() != ' ') out += ' '; prev = 0; continue; }
        const bool split = prev != 0 && ((std::isupper (u) && std::islower ((unsigned char) prev))
                                         || (std::isdigit (u) && std::isalpha ((unsigned char) prev))
                                         || (std::isalpha (u) && std::isdigit ((unsigned char) prev)));
        if (split && ! out.empty() && out.back() != ' ') out += ' ';
        out += (char) std::tolower (u);
        prev = c;
    }
    while (! out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

NameInfo guessFromName (const std::string& name)
{
    NameInfo info;
    const std::string norm = normaliseName (name);
    std::vector<std::string> words;
    {
        std::istringstream ss (norm);
        for (std::string w; ss >> w;) words.push_back (w);
    }
    const std::string joined = " " + norm + " ";

    float bestStem = 0, bestRole = 0;
    std::string stemWord;
    bool anyWord = false, genericWord = false;
    struct Hit { std::string word; Stem stem; float weight; };
    std::vector<Hit> stemHits;
    for (const auto& k : keywords)
    {
        if (! matches (k, words, joined)) continue;
        const float score = k.weight + 0.01f * (float) std::string (k.word).size();
        if (k.kind == K::Generic) { genericWord = true; continue; }
        anyWord = true;
        if (k.kind == K::Stem) stemHits.push_back ({ k.word, k.stem, k.weight });
        if (k.kind == K::Stem && score > bestStem) { bestStem = score; info.guess.stem = k.stem; stemWord = k.word; }
        if (k.kind == K::Role && score > bestRole) { bestRole = score; info.role = k.role; }
    }
    // more than one kind of sound in one name ("Kick + Bass", "Drums & Lead"): words inside a longer match
    // ("bass" in "bassdrum", "lead" in "lead vocal") and sounds of the same family do not count
    {
        auto family = [] (Stem st) {
            switch (st)
            {
                case Stem::Perc: case Stem::Hats: case Stem::Claps: return 2;
                case Stem::Leads: case Stem::Screeches: return 3;
                case Stem::Chords: case Stem::Pads: case Stem::Piano: return 4;
                case Stem::FX: case Stem::Atmos: return 5;
                case Stem::Kick: return 0;
                case Stem::Bass: return 1;
                case Stem::Vocals: return 6;
                case Stem::Returns: case Stem::Count: case Stem::Unassigned: return 7;
            }
            return 7;
        };
        std::vector<Stem> kinds;
        for (const auto& h : stemHits)
        {
            if (h.weight < 0.75f) continue;   // weak words ("tail", "loop", "beat") never make a second sound
            bool inside = false;
            for (const auto& o : stemHits) inside = inside || (o.word != h.word && o.word.find (h.word) != std::string::npos);
            if (inside) continue;
            if (family (h.stem) == family (info.guess.stem)) continue;
            bool seen = false;
            for (auto k : kinds) seen = seen || family (k) == family (h.stem);
            if (! seen) kinds.push_back (h.stem);
        }
        info.alsoNamed = kinds;
    }
    // "Mix" / "Main" alone is the master; inside other names ("Lead Mix") it is not
    if (info.role == Role::Normal && words.size() == 1 && (words[0] == "mix" || words[0] == "main" || words[0] == "out")) info.role = Role::Master;

    bool hasLetters = false;
    for (const auto& w : words) if (std::isalpha ((unsigned char) w[0])) hasLetters = true;
    info.generic = ! anyWord && (genericWord || ! hasLetters || words.empty());

    if (info.guess.stem != Stem::Unassigned)
    {
        info.guess.confidence = std::clamp (0.6f + 0.3f * bestStem, 0.6f, 0.95f);
        info.guess.reason = "name: " + stemWord;
    }
    if (info.role == Role::Return && info.guess.stem == Stem::Unassigned)
    {
        info.guess.stem = Stem::Returns;
        info.guess.confidence = 0.9f;
        info.guess.reason = "name: send effect";
    }
    return info;
}

Guess guessFromSound (const Features& f)
{
    Guess g;
    if (f.peakDb < -70 || f.activeRatio <= 0) { g.reason = "silent"; return g; }

    const float low = f.bands[0] + f.bands[1];
    const float lowMid = f.bands[2];
    const float mid = f.bands[3];
    const float high = f.bands[4] + f.bands[5];
    const float air = f.bands[5];
    const float perc = f.percussive;
    const float sustain = 1.0f - perc;
    const float tonal = clamp01 (f.tonalStrength * 2.5f);
    const float noisy = clamp01 ((f.flatness - 0.08f) / 0.3f);
    const float mono = clamp01 ((f.lrCorrelation - 0.9f) / 0.09f);
    const float wide = clamp01 (f.width / 0.25f);
    const float sparse = clamp01 ((0.35f - f.activeRatio) / 0.3f);
    const float c = f.centroidHz;

    std::array<float, numStems> s {};
    auto& S = s;
    S[(int) Stem::Kick]   = 1.4f * clamp01 ((low + 0.5f * lowMid - 0.35f) / 0.35f) * clamp01 (perc / 0.35f) * within (f.onsetRate, 0.8f, 6.0f, 2.0f);
    S[(int) Stem::Bass]   = 1.3f * clamp01 ((low - 0.45f) / 0.3f) * (0.4f + 0.6f * sustain) * within (c, 30, 500, 600) * (1.0f - 0.5f * clamp01 (perc / 0.5f));
    S[(int) Stem::Hats]   = 1.3f * clamp01 ((high - 0.45f) / 0.35f) * clamp01 (perc / 0.3f) * within (c, 4500, 16000, 2500) * within (f.onsetRate, 1.5f, 20.0f, 1.5f);
    S[(int) Stem::Claps]  = 1.2f * clamp01 (perc / 0.35f) * within (c, 900, 5000, 1500) * (0.4f + 0.6f * noisy) * within (f.onsetRate, 0.3f, 4.5f, 1.5f) * (1.0f - low);
    S[(int) Stem::Perc]   = 0.8f * clamp01 (perc / 0.35f) * within (c, 300, 6000, 2000) * (1.0f - 0.8f * low) * within (f.onsetRate, 1.0f, 12.0f, 2.0f);
    S[(int) Stem::Leads]  = 1.1f * tonal * within (c, 900, 4500, 1500) * (0.5f + 0.5f * sustain) * (0.4f + 0.6f * wide) * within (f.onsetRate, 0.6f, 8.0f, 2.0f) * (1.0f - low) * (0.5f + 0.5f * clamp01 (f.activeRatio / 0.25f));
    S[(int) Stem::Screeches] = 1.25f * within (f.flatness, 0.05f, 0.35f, 0.15f) * within (c, 1500, 6000, 1500) * clamp01 (f.centroidSpread / 0.6f) * (0.5f + 0.5f * sustain) * (1.0f - low);
    S[(int) Stem::Chords] = 1.0f * tonal * within (c, 400, 2500, 900) * (0.5f + 0.5f * sustain) * within (f.onsetRate, 0.2f, 3.0f, 1.5f) * (1.0f - low) * (0.5f + 0.5f * wide);
    S[(int) Stem::Pads]   = 1.1f * sustain * within (f.onsetRate, 0.0f, 1.0f, 1.0f) * within (c, 200, 2200, 1000) * (0.4f + 0.6f * wide) * (1.0f - 0.7f * noisy) * (1.0f - low);
    S[(int) Stem::Piano]  = 1.0f * tonal * within (perc, 0.25f, 0.7f, 0.2f) * within (c, 300, 2200, 800) * within (f.onsetRate, 0.5f, 8.0f, 2.0f) * (1.0f - low) * (0.6f + 0.4f * mono);
    S[(int) Stem::Vocals] = 1.2f * mono * within (c, 600, 2600, 1000) * within (f.flatness, 0.01f, 0.25f, 0.15f) * within (f.activeRatio, 0.05f, 0.85f, 0.2f) * (1.0f - low) * (0.5f + 0.5f * sustain);
    S[(int) Stem::FX]     = 1.1f * (0.5f * sparse + 0.5f * clamp01 (f.centroidSpread / 1.0f)) * (0.4f + 0.6f * noisy) * (1.0f - 0.6f * tonal);
    S[(int) Stem::Atmos]  = 1.0f * sustain * noisy * (0.4f + 0.6f * wide) * within (f.rmsDb, -80, -18, 8) * within (f.activeRatio, 0.3f, 1.0f, 0.3f) * within (f.onsetRate, 0.0f, 1.5f, 1.0f);
    (void) air; (void) mid;

    int best = 0, second = -1;
    for (int i = 1; i < numStems; ++i)
        if (s[(size_t) i] > s[(size_t) best]) best = i;
    for (int i = 0; i < numStems; ++i)
        if (i != best && (second < 0 || s[(size_t) i] > s[(size_t) second])) second = i;
    const float top = s[(size_t) best], margin = top - (second >= 0 ? s[(size_t) second] : 0.0f);
    if (top < 0.12f) { g.reason = "sound: unclear"; return g; }

    g.stem = (Stem) best;
    g.confidence = std::clamp (0.3f + 0.3f * top + 0.5f * margin, 0.3f, 0.72f);   // sound alone is never "sure": always worth a look
    static const char* why[numStems] = { "low + punchy", "low + sustained", "punchy hits", "bright + short",
        "snappy mids", "bright tonal line", "distorted + moving", "tonal, held notes", "soft + wide",
        "tonal hits that decay", "centred voice-like", "sweeps / sparse hits", "quiet noisy bed", "send" };
    g.reason = std::string ("sound: ") + why[best];
    return g;
}

Guess combine (const NameInfo& name, const Guess& sound)
{
    if (name.guess.stem == Stem::Unassigned) return sound;
    Guess g = name.guess;
    if (sound.stem == g.stem) { g.confidence = std::min (0.99f, g.confidence + 0.08f); g.reason += " + sound"; }
    else if (sound.stem != Stem::Unassigned && sound.confidence >= 0.6f && g.confidence < 0.8f)
    {
        // a weak name ("tail", "beat") against a clear sound: show it as uncertain
        g.confidence = std::min (g.confidence, 0.55f);
        g.reason += " (sound says " + std::string (stemShortName (sound.stem)) + ")";
    }
    return g;
}

std::vector<std::string> cleanTrackNames (const std::vector<std::string>& files)
{
    std::vector<std::string> base;
    for (const auto& f : files)
    {
        std::string b = fs::u8path (f).filename().u8string();
        const auto dot = b.find_last_of ('.');
        if (dot != std::string::npos && dot > 0) b = b.substr (0, dot);
        base.push_back (b);
    }
    if (base.size() < 2) return base;

    // common prefix, cut back to the last separator (" - ", "_", " ")
    size_t n = base[0].size();
    for (const auto& b : base)
    {
        size_t k = 0;
        while (k < n && k < b.size() && b[k] == base[0][k]) ++k;
        n = k;
    }
    std::string prefix = base[0].substr (0, n);
    size_t cut = 0;
    for (size_t i = 0; i < prefix.size(); ++i)
        if (prefix[i] == '_' || prefix[i] == '-' || prefix[i] == ' ' || prefix[i] == '.') cut = i + 1;
    // a prefix must end on a separator; and never eat a whole name
    for (const auto& b : base) if (b.size() <= cut) cut = 0;
    std::vector<std::string> out;
    for (const auto& b : base)
    {
        std::string s = b.substr (cut);
        size_t a = 0;
        while (a < s.size() && (s[a] == ' ' || s[a] == '_' || s[a] == '-')) ++a;
        s = s.substr (a);
        out.push_back (s.empty() ? b : s);
    }
    return out;
}

std::string LearnedNames::key (const std::string& trackName)
{
    std::string n = normaliseName (trackName), out;
    for (char c : n) if (! std::isdigit ((unsigned char) c)) out += c;
    std::string squeezed;
    for (char c : out) if (! (c == ' ' && (squeezed.empty() || squeezed.back() == ' '))) squeezed += c;
    while (! squeezed.empty() && squeezed.back() == ' ') squeezed.pop_back();
    return squeezed;
}

bool LearnedNames::lookup (const std::string& trackName, Stem& stem) const
{
    const auto k = key (trackName);
    if (k.empty()) return false;
    const auto it = names.find (k);
    if (it == names.end()) return false;
    stem = it->second;
    return true;
}

void LearnedNames::learn (const std::string& trackName, Stem stem)
{
    const auto k = key (trackName);
    if (k.empty()) return;    // "Insert 12" teaches nothing
    // generic names ("insert", "audio track") would teach a wrong rule for the next project
    if (guessFromName (trackName).generic) return;
    names[k] = stem;
}

void LearnedNames::forget (const std::string& trackName) { names.erase (key (trackName)); }

std::string LearnedNames::serialise() const
{
    std::string s;
    for (const auto& [k, v] : names) s += k + "\t" + stemShortName (v) + "\n";
    return s;
}

void LearnedNames::deserialise (const std::string& text)
{
    names.clear();
    std::istringstream ss (text);
    for (std::string line; std::getline (ss, line);)
    {
        if (! line.empty() && line.back() == '\r') line.pop_back();
        const auto tab = line.find ('\t');
        if (tab == std::string::npos) continue;
        const Stem st = stemFromName (line.substr (tab + 1));
        if (st != Stem::Unassigned) names[line.substr (0, tab)] = st;
    }
}

bool LearnedNames::load (const fs::path& file)
{
    std::ifstream is (file, std::ios::binary);
    if (! is) return false;
    std::stringstream ss;
    ss << is.rdbuf();
    deserialise (ss.str());
    return true;
}

bool LearnedNames::save (const fs::path& file) const
{
    std::error_code ec;
    fs::create_directories (file.parent_path(), ec);
    std::ofstream os (file, std::ios::binary | std::ios::trunc);
    if (! os) return false;
    os << serialise();
    return (bool) os;
}
} // namespace sg
