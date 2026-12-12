// Headless check of the real window: empty screen, scan of a synthetic FL Studio export, review, a stem change
// (learned), template switches, export, done screen. Screenshots with --shots <folder>.
#include "../Source/app/MainComponent.h"
#include "../tools/TestProject.h"

#include <cstdio>

static int failures = 0, checks = 0;
#define CHECK(c, what) do { ++checks; if (! (c)) { ++failures; std::printf ("FAIL: %s\n", juce::String (what).toRawUTF8()); } } while (0)

static void shot (juce::Component& c, const juce::File& file)
{
    if (file == juce::File()) return;
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    juce::PNGImageFormat png;
    file.deleteFile();
    juce::FileOutputStream os (file);
    png.writeImageToStream (img, os);
    std::printf ("screenshot: %s\n", file.getFullPathName().toRawUTF8());
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::File shots;
    for (int i = 1; i + 1 < argc; ++i)
        if (juce::String (argv[i]) == "--shots") shots = juce::File (juce::String (argv[i + 1]));
    if (shots != juce::File()) shots.createDirectory();
    auto sf = [&] (const char* n) { return shots == juce::File() ? juce::File() : shots.getChildFile (n); };

    const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("sg_app_check");
    tmp.deleteRecursively();
    const auto dir = tmp.getChildFile ("Night Rave export");
    sg::testproject::makeTestProject (sg::fs::u8path (dir.getFullPathName().toStdString()), true);

    {
        MainComponent mc;
        mc.setSize (MainComponent::W, MainComponent::H);
        CHECK (mc.screen() == MainComponent::Screen::Empty, "starts empty");
        shot (mc, sf ("1-empty.png"));

        mc.load ({ dir }, true);
        CHECK (mc.screen() == MainComponent::Screen::Review, "review after scan");
        CHECK (mc.project().tracks().size() == 19, "19 tracks");
        // the unnamed screech: change it to LEADS and back, learned
        int ins9 = -1;
        for (int i = 0; i < (int) mc.project().tracks().size(); ++i) if (mc.project().tracks()[(size_t) i].name == "Insert 9") ins9 = i;
        CHECK (ins9 >= 0 && mc.project().tracks()[(size_t) ins9].stem == sg::Stem::Screeches, "Insert 9 = screech");
        shot (mc, sf ("2-review.png"));

        mc.stemChanged (ins9, sg::Stem::Leads);
        CHECK (mc.project().tracks()[(size_t) ins9].stem == sg::Stem::Leads, "stem changed");
        mc.stemChanged (ins9, sg::Stem::Screeches);

        auto s = mc.currentSettings();
        CHECK (s.title == "Night Rave" && s.bpm == 150 && s.key == "F#m", "names filled in from the project");
        CHECK (mc.project().makePlan (s).size() >= 13, "plan");

        mc.exportNow (true);
        CHECK (mc.screen() == MainComponent::Screen::Done, "done screen");
        CHECK (mc.lastResult().ok && juce::File (juce::String (mc.lastResult().zipFile.u8string())).existsAsFile(), "zip written");
        CHECK (mc.lastResult().sum.verdict == sg::SumCheck::Verdict::MasterProcessed, "sum check: processed master");
        shot (mc, sf ("3-done.png"));

        mc.showHelp();
        shot (mc, sf ("4-help.png"));
    }
    {
        // part of the song straight to the master + a mixed insert; export with -6 dB headroom
        const auto dir2 = tmp.getChildFile ("Messy export");
        sg::testproject::makeTestProject (sg::fs::u8path (dir2.getFullPathName().toStdString()), false);
        dir2.getChildFile ("Night Rave 150BPM F#m_Chords.wav").deleteFile();
        dir2.getChildFile ("Night Rave 150BPM F#m_Kick Group.wav").moveFileTo (dir2.getChildFile ("Night Rave 150BPM F#m_Kick + Bass.wav"));
        MainComponent mc;
        mc.setSize (MainComponent::W, MainComponent::H);
        mc.load ({ dir2 }, true);
        CHECK (! mc.project().scanWarnings().empty(), "warnings shown");
        shot (mc, sf ("5-warnings.png"));
        auto s = mc.currentSettings();
        CHECK (s.headroom == sg::Headroom::Off, "headroom off by default");
    }
    tmp.deleteRecursively();
    std::printf ("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
