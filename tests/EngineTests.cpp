// Engine tests: WAV, zip, names, analysis, and full runs on synthetic FL Studio exports
// (clean master, processed master, no master, no BPM/key in the name, doubles, user choices, templates).
#include "../Source/engine/StemProject.h"
#include "../tools/TestProject.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

using namespace sg;

static int failures = 0, checks = 0;
#define CHECK(c, what) do { ++checks; if (! (c)) { ++failures; std::printf ("FAIL: %s  (line %d)\n", std::string (what).c_str(), __LINE__); } } while (0)

static const Track* find (const StemProject& p, const std::string& name)
{
    for (const auto& t : p.tracks()) if (t.name == name) return &t;
    return nullptr;
}
static int indexOf (const StemProject& p, const std::string& name)
{
    for (size_t i = 0; i < p.tracks().size(); ++i) if (p.tracks()[i].name == name) return (int) i;
    return -1;
}

static bool readZipNames (const fs::path& zip, std::vector<std::string>& names, bool& crcOk)
{
    // walks the central directory, re-reads each entry and checks its CRC
    std::ifstream is (zip, std::ios::binary);
    if (! is) return false;
    is.seekg (0, std::ios::end);
    const auto size = (uint64_t) is.tellg();
    std::vector<unsigned char> tail ((size_t) std::min<uint64_t> (size, 65557));
    is.seekg ((std::streamoff) (size - tail.size()));
    is.read ((char*) tail.data(), (std::streamsize) tail.size());
    auto r32 = [] (const unsigned char* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); };
    auto r16 = [] (const unsigned char* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8); };
    long e = -1;
    for (long i = (long) tail.size() - 22; i >= 0; --i) if (r32 (&tail[(size_t) i]) == 0x06054b50) { e = i; break; }
    if (e < 0) return false;
    const uint32_t count = r16 (&tail[(size_t) e + 10]), cdSize = r32 (&tail[(size_t) e + 12]), cdOff = r32 (&tail[(size_t) e + 16]);
    std::vector<unsigned char> cd (cdSize);
    is.seekg (cdOff);
    is.read ((char*) cd.data(), cdSize);
    crcOk = true;
    size_t p = 0;
    for (uint32_t k = 0; k < count; ++k)
    {
        if (r32 (&cd[p]) != 0x02014b50) return false;
        const uint32_t crc = r32 (&cd[p + 16]), sz = r32 (&cd[p + 20]), nl = r16 (&cd[p + 28]), xl = r16 (&cd[p + 30]), cl = r16 (&cd[p + 32]), off = r32 (&cd[p + 42]);
        names.push_back (std::string ((const char*) &cd[p + 46], nl));
        unsigned char lh[30];
        is.seekg (off);
        is.read ((char*) lh, 30);
        is.seekg (off + 30 + r16 (lh + 26) + r16 (lh + 28));
        std::vector<char> data (sz);
        is.read (data.data(), sz);
        if (crc32 (data.data(), sz) != crc || r32 (lh + 14) != crc) crcOk = false;
        p += 46 + nl + xl + cl;
    }
    return true;
}

static void testWavAndZip (const fs::path& tmp)
{
    // round trip 24-bit and float
    Audio a;
    a.sampleRate = 48000;
    for (int i = 0; i < 4800; ++i) { a.left.push_back ((float) std::sin (i * 0.01) * 0.5f); a.right.push_back ((float) std::cos (i * 0.013) * 0.25f); }
    for (auto fmt : { SampleFormat::Pcm24, SampleFormat::Float32 })
    {
        const auto f = tmp / (fmt == SampleFormat::Pcm24 ? "rt24.wav" : "rt32.wav");
        CHECK (writeWav (f, a, fmt), "write wav");
        Audio b;
        std::string err;
        CHECK (readWav (f, b, err), "read wav back: " + err);
        CHECK (b.sampleRate == 48000 && b.frames() == 4800, "wav size");
        double maxErr = 0;
        for (size_t i = 0; i < std::min (a.frames(), b.frames()); ++i)
            maxErr = std::max ({ maxErr, (double) std::abs (a.left[i] - b.left[i]), (double) std::abs (a.right[i] - b.right[i]) });
        CHECK (maxErr < (fmt == SampleFormat::Pcm24 ? 3.0 / 8388608.0 : 1e-7), "wav round trip accuracy");
        WavInfo info;
        CHECK (readWavInfo (f, info, err) && info.bitsPerSample == (fmt == SampleFormat::Pcm24 ? 24 : 32) && info.channels == 2, "wav header");
    }
    // a 16-bit mono file (hand-written header) reads as stereo
    {
        const auto f = tmp / "mono16.wav";
        std::ofstream os (f, std::ios::binary);
        auto w32 = [&] (uint32_t x) { for (int i = 0; i < 4; ++i) os.put ((char) ((x >> (8 * i)) & 0xff)); };
        auto w16 = [&] (uint32_t x) { os.put ((char) (x & 0xff)); os.put ((char) ((x >> 8) & 0xff)); };
        os.write ("RIFF", 4); w32 (36 + 200); os.write ("WAVEfmt ", 8); w32 (16); w16 (1); w16 (1); w32 (44100); w32 (88200); w16 (2); w16 (16);
        os.write ("data", 4); w32 (200);
        for (int i = 0; i < 100; ++i) w16 ((uint32_t) (uint16_t) (int16_t) (i * 100));
        os.close();
        Audio b;
        std::string err;
        CHECK (readWav (f, b, err) && b.frames() == 100 && b.sourceChannels == 1, "16-bit mono read");
        CHECK (std::abs (b.left[50] - 5000.0f / 32768.0f) < 1e-6 && b.right[50] == b.left[50], "16-bit mono value");
    }
    CHECK (crc32 ("123456789", 9) == 0xCBF43926u, "crc32 check value");
    {
        ZipWriter z;
        const auto zf = tmp / "t.zip";
        CHECK (z.open (zf) && z.addFile (tmp / "rt24.wav", "folder/rt24.wav") && z.addText ("hello", "folder/info.txt") && z.close(), "zip write");
        std::vector<std::string> names;
        bool crcOk = false;
        CHECK (readZipNames (zf, names, crcOk) && names.size() == 2 && names[0] == "folder/rt24.wav" && crcOk, "zip read back");
    }
}

static void testNames()
{
    struct C { const char* name; Stem stem; Role role; };
    const C cases[] = {
        { "Kick", Stem::Kick, Role::Normal }, { "KickTail", Stem::Kick, Role::Normal }, { "Hardkick 2", Stem::Kick, Role::Normal },
        { "BD", Stem::Kick, Role::Normal }, { "Bassdrum", Stem::Kick, Role::Normal }, { "Kick Punch", Stem::Kick, Role::Normal },
        { "Bass", Stem::Bass, Role::Normal }, { "Sub", Stem::Bass, Role::Normal }, { "Reverse Bass", Stem::Bass, Role::Normal },
        { "Reese", Stem::Bass, Role::Normal }, { "OH", Stem::Hats, Role::Normal }, { "HiHat", Stem::Hats, Role::Normal },
        { "Ride", Stem::Hats, Role::Normal }, { "Crash", Stem::Hats, Role::Normal }, { "Clap", Stem::Claps, Role::Normal },
        { "Snare Roll", Stem::Claps, Role::Normal }, { "Perc Loop", Stem::Perc, Role::Normal }, { "Shaker", Stem::Perc, Role::Normal },
        { "Lead", Stem::Leads, Role::Normal }, { "Main Lead L", Stem::Leads, Role::Normal }, { "Supersaw", Stem::Leads, Role::Normal },
        { "Pluck", Stem::Leads, Role::Normal }, { "Screech 3", Stem::Screeches, Role::Normal }, { "Raw Lead", Stem::Screeches, Role::Normal },
        { "Chords", Stem::Chords, Role::Normal }, { "Stabs", Stem::Chords, Role::Normal }, { "Pad", Stem::Pads, Role::Normal },
        { "Strings", Stem::Pads, Role::Normal }, { "Choir", Stem::Pads, Role::Normal }, { "Piano", Stem::Piano, Role::Normal },
        { "Keys", Stem::Piano, Role::Normal }, { "Vox", Stem::Vocals, Role::Normal }, { "Vocal Chop", Stem::Vocals, Role::Normal },
        { "Lead Vocal", Stem::Vocals, Role::Normal }, { "Zang", Stem::Vocals, Role::Normal }, { "Riser", Stem::FX, Role::Normal },
        { "Sub Drop", Stem::FX, Role::Normal }, { "Reverse Crash", Stem::FX, Role::Normal }, { "Impact", Stem::FX, Role::Normal },
        { "White Noise", Stem::FX, Role::Normal }, { "Atmos", Stem::Atmos, Role::Normal }, { "Ambience", Stem::Atmos, Role::Normal },
        { "Master", Stem::Unassigned, Role::Master }, { "Drum Bus", Stem::Perc, Role::Bus }, { "Kick Group", Stem::Kick, Role::Bus },
        { "Reverb", Stem::Returns, Role::Return }, { "Lead Reverb", Stem::Leads, Role::Return }, { "Delay", Stem::Returns, Role::Return },
        { "Ghost Kick", Stem::Kick, Role::Sidechain }, { "SC Trigger", Stem::Unassigned, Role::Sidechain },
    };
    for (const auto& c : cases)
    {
        const auto g = guessFromName (c.name);
        CHECK (g.guess.stem == c.stem, std::string ("name stem: ") + c.name + " -> " + stemShortName (g.guess.stem));
        CHECK (g.role == c.role, std::string ("name role: ") + c.name + " -> " + roleName (g.role));
    }
    for (auto n : { "Insert 12", "Audio Track 3", "Track 7", "12", "Channel 4", "Untitled" })
    {
        const auto g = guessFromName (n);
        CHECK (g.generic && g.guess.stem == Stem::Unassigned, std::string ("generic name: ") + n);
    }
    CHECK (normaliseName ("KickTail2_FX") == "kick tail 2 fx", "normalise");
    // several kinds of sound in one name (one insert = one stem)
    {
        auto g = guessFromName ("Kick + Bass");
        CHECK (g.guess.stem == Stem::Kick && g.alsoNamed.size() == 1 && g.alsoNamed[0] == Stem::Bass, "kick + bass on one insert");
        CHECK (guessFromName ("Drums & Lead").alsoNamed.size() == 1, "drums & lead on one insert");
        for (auto n : { "Lead Vocal", "Bassdrum", "Reverse Bass", "Piano Chords", "Sub Drop", "Kick Tail", "Hats Perc", "Screech Lead" })
            CHECK (guessFromName (n).alsoNamed.empty(), std::string ("not mixed: ") + n);
    }

    const auto cleaned = cleanTrackNames ({ "My Tune 150_Kick.wav", "My Tune 150_Insert 12.wav", "My Tune 150_Lead Reverb.wav" });
    CHECK (cleaned.size() == 3 && cleaned[0] == "Kick" && cleaned[1] == "Insert 12" && cleaned[2] == "Lead Reverb", "strip project prefix");
    const auto cleaned2 = cleanTrackNames ({ "Song - Kick.wav", "Song - Kick Tail.wav" });
    CHECK (cleaned2[0] == "Kick" && cleaned2[1] == "Kick Tail", "prefix ending in ' - ', names sharing a word");

    CHECK (bpmFromName ("Night Rave 150BPM F#m") == 150, "bpm 150BPM");
    CHECK (bpmFromName ("tune_174 bpm") == 174, "bpm '174 bpm'");
    CHECK (bpmFromName ("Track 2 final") == 0, "no bpm");
    CHECK (keyFromName ("Night Rave 150BPM F#m") == "F#m", "key F#m");
    CHECK (keyFromName ("song in A minor") == "Am", "key A minor");
    CHECK (keyFromName ("Eb track") == "D#", "key Eb");
    CHECK (keyFromName ("A Track") == "", "a word 'A' is no key");

    LearnedNames L;
    L.learn ("Wobble Thing 2", Stem::Leads);
    L.learn ("Insert 12", Stem::Kick);               // generic: not learned
    Stem s;
    CHECK (L.lookup ("Wobble Thing 7", s) && s == Stem::Leads, "learned name, other number");
    CHECK (! L.lookup ("Insert 12", s), "generic names are not learned");
    LearnedNames L2;
    L2.deserialise (L.serialise());
    CHECK (L2.lookup ("wobble thing", s) && s == Stem::Leads && L2.size() == 1, "learned round trip");

    for (const auto& t : builtInTemplates())
    {
        const auto back = Template::deserialise (t.serialise());
        CHECK (back && back->name == t.name && back->outputs.size() == t.outputs.size() && back->includeMaster == t.includeMaster, "template round trip " + t.name);
    }

    Settings st;
    st.artist = "Ephoric"; st.title = "Night Rave"; st.bpm = 150; st.key = "F#m";
    CHECK (StemProject::fileName (st, 1, "KICK") == "Ephoric - Night Rave - 01 KICK - 150 BPM - F#m", "file name full");
    st.artist.clear(); st.key.clear();
    CHECK (StemProject::fileName (st, 3, "HATS & CYMBALS") == "Night Rave - 03 HATS & CYMBALS - 150 BPM", "file name without artist/key");
    st.bpm = 0;
    CHECK (StemProject::fileName (st, 12, "FX") == "Night Rave - 12 FX", "file name without bpm");
    st.title = "A/B: test?";
    CHECK (StemProject::fileName (st, 1, "KICK") == "AB test - 01 KICK", "file name sanitised");
}

static void expectStem (const StemProject& p, const std::string& name, Stem s)
{
    const auto* t = find (p, name);
    CHECK (t != nullptr && t->stem == s, "stem of " + name + " = " + (t ? stemShortName (t->stem) : "missing") + ", expected " + stemShortName (s));
}

static void testProject (const fs::path& tmp)
{
    const auto dir = tmp / "clean";
    testproject::makeTestProject (dir, false);
    StemProject p;
    int calls = 0;
    CHECK (p.scanFolder (dir, nullptr, [&] (float, const std::string&) { ++calls; return true; }), "scan");
    CHECK (calls > 10, "progress reported");
    CHECK (p.tracks().size() == 19, "19 tracks");
    CHECK (p.sampleRate() == 44100 && std::abs (p.lengthSec() - 52.2) < 0.2, "rate/length");
    CHECK (p.detectedBpm() == 150 && p.detectedKey() == "F#m", "bpm/key from name");
    CHECK (p.projectName() == "Night Rave 150BPM F#m" && p.suggestedTitle() == "Night Rave", "project name / title: " + p.suggestedTitle());

    for (auto [n, s] : std::vector<std::pair<std::string, Stem>> { { "Kick", Stem::Kick }, { "Kick Tail", Stem::Kick }, { "Bass", Stem::Bass },
            { "Clap", Stem::Claps }, { "Perc", Stem::Perc }, { "Lead", Stem::Leads }, { "Chords", Stem::Chords }, { "Pad", Stem::Pads },
            { "Piano", Stem::Piano }, { "Vox", Stem::Vocals }, { "Riser", Stem::FX }, { "Atmos", Stem::Atmos }, { "Reverb", Stem::Returns },
            { "Insert 7", Stem::Hats }, { "Insert 9", Stem::Screeches } })
        expectStem (p, n, s);

    CHECK (p.masterIndex() == indexOf (p, "Master"), "master found");
    CHECK (find (p, "Ghost Kick")->role == Role::Silent && ! find (p, "Ghost Kick")->include, "silent ghost kick skipped");
    const auto* kg = find (p, "Kick Group");
    CHECK (kg->role == Role::Bus && kg->include && kg->busMembers.size() == 2, "kick group = pure bus, used");
    CHECK (! find (p, "Kick")->include && ! find (p, "Kick Tail")->include, "kick layers replaced by their bus");
    const auto* db = find (p, "Drum Bus");
    CHECK (db->role == Role::Bus && ! db->include && db->busMembers.size() == 3, "drum bus = mixed bus, skipped");
    CHECK (find (p, "Clap")->include && find (p, "Perc")->include && find (p, "Insert 7")->include, "drum bus tracks used one by one");
    CHECK (find (p, "Insert 7")->suggestion.confidence < 0.75f, "sound-only guesses are marked for a look");
    CHECK (p.unassigned().empty(), "nothing unassigned");

    Settings s;
    s.artist = "Ephoric";
    s.title = p.suggestedTitle();
    s.bpm = p.detectedBpm();
    s.key = p.detectedKey();
    s.outputFolder = tmp / "out1";
    auto plan = p.makePlan (s);
    CHECK (plan.size() == 14, "full template: 14 stems, got " + std::to_string (plan.size()));
    auto r = p.exportStems (s);
    CHECK (r.ok, "export: " + r.error);
    CHECK (r.sum.verdict == SumCheck::Verdict::Perfect && r.sum.differenceDb < -60, "sum check perfect: " + r.sum.text);
    CHECK (r.stems.size() == 14 && r.stems[0].fileName == "Ephoric - Night Rave - 01 KICK - 150 BPM - F#m.wav", "first stem name");
    CHECK (fs::exists (r.zipFile) && r.wavFolder.empty() && ! fs::exists (tmp / "out1" / "Ephoric - Night Rave - Stems"), "only the zip remains");
    {
        std::vector<std::string> names;
        bool crcOk = false;
        CHECK (readZipNames (r.zipFile, names, crcOk) && names.size() == 15 && crcOk, "zip: 14 stems + info, CRCs ok");
        CHECK (! names.empty() && names.back() == "Ephoric - Night Rave - Stems/info.txt", "info.txt in the zip folder");
    }
    // same length + same start: every stem file has the project length
    {
        s.keepWavFolder = true;
        s.outputFolder = tmp / "out2";
        auto r2 = p.exportStems (s);
        CHECK (r2.ok && ! r2.wavFolder.empty(), "keep the wav folder");
        std::set<uint64_t> lengths;
        for (const auto& e : r2.stems)
        {
            WavInfo wi;
            std::string err;
            if (readWavInfo (r2.wavFolder / fs::u8path (e.fileName), wi, err)) lengths.insert (wi.frames);
        }
        CHECK (lengths.size() == 1 && *lengths.begin() == (uint64_t) std::llround (p.lengthSec() * 44100), "all stems same length");
        CHECK (fs::exists (r2.wavFolder / "info.txt"), "info.txt next to the wavs");
        // a second export does not overwrite the first
        auto r3 = p.exportStems (s);
        CHECK (r3.ok && r3.zipFile != r2.zipFile, "second export gets its own name");
    }
    // the clap peaks above 0 dBFS: clipped warning in 24-bit, not in float
    {
        bool clipWarn = false;
        for (const auto& e : r.stems) clipWarn = clipWarn || e.clipped;
        CHECK (clipWarn, "24-bit clipping is reported");
        s.format = SampleFormat::Float32;
        s.keepWavFolder = false;
        s.outputFolder = tmp / "out3";
        auto rf = p.exportStems (s);
        bool any = false;
        for (const auto& e : rf.stems) any = any || e.clipped;
        CHECK (rf.ok && ! any, "no clipping in float");
        s.format = SampleFormat::Pcm24;
    }

    // -6 dB headroom: the full mix peaks at -6 dBFS, the balance stays
    {
        auto peakOf = [] (const fs::path& f) { Audio a; std::string e; readWav (f, a, e); double pk = 0; for (size_t i = 0; i < a.frames(); ++i) pk = std::max ({ pk, (double) std::abs (a.left[i]), (double) std::abs (a.right[i]) }); return pk; };
        Settings h = s;
        h.format = SampleFormat::Float32;
        h.headroom = Headroom::Both;
        h.keepWavFolder = true;
        h.outputFolder = tmp / "outh";
        auto rh = p.exportStems (h);
        CHECK (rh.ok && rh.mixPeakDb > -6.0f && rh.headroomGainDb < 0.0f, "headroom gain computed");
        const auto hdir = rh.wavFolder / "-6 dB headroom";
        Audio mix;
        mix.sampleRate = 44100;
        int files = 0;
        double ratio = 0;
        for (const auto& e : rh.stems)
        {
            const auto base = e.fileName.substr (0, e.fileName.size() - 4);
            const auto hf = hdir / fs::u8path (base + " (-6dB).wav");
            Audio a; std::string err;
            if (! readWav (hf, a, err)) continue;
            ++files;
            if (mix.left.empty()) { mix.left.assign (a.frames(), 0); mix.right.assign (a.frames(), 0); }
            for (size_t i = 0; i < a.frames(); ++i) { mix.left[i] += a.left[i]; mix.right[i] += a.right[i]; }
            const double p0 = peakOf (rh.wavFolder / fs::u8path (e.fileName)), p1 = peakOf (hf);
            if (p0 > 0) ratio = p1 / p0;
        }
        double pk = 0;
        for (size_t i = 0; i < mix.frames(); ++i) pk = std::max ({ pk, (double) std::abs (mix.left[i]), (double) std::abs (mix.right[i]) });
        CHECK (files == (int) rh.stems.size(), "a -6 dB file for every stem");
        CHECK (std::abs (toDb (pk) + 6.0f) < 0.05f, "-6 dB version: mix peaks at -6 dBFS (" + std::to_string (toDb (pk)) + ")");
        CHECK (std::abs (toDb (ratio) - rh.headroomGainDb) < 0.05f, "every stem gets the same gain");
        CHECK (rh.info.find ("Headroom:") != std::string::npos, "headroom in info.txt");
        std::vector<std::string> names;
        bool crcOk = false;
        readZipNames (rh.zipFile, names, crcOk);
        int inSub = 0;
        for (const auto& n : names) if (n.find ("/-6 dB headroom/") != std::string::npos) ++inSub;
        CHECK (crcOk && inSub == (int) rh.stems.size(), "zip: -6 dB folder inside");
        // -6 dB only
        h.headroom = Headroom::Minus6;
        h.keepWavFolder = false;
        h.outputFolder = tmp / "outh2";
        auto r6 = p.exportStems (h);
        names.clear();
        readZipNames (r6.zipFile, names, crcOk);
        CHECK (r6.ok && names.size() == rh.stems.size() + 1 && names[0].find ("(-6dB)") != std::string::npos, "-6 dB only: just those files");
    }

    // templates
    {
        Settings d = s;
        d.tmpl = builtInTemplates()[2];   // DJ edit
        plan = p.makePlan (d);
        CHECK (plan.size() == 5 && plan[0].name == "KICK & BASS", "DJ edit: 5 stems");
        Settings l = s;
        l.tmpl = builtInTemplates()[1];   // label
        l.kickAndBassTogether = true;
        plan = p.makePlan (l);
        CHECK (plan.size() == 7 && plan[0].name == "KICK & BASS" && plan[0].tracks.size() == 2, "label + kick&bass: 7 stems");
        Settings g = s;
        g.tmpl = builtInTemplates()[3];   // ghost
        g.outputFolder = tmp / "out4";
        auto rg = p.exportStems (g);
        std::vector<std::string> names;
        bool crcOk = false;
        readZipNames (rg.zipFile, names, crcOk);
        bool hasMaster = false;
        for (const auto& n : names) hasMaster = hasMaster || n.find ("MASTER") != std::string::npos;
        CHECK (rg.ok && hasMaster && names.size() == 16, "ghostproduction: master in the zip");
        // a switched-off stem
        Settings off = s;
        off.tmpl.outputs[1].enabled = false;   // BASS off
        off.outputFolder = tmp / "out5";
        auto ro = p.exportStems (off);
        CHECK (ro.ok && ro.stems.size() == 13 && ro.sum.verdict == SumCheck::Verdict::Mismatch, "switched-off stem: mismatch reported");
        CHECK (ro.sum.text.find ("switched off") != std::string::npos, "mismatch names the switched-off stem");
    }
    // sends
    {
        Settings a = s;
        a.sends = SendsMode::IntoFx;
        plan = p.makePlan (a);
        bool inFx = false;
        for (const auto& ps : plan) if (ps.name == "FX") inFx = ps.tracks.size() == 2;
        CHECK (plan.size() == 13 && inFx, "sends into FX");
    }
    // user choices
    {
        const int lead = indexOf (p, "Lead");
        p.setInclude (lead, false);
        CHECK (! find (p, "Lead")->include && find (p, "Lead")->note == "Switched off by you", "switch a track off");
        s.outputFolder = tmp / "out6";
        auto rm = p.exportStems (s);
        CHECK (rm.sum.verdict == SumCheck::Verdict::Mismatch && rm.sum.text.find ("Lead") != std::string::npos, "left-out track named in the sum check");
        p.setInclude (lead, std::nullopt);
        CHECK (find (p, "Lead")->include, "back to automatic");

        // giving the kick tail another stem breaks the pure bus: its layers are used one by one
        const int tail = indexOf (p, "Kick Tail");
        p.setStem (tail, Stem::Bass);
        CHECK (! find (p, "Kick Group")->include && find (p, "Kick")->include && find (p, "Kick Tail")->include, "bus with mixed stems after a change");
        p.setStem (tail, Stem::Kick);
        CHECK (find (p, "Kick Group")->include, "bus used again");

        // a learned name is applied on the next scan
        LearnedNames L;
        L.learn ("Insert 9", Stem::Screeches);   // generic: ignored
        L.learn ("Riser", Stem::Atmos);
        StemProject q;
        q.scanFolder (dir, &L);
        CHECK (find (q, "Riser")->stem == Stem::Atmos && find (q, "Riser")->learned, "learned choice applied");
    }
}

static void testVariants (const fs::path& tmp)
{
    // processed master (limiter on the master channel)
    {
        const auto dir = tmp / "processed";
        testproject::makeTestProject (dir, true);
        StemProject p;
        p.scanFolder (dir);
        Settings s;
        s.outputFolder = tmp / "outp";
        const auto r = p.exportStems (s);
        CHECK (r.ok && r.sum.verdict == SumCheck::Verdict::MasterProcessed, "processed master recognised: " + r.sum.text);
    }
    // no BPM / key in the names, master not called master
    {
        const auto dir = tmp / "noname";
        testproject::makeTestProject (dir, false, "Project_");
        fs::rename (dir / "Project_Master.wav", dir / "Project_Insert 30.wav");
        StemProject p;
        p.scanFolder (dir);
        CHECK (std::abs (p.detectedBpm() - 150) < 0.6, "bpm from audio: " + std::to_string (p.detectedBpm()));
        CHECK (p.detectedKey() == "F#m" || p.detectedKey() == "A", "key from audio: " + p.detectedKey());
        CHECK (p.masterIndex() == indexOf (p, "Insert 30"), "unnamed master found by its sound");
        Settings s;
        s.outputFolder = tmp / "outn";
        const auto r = p.exportStems (s);
        CHECK (r.ok && r.sum.verdict == SumCheck::Verdict::Perfect, "sum check with the found master: " + r.sum.text);
    }
    // no master at all + a doubled track
    {
        const auto dir = tmp / "nomaster";
        testproject::makeTestProject (dir, false);
        fs::remove (dir / "Night Rave 150BPM F#m_Master.wav");
        fs::copy_file (dir / "Night Rave 150BPM F#m_Pad.wav", dir / "Night Rave 150BPM F#m_Insert 22.wav");
        StemProject p;
        p.scanFolder (dir);
        CHECK (p.masterIndex() < 0, "no master");
        const auto* dup = find (p, "Insert 22");
        const auto* pad = find (p, "Pad");
        CHECK ((dup->sameAs == indexOf (p, "Pad") || pad->sameAs == indexOf (p, "Insert 22")), "doubled track noticed");
        CHECK (dup->include && pad->include, "doubles stay in (could be on purpose)");
        Settings s;
        s.outputFolder = tmp / "outm";
        const auto r = p.exportStems (s);
        CHECK (r.ok && r.sum.verdict == SumCheck::Verdict::NoMaster, "no master: compared with all tracks: " + r.sum.text);
    }
    // a group with plugin latency + EQ: found anyway, every other track lined up with the master
    {
        const auto dir = tmp / "latency";
        testproject::makeTestProject (dir, false, "Night Rave 150BPM F#m_", 88);
        StemProject p;
        p.scanFolder (dir);
        const auto* kg = find (p, "Kick Group");
        CHECK (kg->role == Role::Bus && kg->include && kg->busMembers.size() == 2, "latency: kick group still found as a bus");
        CHECK (! find (p, "Kick")->include && ! find (p, "Kick Tail")->include, "latency: its layers are not doubled");
        CHECK (std::abs (find (p, "Lead")->offset - 88) <= 4 && std::abs (find (p, "Clap")->offset - 88) <= 4, "latency: tracks lined up with the master (" + std::to_string (find (p, "Lead")->offset) + ", " + std::to_string (find (p, "Clap")->offset) + ")");
        int wrong = 0;
        for (const auto& t : p.tracks()) if (t.offset != 0 && std::abs (t.offset - 88) > 4) ++wrong;
        CHECK (wrong == 0, "latency: no track shifted by a wrong amount");
        CHECK (kg->offset == 0, "latency: the group itself already sits right");
        CHECK (find (p, "Reverb")->offset == 0, "latency: a reverb return is never shifted");
        Settings s;
        s.outputFolder = tmp / "outlat";
        auto r = p.exportStems (s);
        CHECK (r.ok && (r.sum.verdict == SumCheck::Verdict::Perfect || r.sum.verdict == SumCheck::Verdict::MasterProcessed), "latency: sum check ok: " + r.sum.text);
        s.alignToMaster = false;
        s.outputFolder = tmp / "outlat2";
        auto r2 = p.exportStems (s);
        CHECK (r2.ok && r2.sum.differenceDb > r.sum.differenceDb + 10.0f, "latency: lining up makes the stems match far better");
    }
    // a 24-bit export that goes over 0 dB is reported
    {
        const auto dir = tmp / "clip";
        fs::create_directories (dir);
        Audio a;
        a.sampleRate = 44100;
        for (int i = 0; i < 44100 * 3; ++i) { const float v = 1.6f * std::sin ((float) i * 0.03f); a.left.push_back (v); a.right.push_back (v); }
        writeWav (dir / "Song_Lead.wav", a, SampleFormat::Pcm24);
        for (auto& v : a.left) v *= 0.1f;
        for (auto& v : a.right) v *= 0.1f;
        writeWav (dir / "Song_Pad.wav", a, SampleFormat::Pcm24);
        StemProject p;
        p.scanFolder (dir);
        bool warned = false;
        for (const auto& w : p.scanWarnings()) warned = warned || (w.find ("32-bit float") != std::string::npos && w.find ("Lead") != std::string::npos);
        CHECK (warned, "clipping in the export is reported");
    }
    // part of the song routed straight to the master: not in any track
    {
        const auto dir = tmp / "direct";
        testproject::makeTestProject (dir, false);
        fs::remove (dir / "Night Rave 150BPM F#m_Bass.wav");
        fs::remove (dir / "Night Rave 150BPM F#m_Chords.wav");
        StemProject p;
        p.scanFolder (dir);
        bool warned = false;
        for (const auto& w : p.scanWarnings()) warned = warned || w.find ("straight to the Master") != std::string::npos;
        CHECK (p.masterCoverage() > 0 && p.masterCoverage() < 0.93 && warned, "audio straight to the master noticed (" + std::to_string (p.masterCoverage()) + ")");
        Settings s;
        s.outputFolder = tmp / "outd";
        const auto r = p.exportStems (s);
        CHECK (r.ok && r.sum.verdict == SumCheck::Verdict::Mismatch && r.sum.text.find ("straight to the Master") != std::string::npos, "sum check explains it");
    }
    // a clean project gives no such warning
    {
        StemProject p;
        p.scanFolder (tmp / "processed");
        CHECK (p.masterCoverage() > 0.95 && p.scanWarnings().empty(), "processed master: no false warning");
    }
    // empty folder
    {
        const auto dir = tmp / "empty";
        fs::create_directories (dir);
        StemProject p;
        CHECK (! p.scanFolder (dir) && ! p.scanWarnings().empty(), "empty folder explained");
    }
}

int main()
{
    const auto tmp = fs::temp_directory_path() / "sg_tests";
    std::error_code ec;
    fs::remove_all (tmp, ec);
    fs::create_directories (tmp);
    testWavAndZip (tmp);
    testNames();
    testProject (tmp);
    testVariants (tmp);
    fs::remove_all (tmp, ec);
    std::printf ("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
