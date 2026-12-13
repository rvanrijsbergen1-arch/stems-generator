#pragma once
// Stems Generator - the window.
// Empty  : how to export from FL Studio + drop zone
// Scanning / Exporting : progress with cancel
// Review : every track with its stem (change it, switch it off, play it), and on the right the template, names
//          and format, then MAKE STEMS
// Done   : sum check, the stems, warnings, drag / show the zip
#include "LookAndFeel.h"
#include "Licensing.h"
#include "StemProject.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <atomic>
#include <memory>

/** Remembers the artist name, template, format, ... between runs; learned names; saved templates. */
struct AppStore
{
    AppStore();
    juce::File folder() const;                      // Documents/EPH Samples/Stems Generator
    juce::File templatesFolder() const;
    juce::File learnedFile() const;
    std::unique_ptr<juce::PropertiesFile> props;
    sg::LearnedNames learned;
    void saveLearned();
    std::vector<sg::Template> savedTemplates() const;
    bool saveTemplate (const sg::Template& t);
};

/** Plays one exported track (from its loudest part) to check what it is.
    App: through its own audio device. Plugin (ownDevice = false): mixed into the plugin's output by render(). */
class Previewer : private juce::ChangeListener
{
public:
    explicit Previewer (bool ownDevice = true);
    ~Previewer() override;
    bool play (const juce::File& file, double startSec);
    void stop();
    int playingTrack = -1;
    std::function<void()> onStop;

    // plugin mode (audio thread)
    void prepare (double sampleRate, int maxBlock);
    void release();
    void render (juce::AudioBuffer<float>& out);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    bool ensureDevice();
    const bool own;
    juce::AudioDeviceManager devices;
    juce::AudioFormatManager formats;
    juce::AudioSourcePlayer player;
    juce::AudioTransportSource transport;
    std::unique_ptr<juce::AudioFormatReaderSource> source;
    juce::AudioBuffer<float> scratch;
    std::atomic<bool> prepared { false };
    bool deviceReady = false, deviceTried = false;
};

class MainComponent;

/** One row of the track list. */
class TrackRow : public juce::Component
{
public:
    explicit TrackRow (MainComponent& owner);
    void update (int trackIndex);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    MainComponent& main;
    int index = -1;
    juce::ToggleButton onOff;
    juce::ComboBox stem;
    juce::TextButton play { juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")) };
};

/** The list of outputs of the chosen template, each with a tick (switch a stem off) and its track count. */
class OutputList : public juce::Component
{
public:
    explicit OutputList (MainComponent& owner) : main (owner) {}
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    int preferredHeight() const;

private:
    MainComponent& main;
    struct Item { juce::String name; juce::Colour colour; int tracks = 0; bool enabled = true; int outputIndex = -1; };
    std::vector<Item> items;
};

/** The finished zip: drag it anywhere (mail, WeTransfer, Explorer), or click to show it. */
class ZipChip : public juce::Component
{
public:
    juce::File zip;
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    bool dragging = false;
};

class LicensePanel : public juce::Component
{
public:
    LicensePanel();
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
    std::function<void()> onClose;

private:
    void runActivate();
    void runDeactivate();
    juce::Label title, status, message;
    juce::TextEditor keyEditor;
    juce::TextButton activateButton { "Activate" }, buyButton { "Buy a license" }, closeButton { "Continue" },
                     deactivateButton { "Deactivate on this computer" };
    bool busy = false;
};

class HelpPanel : public juce::Component
{
public:
    HelpPanel();
    void paint (juce::Graphics&) override;
    void resized() override;
    std::function<void()> onClose;

private:
    juce::TextButton close { "Got it" };
};

class MainComponent : public juce::Component,
                      public juce::FileDragAndDropTarget,
                      private juce::ListBoxModel,
                      private juce::Timer
{
public:
    static constexpr int W = 1240, H = 780;
    /** external: the plugin's previewer (plays through the DAW); nullptr = the app's own audio device. */
    explicit MainComponent (Previewer* external = nullptr);
    ~MainComponent() override;

    enum class Screen { Empty, Scanning, Review, Exporting, Done };
    Screen screen() const { return current; }

    /** Load a folder (or files) of exported mixer tracks. Runs in the background unless `wait` (tests). */
    void load (const juce::Array<juce::File>& filesOrFolder, bool wait = false);
    /** Export with the current settings. Runs in the background unless `wait` (tests). */
    void exportNow (bool wait = false);
    void showLicense() { licensePanel.refresh(); licensePanel.setVisible (true); licensePanel.toFront (true); }
    void showHelp() { helpPanel.setVisible (true); helpPanel.toFront (true); }

    // used by the rows / lists
    sg::StemProject& project() { return proj; }
    sg::Settings currentSettings() const;
    void stemChanged (int track, sg::Stem s);
    void includeChanged (int track, std::optional<bool> include);
    void togglePlay (int track);
    void setMaster (int track);
    int playingTrack() const { return previewer.playingTrack; }
    void toggleOutput (int outputIndex);
    const sg::Template& activeTemplate() const { return tmpl; }
    const sg::ExportResult& lastResult() const { return result; }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return current != Screen::Scanning && current != Screen::Exporting; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    // ListBoxModel
    int getNumRows() override { return (int) proj.tracks().size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int row, bool selected, juce::Component* existing) override;
    void timerCallback() override;

    void setScreen (Screen s);
    void chooseFolder();
    void afterScan();
    void refreshAll();
    void refreshTemplateBox();
    void applyTemplateChoice();
    void saveTemplateAs();
    void updateFileNamePreview();
    void updateLicenseChip();
    void storeSettings();
    void restoreSettings();
    void finishExport();
    void layoutDone();
    juce::String summaryLine() const;
    juce::Rectangle<int> dropZone() const;
    int warningBannerHeight() const;

    HmbLookAndFeel lnf;
    AppStore store;
    std::unique_ptr<Previewer> ownPreviewer;
    Previewer& previewer;
    sg::StemProject proj;
    sg::Template tmpl;                     // the chosen template, with the user's stem on/off ticks
    bool tmplCustomised = false;
    std::vector<sg::Template> templates;   // built-in + saved
    sg::ExportResult result;
    Screen current = Screen::Empty;
    bool dragOver = false;
    std::shared_ptr<juce::FileChooser> chooser;

    // background work
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> cancel { false }, workDone { false }, workRunning { false };
    juce::CriticalSection workLock;
    juce::String workText;
    std::unique_ptr<sg::StemProject> scanned;
    bool scanOk = false;

    // header
    juce::TextButton helpButton { "?" }, licenseChip, newButton { "New project" };
    // empty
    juce::TextButton chooseButton { "Choose folder" };
    // progress
    juce::TextButton cancelButton { "Cancel" };
    // review
    juce::ListBox list { "tracks", this };
    juce::ComboBox templateBox, sendsBox, headroomBox;
    juce::ToggleButton kickBass { "Kick + bass in one stem" }, keepWavs { "Also keep the loose WAVs" };
    juce::TextButton saveTemplateButton { "Save" };
    OutputList outputs { *this };
    juce::TextEditor artist, title, bpm, key;
    juce::TextButton fmt24 { "24-bit" }, fmt32 { "32-bit float" };
    juce::TextButton folderButton { "Change" };
    juce::File outputFolder;               // empty = next to the tracks
    juce::TextButton makeButton { "MAKE STEMS" };
    juce::String fileNamePreview;
    // done
    ZipChip zipChip;
    juce::TextButton showButton { "Show in folder" }, againButton { "Back to the tracks" }, redoFloatButton { "Make again in 32-bit float" };
    juce::TextEditor report;

    LicensePanel licensePanel;
    HelpPanel helpPanel;
    int licenseTick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
