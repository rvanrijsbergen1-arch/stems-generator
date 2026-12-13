#include "MainComponent.h"
#include "EphLogo.h"

using namespace HmbColours;

namespace
{
juce::Font font (float size, bool bold = false) { return HmbLookAndFeel::uiFont (size, bold); }
const juce::String dot = juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  "));

void caption (juce::Graphics& g, const juce::String& t, int x, int y, juce::Colour c = textDim)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (font (10.0f, true).withExtraKerningFactor (0.2f), t, (float) x, (float) y + 9.0f);
    g.setColour (c);
    ga.draw (g);
}

juce::File toFile (const sg::fs::path& p) { return juce::File (juce::String (juce::CharPointer_UTF8 (p.u8string().c_str()))); }
sg::fs::path toPath (const juce::File& f) { return sg::fs::u8path (f.getFullPathName().toStdString()); }
juce::String str (const std::string& s) { return juce::String (juce::CharPointer_UTF8 (s.c_str())); }

juce::Colour confidenceColour (float c)
{
    if (c >= 0.85f) return juce::Colour (0xff7ee787);
    if (c >= 0.6f) return gold;
    return juce::Colour (0xffffb454);
}

constexpr int unassignedId = 200;
int comboId (sg::Stem s) { return s == sg::Stem::Unassigned ? unassignedId : (int) s + 1; }
sg::Stem stemOfId (int id) { return id == unassignedId || id <= 0 ? sg::Stem::Unassigned : (sg::Stem) (id - 1); }

const char* roleTag (const sg::Track& t, bool isMaster)
{
    if (isMaster) return "MASTER";
    if (! t.error.empty()) return "ERROR";
    switch (t.role)
    {
        case sg::Role::Bus: return "BUS";
        case sg::Role::Return: return "SEND FX";
        case sg::Role::Sidechain: return "SIDECHAIN";
        case sg::Role::Silent: return "SILENT";
        case sg::Role::Duplicate: return "2ND MIX";
        case sg::Role::Master: return "MASTER";
        case sg::Role::Normal: return t.sameAs >= 0 && t.include ? "DOUBLE?" : ! t.nameInfo.alsoNamed.empty() && t.include ? "MIXED?" : "";
    }
    return "";
}
} // namespace

// ================================================================================================================ AppStore
AppStore::AppStore()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "Stems Generator";
    o.folderName = "EPH Samples";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    props = std::make_unique<juce::PropertiesFile> (o);
    learned.load (toPath (learnedFile()));
}

juce::File AppStore::folder() const
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("EPH Samples").getChildFile ("Stems Generator");
}
juce::File AppStore::templatesFolder() const { return folder().getChildFile ("My Templates"); }
juce::File AppStore::learnedFile() const { return folder().getChildFile ("learned-names.txt"); }
void AppStore::saveLearned() { learned.save (toPath (learnedFile())); }

std::vector<sg::Template> AppStore::savedTemplates() const
{
    std::vector<sg::Template> out;
    for (const auto& f : templatesFolder().findChildFiles (juce::File::findFiles, false, "*.txt"))
        if (auto t = sg::Template::deserialise (f.loadFileAsString().toStdString())) out.push_back (*t);
    std::sort (out.begin(), out.end(), [] (const sg::Template& a, const sg::Template& b) { return a.name < b.name; });
    return out;
}

bool AppStore::saveTemplate (const sg::Template& t)
{
    templatesFolder().createDirectory();
    const auto name = juce::File::createLegalFileName (str (t.name));
    return templatesFolder().getChildFile (name + ".txt").replaceWithText (str (t.serialise()));
}

// ================================================================================================================ Previewer
Previewer::Previewer (bool ownDevice) : own (ownDevice)
{
    formats.registerBasicFormats();
    transport.addChangeListener (this);
}

Previewer::~Previewer()
{
    transport.removeChangeListener (this);
    stop();
    transport.setSource (nullptr);
    player.setSource (nullptr);
    if (deviceReady) devices.removeAudioCallback (&player);
    devices.closeAudioDevice();
}

void Previewer::prepare (double sampleRate, int maxBlock)
{
    prepared = false;
    scratch.setSize (2, juce::jmax (maxBlock, 512), false, false, true);
    transport.prepareToPlay (juce::jmax (maxBlock, 512), sampleRate);
    prepared = true;
}

void Previewer::release()
{
    prepared = false;
    transport.releaseResources();
}

void Previewer::render (juce::AudioBuffer<float>& out)
{
    if (! prepared || ! transport.isPlaying()) return;
    const int n = out.getNumSamples();
    if (n > scratch.getNumSamples()) return;   // never allocate on the audio thread
    scratch.clear (0, n);
    juce::AudioSourceChannelInfo info (&scratch, 0, n);
    transport.getNextAudioBlock (info);
    for (int c = 0; c < out.getNumChannels(); ++c) out.addFrom (c, 0, scratch, juce::jmin (c, 1), 0, n);
}

bool Previewer::ensureDevice()
{
    if (! own) return prepared.load();
    if (deviceTried) return deviceReady;
    deviceTried = true;
    const auto err = devices.initialiseWithDefaultDevices (0, 2);
    deviceReady = err.isEmpty() && devices.getCurrentAudioDevice() != nullptr;
    if (deviceReady)
    {
        player.setSource (&transport);
        devices.addAudioCallback (&player);
    }
    return deviceReady;
}

bool Previewer::play (const juce::File& file, double startSec)
{
    stop();
    if (! ensureDevice()) return false;
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr) return false;
    const double sr = reader->sampleRate;
    source = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);
    transport.setSource (source.get(), 0, nullptr, sr);
    transport.setPosition (juce::jmax (0.0, startSec));
    transport.start();
    return true;
}

void Previewer::stop()
{
    transport.stop();
    transport.setSource (nullptr);
    source.reset();
    playingTrack = -1;
}

void Previewer::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (! transport.isPlaying() && playingTrack >= 0)
    {
        playingTrack = -1;
        if (onStop) onStop();
    }
}

// ================================================================================================================ TrackRow
TrackRow::TrackRow (MainComponent& owner) : main (owner)
{
    onOff.onClick = [this] { main.includeChanged (index, onOff.getToggleState()); };
    onOff.setTooltip ("In the stems / left out");
    for (int s = 0; s < sg::numStems; ++s)
        stem.addItem (sg::stemName ((sg::Stem) s), comboId ((sg::Stem) s));
    stem.addSeparator();
    stem.addItem ("NO STEM (leave out)", unassignedId);
    stem.onChange = [this] { if (index >= 0) main.stemChanged (index, stemOfId (stem.getSelectedId())); };
    play.getProperties().set ("ghost", true);
    play.setTooltip ("Listen to this track");
    play.onClick = [this] { main.togglePlay (index); };
    addAndMakeVisible (onOff);
    addAndMakeVisible (stem);
    addAndMakeVisible (play);
}

void TrackRow::update (int trackIndex)
{
    index = trackIndex;
    auto& tracks = main.project().tracks();
    if (index < 0 || index >= (int) tracks.size()) { setVisible (false); return; }
    setVisible (true);
    const auto& t = tracks[(size_t) index];
    const bool isMaster = index == main.project().masterIndex();
    onOff.setToggleState (t.include, juce::dontSendNotification);
    onOff.setEnabled (t.error.empty() && ! isMaster);
    stem.setSelectedId (comboId (t.stem), juce::dontSendNotification);
    stem.setVisible (! isMaster && t.error.empty() && t.role != sg::Role::Silent);
    play.setButtonText (main.playingTrack() == index ? juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xa0")) : juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")));
    play.setEnabled (t.error.empty() && t.role != sg::Role::Silent);
    repaint();
}

void TrackRow::resized()
{
    onOff.setBounds (8, (getHeight() - 24) / 2, 26, 24);
    stem.setBounds (262, 6, 186, getHeight() - 12);
    play.setBounds (getWidth() - 40, 7, 32, getHeight() - 14);
}

void TrackRow::paint (juce::Graphics& g)
{
    auto& tracks = main.project().tracks();
    if (index < 0 || index >= (int) tracks.size()) return;
    const auto& t = tracks[(size_t) index];
    const bool isMaster = index == main.project().masterIndex();
    const auto r = getLocalBounds().toFloat().reduced (2.0f, 2.0f);
    g.setColour (t.include ? panelLight : panel);
    g.fillRoundedRectangle (r, 7.0f);
    const bool unassigned = t.include && t.stem == sg::Stem::Unassigned;
    const bool unsure = t.include && ! unassigned && t.suggestion.confidence < 0.75f && ! t.userChangedStem;
    if (unassigned || unsure)
    {
        g.setColour ((unassigned ? juce::Colour (0xffff5c7a) : gold).withAlpha (0.55f));
        g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.2f);
    }
    // stem colour bar
    const auto col = isMaster ? juce::Colours::white : juce::Colour (sg::stemColour (t.stem));
    g.setColour (t.include || isMaster ? col : col.withAlpha (0.25f));
    g.fillRoundedRectangle (juce::Rectangle<float> (40.0f, r.getY() + 7.0f, 4.0f, r.getHeight() - 14.0f), 2.0f);

    // name + tag
    g.setColour (t.include || isMaster ? text : textDim);
    g.setFont (font (13.5f, true));
    const auto tag = juce::String (roleTag (t, isMaster));
    const int nameW = tag.isEmpty() ? 200 : 136;
    g.drawText (str (t.name), 52, 0, nameW, getHeight(), juce::Justification::centredLeft, true);
    if (tag.isNotEmpty())
    {
        auto pill = juce::Rectangle<float> (52.0f + (float) nameW + 4.0f, (float) getHeight() / 2 - 9.0f, 62.0f, 18.0f);
        g.setColour ((tag == "MASTER" ? juce::Colours::white : tag == "BUS" ? accent2 : (tag == "DOUBLE?" || tag == "MIXED?") ? gold : textDim).withAlpha (0.18f));
        g.fillRoundedRectangle (pill, 9.0f);
        g.setColour (tag == "MASTER" ? juce::Colours::white : tag == "BUS" ? accent2.brighter (0.4f) : (tag == "DOUBLE?" || tag == "MIXED?") ? gold : textSoft);
        g.setFont (font (9.0f, true).withExtraKerningFactor (0.08f));
        g.drawText (tag, pill, juce::Justification::centred);
    }
    if (isMaster)
    {
        g.setColour (textSoft);
        g.setFont (font (12.5f, true));
        g.drawText ("THE FULL MIX", 262, 0, 186, getHeight(), juce::Justification::centredLeft);
    }

    // confidence + why
    const int x0 = 458, w = getWidth() - 46 - x0;
    juce::String why;
    juce::Colour whyCol = textDim;
    if (t.include && ! isMaster)
    {
        if (unassigned) { why = "Choose a stem, or switch it off"; whyCol = juce::Colour (0xffff8c9e); }
        else
        {
            const int pct = (int) std::lround (t.suggestion.confidence * 100);
            juce::String reason = str (t.suggestion.reason);
            if (t.userChangedStem) reason = "your choice";
            if (! t.userChangedStem)
            {
                auto pill = juce::Rectangle<float> ((float) x0, (float) getHeight() / 2 - 9.0f, 42.0f, 18.0f);
                const auto c = confidenceColour (t.suggestion.confidence);
                g.setColour (c.withAlpha (0.16f));
                g.fillRoundedRectangle (pill, 9.0f);
                g.setColour (c);
                g.setFont (font (10.5f, true));
                g.drawText (juce::String (pct) + "%", pill, juce::Justification::centred);
            }
            why = reason;
            if (! t.note.empty()) why += dot + str (t.note);
            whyCol = unsure ? gold.withAlpha (0.9f) : textSoft;
        }
    }
    else why = str (t.note);
    g.setColour (whyCol);
    g.setFont (font (11.5f));
    const int textX = t.include && ! isMaster && ! unassigned && ! t.userChangedStem ? x0 + 50 : x0;
    g.drawFittedText (why, textX, 2, w - (textX - x0), getHeight() - 4, juce::Justification::centredLeft, 2, 0.9f);
}

void TrackRow::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || index < 0) return;
    const bool isMaster = index == main.project().masterIndex();
    const auto& t = main.project().tracks()[(size_t) index];
    juce::PopupMenu m;
    m.addItem (1, main.playingTrack() == index ? "Stop" : "Listen");
    m.addSeparator();
    m.addItem (2, "Use this track as the master (sum check)", ! isMaster && t.error.empty());
    m.addItem (3, "This is not the master", isMaster);
    m.addItem (4, "Automatic on / off", t.userInclude.has_value());
    const int idx = index;
    juce::Component::SafePointer<TrackRow> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, idx] (int r) {
        if (safe == nullptr) return;
        auto& mc = safe->main;
        if (r == 1) mc.togglePlay (idx);
        if (r == 2) mc.setMaster (idx);
        if (r == 3) mc.setMaster (-1);
        if (r == 4) mc.includeChanged (idx, std::nullopt);
    });
}

// ================================================================================================================ OutputList
void OutputList::refresh()
{
    items.clear();
    const auto& tm = main.activeTemplate();
    auto s = main.currentSettings();
    for (auto& o : s.tmpl.outputs) o.enabled = true;
    std::map<std::string, int> counts;
    for (const auto& p : main.project().makePlan (s)) counts[p.name] = (int) p.tracks.size();

    int kickOut = -1, bassOut = -1;
    for (int i = 0; i < (int) tm.outputs.size(); ++i)
    {
        for (auto st : tm.outputs[(size_t) i].stems)
        {
            if (st == sg::Stem::Kick) kickOut = i;
            if (st == sg::Stem::Bass) bassOut = i;
        }
    }
    const bool merge = s.kickAndBassTogether && kickOut >= 0 && bassOut >= 0 && kickOut != bassOut;
    for (int i = 0; i < (int) tm.outputs.size(); ++i)
    {
        const auto& o = tm.outputs[(size_t) i];
        if (merge && i == bassOut) continue;
        Item it;
        it.name = merge && i == kickOut ? juce::String ("KICK & BASS") : str (o.name);
        it.colour = o.stems.empty() ? accent : juce::Colour (sg::stemColour (o.stems.front()));
        it.tracks = counts[it.name.toStdString()];
        it.enabled = o.enabled;
        it.outputIndex = i;
        items.push_back (it);
    }
    setSize (getWidth(), preferredHeight());
    repaint();
}

int OutputList::preferredHeight() const { return (int) items.size() * 21 + 2; }

void OutputList::paint (juce::Graphics& g)
{
    int y = 0, n = 0;
    for (const auto& it : items)
    {
        const bool empty = it.tracks == 0;
        const bool on = it.enabled && ! empty;
        auto box = juce::Rectangle<float> (2.0f, (float) y + 4.0f, 13.0f, 13.0f);
        g.setColour (it.enabled ? accent : panelLight);
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (border);
        g.drawRoundedRectangle (box, 3.0f, 1.0f);
        if (it.enabled)
        {
            juce::Path tick;
            tick.startNewSubPath (box.getX() + 3.0f, box.getCentreY());
            tick.lineTo (box.getX() + 5.5f, box.getBottom() - 3.5f);
            tick.lineTo (box.getRight() - 3.0f, box.getY() + 3.0f);
            g.setColour (juce::Colours::white);
            g.strokePath (tick, juce::PathStrokeType (1.6f));
        }
        g.setColour (on ? it.colour : it.colour.withAlpha (0.3f));
        g.fillRoundedRectangle (juce::Rectangle<float> (22.0f, (float) y + 5.0f, 3.0f, 11.0f), 1.5f);
        ++n;
        g.setColour (on ? text : textDim);
        g.setFont (font (12.0f, true));
        g.drawText ((on ? juce::String (n).paddedLeft ('0', 2) + "  " : juce::String()) + it.name, 32, y, getWidth() - 120, 21, juce::Justification::centredLeft);
        g.setColour (textDim);
        g.setFont (font (11.0f));
        g.drawText (empty ? juce::String ("empty, skipped") : ! it.enabled ? juce::String ("off") : juce::String (it.tracks) + (it.tracks == 1 ? " track" : " tracks"),
                    getWidth() - 110, y, 106, 21, juce::Justification::centredRight);
        if (! on) --n;
        y += 21;
    }
}

void OutputList::mouseUp (const juce::MouseEvent& e)
{
    const int row = e.y / 21;
    if (row >= 0 && row < (int) items.size()) main.toggleOutput (items[(size_t) row].outputIndex);
}

// ================================================================================================================ ZipChip
void ZipChip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    juce::ColourGradient grad (accent2, r.getX(), r.getY(), accent, r.getRight(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.setOpacity (isMouseOver() ? 1.0f : 0.9f);
    g.fillRoundedRectangle (r, 14.0f);
    g.setOpacity (1.0f);
    // zip icon
    auto icon = r.removeFromLeft (r.getHeight()).reduced (r.getHeight() * 0.22f);
    g.setColour (juce::Colours::white.withAlpha (0.95f));
    g.drawRoundedRectangle (icon, 4.0f, 2.0f);
    for (int i = 0; i < 4; ++i)
        g.fillRect (icon.getCentreX() - 2.0f + (i % 2 ? 3.0f : 0.0f), icon.getY() + 4.0f + (float) i * 5.0f, 3.0f, 3.0f);
    g.setColour (juce::Colours::white);
    g.setFont (font (15.0f, true));
    g.drawText (zip.getFileName(), r.removeFromTop (r.getHeight() * 0.58f).withTrimmedRight (12.0f), juce::Justification::bottomLeft, true);
    g.setFont (font (11.5f));
    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.drawText ("Drag me into a mail, WeTransfer or a folder  " + dot + juce::File::descriptionOfSizeInBytes (zip.getSize()),
                r.withTrimmedRight (12.0f), juce::Justification::topLeft, true);
}

void ZipChip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6 || ! zip.existsAsFile()) return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ zip.getFullPathName() }, false, this, [this] { dragging = false; });
}

void ZipChip::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging && e.getDistanceFromDragStart() < 6 && zip.existsAsFile()) zip.revealToUser();
}

// ================================================================================================================ LicensePanel
LicensePanel::LicensePanel()
{
    title.setText ("Stems Generator", juce::dontSendNotification);
    title.setFont (font (22.0f, true));
    title.setJustificationType (juce::Justification::centred);
    status.setFont (font (14.0f));
    status.setJustificationType (juce::Justification::centred);
    message.setFont (font (13.0f));
    message.setJustificationType (juce::Justification::centred);
    message.setColour (juce::Label::textColourId, juce::Colour (0xffffb454));
    keyEditor.setTextToShowWhenEmpty ("Paste your serial code (SGEN-...) from the order e-mail", juce::Colours::white.withAlpha (0.4f));
    keyEditor.setFont (font (15.0f));
    keyEditor.setJustification (juce::Justification::centred);
    keyEditor.onReturnKey = [this] { runActivate(); };
    activateButton.getProperties().set ("primary", true);
    for (auto* b : { &buyButton, &closeButton, &deactivateButton }) b->getProperties().set ("ghost", true);
    activateButton.onClick = [this] { runActivate(); };
    deactivateButton.onClick = [this] { runDeactivate(); };
    buyButton.onClick = [] { juce::URL (hdmm::LicenseConfig::buyUrl).launchInDefaultBrowser(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    for (juce::Component* c : { (juce::Component*) &title, (juce::Component*) &status, (juce::Component*) &message, (juce::Component*) &keyEditor,
                                (juce::Component*) &activateButton, (juce::Component*) &buyButton, (juce::Component*) &closeButton,
                                (juce::Component*) &deactivateButton })
        addAndMakeVisible (c);
    refresh();
}

void LicensePanel::refresh()
{
    auto& lic = hdmm::sharedLicense();
    const auto st = lic.getState();
    const bool isLicensed = st == hdmm::LicenseManager::State::Licensed || st == hdmm::LicenseManager::State::NeedsOnlineCheck;
    juce::String s = lic.statusText();
    if (isLicensed) s << "  (" << lic.maskedKey() << ")";
    status.setText (s, juce::dontSendNotification);
    keyEditor.setVisible (! isLicensed);
    activateButton.setVisible (! isLicensed);
    buyButton.setVisible (! isLicensed);
    deactivateButton.setVisible (isLicensed);
    closeButton.setVisible (lic.isUnlocked());
    closeButton.setButtonText (isLicensed ? "Close" : "Continue trial");
    activateButton.setEnabled (! busy);
    deactivateButton.setEnabled (! busy);
    if (st == hdmm::LicenseManager::State::NeedsOnlineCheck)
        message.setText ("Connect this computer to the internet and reopen the app; it checks your license automatically.", juce::dontSendNotification);
}

void LicensePanel::runActivate()
{
    if (busy) return;
    busy = true;
    message.setColour (juce::Label::textColourId, text.withAlpha (0.8f));
    message.setText ("Activating...", juce::dontSendNotification);
    refresh();
    juce::Component::SafePointer<LicensePanel> safe (this);
    const auto key = keyEditor.getText();
    juce::Thread::launch ([safe, key] {
        const auto err = hdmm::sharedLicense().activate (key);
        juce::MessageManager::callAsync ([safe, err] {
            if (safe == nullptr) return;
            safe->busy = false;
            safe->message.setColour (juce::Label::textColourId, err.isEmpty() ? juce::Colour (0xff7ee787) : juce::Colour (0xffffb454));
            safe->message.setText (err.isEmpty() ? juce::String ("Activated - thank you!") : err, juce::dontSendNotification);
            if (err.isEmpty()) safe->keyEditor.clear();
            safe->refresh();
        });
    });
}

void LicensePanel::runDeactivate()
{
    if (busy) return;
    busy = true;
    message.setColour (juce::Label::textColourId, text.withAlpha (0.8f));
    message.setText ("Deactivating...", juce::dontSendNotification);
    refresh();
    juce::Component::SafePointer<LicensePanel> safe (this);
    juce::Thread::launch ([safe] {
        const auto err = hdmm::sharedLicense().deactivate();
        juce::MessageManager::callAsync ([safe, err] {
            if (safe == nullptr) return;
            safe->busy = false;
            safe->message.setText (err.isEmpty() ? juce::String ("Deactivated. You can now activate the serial on another computer.") : err,
                                   juce::dontSendNotification);
            safe->refresh();
        });
    });
}

void LicensePanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xf00b0816));
    auto card = getLocalBounds().withSizeKeepingCentre (580, 330).toFloat();
    g.setColour (panelLight);
    g.fillRoundedRectangle (card, 14.0f);
    g.setColour (accent.withAlpha (0.6f));
    g.drawRoundedRectangle (card.reduced (0.5f), 14.0f, 1.0f);
}

void LicensePanel::resized()
{
    auto c = getLocalBounds().withSizeKeepingCentre (580, 330).reduced (28, 24);
    title.setBounds (c.removeFromTop (34));
    status.setBounds (c.removeFromTop (28));
    c.removeFromTop (14);
    keyEditor.setBounds (c.removeFromTop (40));
    c.removeFromTop (12);
    auto row = c.removeFromTop (40);
    activateButton.setBounds (row.removeFromLeft (row.getWidth() / 2 - 6));
    row.removeFromLeft (12);
    buyButton.setBounds (row);
    deactivateButton.setBounds (activateButton.getBounds().getUnion (buyButton.getBounds()));
    c.removeFromTop (10);
    message.setBounds (c.removeFromTop (44));
    closeButton.setBounds (c.removeFromTop (34).withSizeKeepingCentre (180, 34));
}

// ================================================================================================================ HelpPanel
HelpPanel::HelpPanel()
{
    close.getProperties().set ("primary", true);
    close.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (close);
}

void HelpPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xf00b0816));
    auto card = getLocalBounds().withSizeKeepingCentre (760, 560).toFloat();
    g.setColour (panelLight);
    g.fillRoundedRectangle (card, 14.0f);
    g.setColour (accent.withAlpha (0.6f));
    g.drawRoundedRectangle (card.reduced (0.5f), 14.0f, 1.0f);
    auto c = card.reduced (34.0f, 28.0f);
    g.setColour (text);
    g.setFont (font (22.0f, true));
    g.drawText ("How the Stems Generator works", c.removeFromTop (34.0f), juce::Justification::centredLeft);
    c.removeFromTop (8.0f);
    const char* lines[][2] = {
        { "1  Export from FL Studio", "File > Export > WAV file. Tick \"Split mixer tracks\" and render. You get one WAV per mixer track. If there is a Master WAV too, it is used for the sum check; without one, the stems are checked against all tracks." },
        { "2  Drop the folder here", "Every track is listened to and put in a stem: first by its name (Kick, Lead, Vox, Screech...), then by its sound. "
                                     "Buses, send effects, the master, silent tracks and sidechain triggers are recognised and handled for you." },
        { "3  Check the yellow ones", "A yellow edge = guessed from the sound only, or unsure. Press play to listen, change the stem in the list. "
                                      "The app remembers your choices for the next project. Red = in no stem yet." },
        { "4  Choose how you deliver", "Pick a template (Label delivery, DJ edit, Ghostproduction...), tick stems off you don't need, "
                                       "kick + bass in one stem, sends per stem or as their own stem. Save it as your own template." },
        { "5  MAKE STEMS", "Every stem has the same length and starts at 0:00, named \"Artist - Title - 01 KICK - 150 BPM - F#m\". "
                           "The sum check proves that the stems together are your master. You get one zip, with an info.txt inside." },
        { "Your project is never touched", "The app only reads the exported WAVs and writes a new zip next to them." },
    };
    for (const auto& l : lines)
    {
        g.setColour (lilac);
        g.setFont (font (14.0f, true));
        g.drawText (l[0], c.removeFromTop (22.0f), juce::Justification::centredLeft);
        g.setColour (textSoft);
        g.setFont (font (13.0f));
        g.drawFittedText (l[1], c.removeFromTop (44.0f).toNearestInt(), juce::Justification::topLeft, 3, 1.0f);
        c.removeFromTop (6.0f);
    }
}

void HelpPanel::resized()
{
    auto card = getLocalBounds().withSizeKeepingCentre (760, 560);
    close.setBounds (card.getCentreX() - 80, card.getBottom() - 58, 160, 36);
}

// ================================================================================================================ MainComponent
MainComponent::MainComponent (Previewer* external)
    : ownPreviewer (external != nullptr ? nullptr : std::make_unique<Previewer>()),
      previewer (external != nullptr ? *external : *ownPreviewer)
{
    setLookAndFeel (&lnf);
    juce::LookAndFeel::setDefaultLookAndFeel (&lnf);
    templates = sg::builtInTemplates();
    for (const auto& t : store.savedTemplates()) templates.push_back (t);
    tmpl = templates.front();

    // header
    helpButton.getProperties().set ("ghost", true);
    helpButton.onClick = [this] { showHelp(); };
    licenseChip.getProperties().set ("ghost", true);
    licenseChip.onClick = [this] { showLicense(); };
    newButton.getProperties().set ("ghost", true);
    newButton.onClick = [this] { previewer.stop(); setScreen (Screen::Empty); };
    for (auto* b : { &helpButton, &licenseChip, &newButton }) addAndMakeVisible (b);

    chooseButton.getProperties().set ("primary", true);
    chooseButton.onClick = [this] { chooseFolder(); };
    addChildComponent (chooseButton);
    cancelButton.getProperties().set ("ghost", true);
    cancelButton.onClick = [this] { cancel = true; };
    addChildComponent (cancelButton);

    // review
    list.setRowHeight (42);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    addChildComponent (list);

    templateBox.onChange = [this] { applyTemplateChoice(); };
    sendsBox.addItem ("Sends (reverb / delay): with their stem", 1);
    sendsBox.addItem ("Sends: as their own SENDS stem", 2);
    sendsBox.addItem ("Sends: in the FX stem", 3);
    sendsBox.setSelectedId (1, juce::dontSendNotification);
    sendsBox.setTooltip ("A send called \"Lead Reverb\" goes with the leads; a plain \"Reverb\" return has no stem of its own to go with");
    sendsBox.onChange = [this] { outputs.refresh(); storeSettings(); resized(); };
    headroomBox.addItem ("Level: as produced", 1);
    headroomBox.addItem ("Level: -6 dB headroom", 2);
    headroomBox.addItem ("Level: as produced + a -6 dB version", 3);
    headroomBox.setSelectedId (1, juce::dontSendNotification);
    headroomBox.setTooltip ("For sites and labels that ask for -6 dB headroom: every stem gets the same gain, so the full mix peaks at -6 dB. "
                            "The balance between the stems stays exactly the same.");
    headroomBox.onChange = [this] { storeSettings(); };
    kickBass.onClick = [this] { outputs.refresh(); updateFileNamePreview(); storeSettings(); resized(); };
    keepWavs.onClick = [this] { storeSettings(); };
    saveTemplateButton.getProperties().set ("ghost", true);
    saveTemplateButton.onClick = [this] { saveTemplateAs(); };
    for (auto* e : { &artist, &title, &bpm, &key })
    {
        e->setFont (font (14.0f));
        e->setIndents (10, 7);
        e->onTextChange = [this] { updateFileNamePreview(); };
        e->onFocusLost = [this] { storeSettings(); };
    }
    artist.setTextToShowWhenEmpty ("Artist", textDim);
    title.setTextToShowWhenEmpty ("Title", textDim);
    bpm.setTextToShowWhenEmpty ("BPM", textDim);
    bpm.setInputRestrictions (6, "0123456789.");
    key.setTextToShowWhenEmpty ("Key", textDim);
    key.setInputRestrictions (4, "ABCDEFGabcdefg#m");
    for (auto* b : { &fmt24, &fmt32 })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (77);
        b->onClick = [this] { storeSettings(); };
    }
    fmt24.setToggleState (true, juce::dontSendNotification);
    fmt24.setTooltip ("What labels ask for");
    fmt32.setTooltip ("Never clips, even when a stem peaks over 0 dB");
    folderButton.getProperties().set ("ghost", true);
    folderButton.onClick = [this] {
        chooser = std::make_shared<juce::FileChooser> ("Where should the zip go?", outputFolder.isDirectory() ? outputFolder : toFile (proj.sourceFolder()));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc) {
            if (fc.getResult().isDirectory()) { outputFolder = fc.getResult(); storeSettings(); repaint(); }
        });
    };
    makeButton.getProperties().set ("primary", true);
    makeButton.onClick = [this] { exportNow(); };
    for (juce::Component* c : std::initializer_list<juce::Component*> { &templateBox, &sendsBox, &headroomBox, &kickBass, &keepWavs, &saveTemplateButton, &outputs,
                                                                         &artist, &title, &bpm, &key, &fmt24, &fmt32, &folderButton, &makeButton })
        addChildComponent (c);

    // done
    showButton.getProperties().set ("ghost", true);
    showButton.onClick = [this] { if (result.zipFile.empty() == false) toFile (result.zipFile).revealToUser(); };
    againButton.getProperties().set ("ghost", true);
    againButton.onClick = [this] { setScreen (Screen::Review); };
    redoFloatButton.getProperties().set ("accentOutline", true);
    redoFloatButton.onClick = [this] {
        if (result.zipFile.empty() == false) toFile (result.zipFile).deleteFile();   // replaced by the clean one
        fmt32.setToggleState (true, juce::dontSendNotification);
        exportNow();
    };
    report.setMultiLine (true);
    report.setReadOnly (true);
    report.setScrollbarsShown (true);
    report.setCaretVisible (false);
    report.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.5f, juce::Font::plain)));
    report.setColour (juce::TextEditor::backgroundColourId, panel);
    report.setColour (juce::TextEditor::textColourId, textSoft);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &zipChip, &showButton, &againButton, &report, &redoFloatButton }) addChildComponent (c);

    previewer.onStop = [this] { list.updateContent(); list.repaint(); };

    addChildComponent (licensePanel);
    licensePanel.onClose = [this] { licensePanel.setVisible (false); };
    addChildComponent (helpPanel);
    helpPanel.onClose = [this] { helpPanel.setVisible (false); };

    restoreSettings();
    refreshTemplateBox();
    updateLicenseChip();
    setSize (W, H);
    setScreen (Screen::Empty);
    startTimerHz (20);

    auto& lic = hdmm::sharedLicense();
    juce::Thread::launch ([] { auto& l = hdmm::sharedLicense(); l.checkTrialOnline(); l.revalidateIfDue(); l.checkForUpdate(); });
    if (! lic.isUnlocked()) juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<MainComponent> (this)] { if (sp) sp->showLicense(); });
}

MainComponent::~MainComponent()
{
    cancel = true;
    // a scan / export still running uses this object: let it stop first (it checks `cancel` all the time)
    for (int i = 0; i < 600 && workRunning; ++i) juce::Thread::sleep (10);
    stopTimer();
    previewer.stop();
    previewer.onStop = nullptr;
    storeSettings();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

// ---------------------------------------------------------------------------------------------------------------- settings
void MainComponent::restoreSettings()
{
    auto& p = *store.props;
    artist.setText (p.getValue ("artist"), false);
    kickBass.setToggleState (p.getBoolValue ("kickBass", false), juce::dontSendNotification);
    keepWavs.setToggleState (p.getBoolValue ("keepWavs", false), juce::dontSendNotification);
    sendsBox.setSelectedId (juce::jlimit (1, 3, p.getIntValue ("sends", 1)), juce::dontSendNotification);
    headroomBox.setSelectedId (juce::jlimit (1, 3, p.getIntValue ("headroom", 1)), juce::dontSendNotification);
    (p.getBoolValue ("float", false) ? fmt32 : fmt24).setToggleState (true, juce::dontSendNotification);
    const auto tname = p.getValue ("template");
    for (const auto& t : templates) if (str (t.name) == tname) tmpl = t;
    const auto out = p.getValue ("outputFolder");
    if (out.isNotEmpty() && juce::File::isAbsolutePath (out) && juce::File (out).isDirectory()) outputFolder = juce::File (out);
}

void MainComponent::storeSettings()
{
    auto& p = *store.props;
    p.setValue ("artist", artist.getText());
    p.setValue ("kickBass", kickBass.getToggleState());
    p.setValue ("keepWavs", keepWavs.getToggleState());
    p.setValue ("sends", sendsBox.getSelectedId());
    p.setValue ("headroom", headroomBox.getSelectedId());
    p.setValue ("float", fmt32.getToggleState());
    if (! tmplCustomised) p.setValue ("template", str (tmpl.name));
    p.setValue ("outputFolder", outputFolder.getFullPathName());
    p.saveIfNeeded();
}

sg::Settings MainComponent::currentSettings() const
{
    sg::Settings s;
    s.tmpl = tmpl;
    s.kickAndBassTogether = kickBass.getToggleState();
    s.sends = sendsBox.getSelectedId() == 2 ? sg::SendsMode::OwnStem : sendsBox.getSelectedId() == 3 ? sg::SendsMode::IntoFx : sg::SendsMode::PerStem;
    s.format = fmt32.getToggleState() ? sg::SampleFormat::Float32 : sg::SampleFormat::Pcm24;
    s.artist = artist.getText().trim().toStdString();
    s.title = title.getText().trim().toStdString();
    s.bpm = bpm.getText().getDoubleValue();
    s.key = key.getText().trim().toStdString();
    s.keepWavFolder = keepWavs.getToggleState();
    s.headroom = headroomBox.getSelectedId() == 2 ? sg::Headroom::Minus6 : headroomBox.getSelectedId() == 3 ? sg::Headroom::Both : sg::Headroom::Off;
    if (outputFolder.isDirectory()) s.outputFolder = toPath (outputFolder);
    return s;
}

// ---------------------------------------------------------------------------------------------------------------- templates
void MainComponent::refreshTemplateBox()
{
    templateBox.clear (juce::dontSendNotification);
    const int builtIn = (int) sg::builtInTemplates().size();
    for (int i = 0; i < (int) templates.size(); ++i)
    {
        if (i == builtIn) templateBox.addSectionHeading ("My templates");
        templateBox.addItem (str (templates[(size_t) i].name), i + 1);
    }
    for (int i = 0; i < (int) templates.size(); ++i)
        if (templates[(size_t) i].name == tmpl.name) templateBox.setSelectedId (i + 1, juce::dontSendNotification);
    if (tmplCustomised) templateBox.setText (str (tmpl.name) + " (changed)", juce::dontSendNotification);
}

void MainComponent::applyTemplateChoice()
{
    const int i = templateBox.getSelectedId() - 1;
    if (i < 0 || i >= (int) templates.size()) return;
    tmpl = templates[(size_t) i];
    tmplCustomised = false;
    outputs.refresh();
    storeSettings();
    resized();
    repaint();
}

void MainComponent::toggleOutput (int outputIndex)
{
    if (outputIndex < 0 || outputIndex >= (int) tmpl.outputs.size()) return;
    auto& o = tmpl.outputs[(size_t) outputIndex];
    o.enabled = ! o.enabled;
    if (kickBass.getToggleState())
    {
        // the merged KICK & BASS row switches both
        const bool hasKick = std::find (o.stems.begin(), o.stems.end(), sg::Stem::Kick) != o.stems.end();
        if (hasKick)
            for (auto& other : tmpl.outputs)
                if (std::find (other.stems.begin(), other.stems.end(), sg::Stem::Bass) != other.stems.end()) other.enabled = o.enabled;
    }
    tmplCustomised = true;
    refreshTemplateBox();
    outputs.refresh();
}

void MainComponent::saveTemplateAs()
{
    auto* aw = new juce::AlertWindow ("Save as my template", "A name for this set of stems:", juce::MessageBoxIconType::NoIcon, this);
    aw->addTextEditor ("name", juce::String (tmpl.name).upToFirstOccurrenceOf (" (", false, false) + " - mine");
    aw->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r) {
        if (safe == nullptr || r != 1) return;
        const auto name = aw->getTextEditorContents ("name").trim();
        if (name.isEmpty()) return;
        auto t = safe->tmpl;
        t.name = name.toStdString();
        if (! safe->store.saveTemplate (t)) return;
        safe->templates = sg::builtInTemplates();
        for (const auto& s : safe->store.savedTemplates()) safe->templates.push_back (s);
        safe->tmpl = t;
        safe->tmplCustomised = false;
        safe->refreshTemplateBox();
        safe->storeSettings();
    }), true);
}

// ---------------------------------------------------------------------------------------------------------------- loading
void MainComponent::chooseFolder()
{
    chooser = std::make_shared<juce::FileChooser> ("Choose the folder with your exported mixer tracks",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc) {
        if (fc.getResult().isDirectory()) load ({ fc.getResult() });
    });
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    juce::Array<juce::File> fs;
    for (const auto& f : files) fs.add (juce::File (f));
    load (fs);
}

void MainComponent::load (const juce::Array<juce::File>& in, bool wait)
{
    if (in.isEmpty()) return;
    previewer.stop();
    std::vector<sg::fs::path> files;
    sg::fs::path folder;
    for (const auto& f : in)
    {
        if (f.isDirectory()) { folder = toPath (f); break; }
        if (f.hasFileExtension ("wav")) files.push_back (toPath (f));
    }
    if (folder.empty() && files.empty())
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("No WAV files").withMessage ("Drop the folder with your exported mixer tracks "
                                      "(FL Studio: File > Export > WAV, \"Split mixer tracks\"), or the WAV files themselves.").withButton ("OK"), nullptr);
        return;
    }
    cancel = false;
    workDone = false;
    progress = 0.0f;
    {
        const juce::ScopedLock sl (workLock);
        workText = "Reading the tracks";
    }
    setScreen (Screen::Scanning);
    auto learned = std::make_shared<sg::LearnedNames> (store.learned);
    auto job = [this, folder, files, learned] {
        auto p = std::make_unique<sg::StemProject>();
        auto prog = [this] (float f, const std::string& what) {
            progress = f;
            const juce::ScopedLock sl (workLock);
            workText = str (what);
            return ! cancel.load();
        };
        const bool ok = folder.empty() ? p->scanFiles (files, learned.get(), prog) : p->scanFolder (folder, learned.get(), prog);
        const juce::ScopedLock sl (workLock);
        scanned = std::move (p);
        scanOk = ok;
        workDone = true;
    };
    if (wait) { job(); afterScan(); }
    else { workRunning = true; juce::Thread::launch ([this, job] { job(); workRunning = false; }); }
}

void MainComponent::afterScan()
{
    std::unique_ptr<sg::StemProject> p;
    bool ok;
    {
        const juce::ScopedLock sl (workLock);
        p = std::move (scanned);
        ok = scanOk;
        workDone = false;
    }
    if (p == nullptr || cancel) { setScreen (proj.tracks().empty() ? Screen::Empty : Screen::Review); return; }
    if (! ok)
    {
        juce::String msg;
        for (const auto& w : p->scanWarnings()) msg << str (w) << "\n";
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Nothing to do").withMessage (msg.isEmpty() ? juce::String ("No usable WAV files found.") : msg).withButton ("OK"), nullptr);
        setScreen (proj.tracks().empty() ? Screen::Empty : Screen::Review);
        return;
    }
    proj = std::move (*p);
    title.setText (str (proj.suggestedTitle()), false);
    bpm.setText (proj.detectedBpm() > 0 ? juce::String (proj.detectedBpm(), std::abs (proj.detectedBpm() - std::round (proj.detectedBpm())) < 0.01 ? 0 : 1) : juce::String(), false);
    key.setText (str (proj.detectedKey()), false);
    list.updateContent();
    list.scrollToEnsureRowIsOnscreen (0);
    setScreen (Screen::Review);
}

// ---------------------------------------------------------------------------------------------------------------- edits
void MainComponent::stemChanged (int i, sg::Stem s)
{
    if (i < 0 || i >= (int) proj.tracks().size()) return;
    const auto name = proj.tracks()[(size_t) i].name;
    proj.setStem (i, s);
    if (s != sg::Stem::Unassigned) { store.learned.learn (name, s); store.saveLearned(); }
    refreshAll();
}

void MainComponent::includeChanged (int i, std::optional<bool> inc)
{
    proj.setInclude (i, inc);
    refreshAll();
}

void MainComponent::setMaster (int i)
{
    proj.setMaster (i);
    refreshAll();
}

void MainComponent::togglePlay (int i)
{
    if (previewer.playingTrack == i) { previewer.stop(); list.updateContent(); list.repaint(); return; }
    if (i < 0 || i >= (int) proj.tracks().size()) return;
    const auto& t = proj.tracks()[(size_t) i];
    // start a second before its loudest half-second
    double start = 0;
    const auto& c = t.features.coarseRms;
    if (! c.empty()) start = std::max (0.0, (double) (std::max_element (c.begin(), c.end()) - c.begin()) * 0.5 - 1.0);
    if (previewer.play (toFile (t.file), start)) previewer.playingTrack = i;
    else juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("No audio output")
                                           .withMessage (ownPreviewer != nullptr ? "Could not open an audio output to play the track."
                                                                                 : "Start the audio in your DAW (the plugin plays the track through its own output).")
                                           .withButton ("OK"), nullptr);
    list.updateContent();
    list.repaint();
}

void MainComponent::refreshAll()
{
    list.updateContent();
    list.repaint();
    outputs.refresh();
    updateFileNamePreview();
    resized();
    repaint();
}

void MainComponent::updateFileNamePreview()
{
    auto s = currentSettings();
    const auto plan = proj.makePlan (s);
    fileNamePreview = str (sg::StemProject::fileName (s, 1, plan.empty() ? std::string ("KICK") : plan.front().name)) + ".wav";
    repaint (880, 560, W - 880, 60);
}

juce::String MainComponent::summaryLine() const
{
    int on = 0, buses = 0, skipped = 0, unsure = 0;
    for (const auto& t : proj.tracks())
    {
        if (t.include) ++on; else ++skipped;
        if (t.role == sg::Role::Bus) ++buses;
        if (t.include && t.stem != sg::Stem::Unassigned && t.suggestion.confidence < 0.75f && ! t.userChangedStem) ++unsure;
    }
    const int none = (int) proj.unassigned().size();
    juce::String s;
    s << (int) proj.tracks().size() << " tracks" << dot << on << " in stems" << dot << skipped << " left out";
    if (buses > 0) s << dot << buses << (buses == 1 ? " bus" : " buses");
    if (unsure > 0) s << dot << unsure << " to check";
    if (none > 0) s << dot << none << " without a stem";
    return s;
}

juce::Component* MainComponent::refreshComponentForRow (int row, bool, juce::Component* existing)
{
    auto* r = dynamic_cast<TrackRow*> (existing);
    if (r == nullptr) { delete existing; r = new TrackRow (*this); }
    r->update (row);
    return r;
}

// ---------------------------------------------------------------------------------------------------------------- export
void MainComponent::exportNow (bool wait)
{
    if (! hdmm::sharedLicense().isUnlocked()) { showLicense(); return; }
    const auto plan = proj.makePlan (currentSettings());
    if (plan.empty())
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Nothing to export").withMessage ("No track is in a stem yet.").withButton ("OK"), nullptr);
        return;
    }
    const auto none = proj.unassigned();
    auto go = [this, wait] {
        previewer.stop();
        storeSettings();
        cancel = false;
        workDone = false;
        progress = 0.0f;
        setScreen (Screen::Exporting);
        auto s = std::make_shared<sg::Settings> (currentSettings());
        auto job = [this, s] {
            auto r = proj.exportStems (*s, [this] (float f, const std::string& what) {
                progress = f;
                const juce::ScopedLock sl (workLock);
                workText = str (what);
                return ! cancel.load();
            });
            const juce::ScopedLock sl (workLock);
            result = std::move (r);
            workDone = true;
        };
        if (wait) { job(); finishExport(); }
        else { workRunning = true; juce::Thread::launch ([this, job] { job(); workRunning = false; }); }
    };
    if (! none.empty() && ! wait)
    {
        juce::String names;
        for (size_t i = 0; i < none.size() && i < 6; ++i) names << (i ? ", " : "") << str (proj.tracks()[(size_t) none[i]].name);
        if (none.size() > 6) names << " ...";
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (juce::String ((int) none.size()) + " track(s) without a stem")
                                          .withMessage (names + "\n\nThey will not be in any stem, and the sum check will say so.")
                                          .withButton ("Make stems anyway").withButton ("Go back"),
                                      [go] (int r) { if (r == 1) go(); });
        return;
    }
    go();
}

void MainComponent::finishExport()
{
    workDone = false;
    if (! result.ok)
    {
        if (result.error != "Cancelled")
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Export failed").withMessage (str (result.error)).withButton ("OK"), nullptr);
        setScreen (Screen::Review);
        return;
    }
    zipChip.zip = toFile (result.zipFile);
    report.setText (str (result.info), false);
    setScreen (Screen::Done);
}

void MainComponent::timerCallback()
{
    if (workDone)
    {
        if (current == Screen::Scanning) afterScan();
        else if (current == Screen::Exporting) finishExport();
    }
    if (current == Screen::Scanning || current == Screen::Exporting) repaint();
    if (++licenseTick % 20 == 1) updateLicenseChip();
}

void MainComponent::updateLicenseChip()
{
    {
        auto& lic = hdmm::sharedLicense();
        const auto st = lic.getState();
        juce::String chip;
        if (st == hdmm::LicenseManager::State::Licensed || st == hdmm::LicenseManager::State::NeedsOnlineCheck) chip = "Licensed";
        else if (st == hdmm::LicenseManager::State::Trial) chip = "Trial: " + juce::String ((int) std::ceil (lic.trialHoursLeft() / 24.0)) + " days left";
        else chip = "Trial ended - activate";
        const auto upd = lic.availableUpdate();
        if (upd.isNotEmpty() && st == hdmm::LicenseManager::State::Licensed) chip = "UPDATE " + upd;
        if (licenseChip.getButtonText() != chip) { licenseChip.setButtonText (chip); resized(); }
        lic.checkForUpdateIfDue();
    }
}

// ---------------------------------------------------------------------------------------------------------------- screens / layout
void MainComponent::setScreen (Screen s)
{
    current = s;
    const bool review = s == Screen::Review, done = s == Screen::Done, busyScreen = s == Screen::Scanning || s == Screen::Exporting;
    chooseButton.setVisible (s == Screen::Empty);
    cancelButton.setVisible (busyScreen);
    newButton.setVisible (review || done);
    list.setVisible (review);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &templateBox, &sendsBox, &headroomBox, &kickBass, &keepWavs, &saveTemplateButton, &outputs,
                                                                         &artist, &title, &bpm, &key, &fmt24, &fmt32, &folderButton, &makeButton })
        c->setVisible (review);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &zipChip, &showButton, &againButton, &report }) c->setVisible (done);
    bool clipped = false;
    for (const auto& e : result.stems) clipped = clipped || e.clipped;
    redoFloatButton.setVisible (done && clipped);
    if (review) { refreshTemplateBox(); outputs.refresh(); updateFileNamePreview(); }
    resized();
    repaint();
}

int MainComponent::warningBannerHeight() const
{
    if (current != Screen::Review || proj.scanWarnings().empty()) return 0;
    int lines = 0;
    for (const auto& w : proj.scanWarnings()) lines += 1 + (int) w.size() / 140;
    return juce::jmin (120, 14 + lines * 16) + 8;
}

juce::Rectangle<int> MainComponent::dropZone() const { return { 380, 150, 820, 520 }; }

void MainComponent::resized()
{
    helpButton.setBounds (W - 52, 12, 34, 32);
    licenseChip.setBounds (W - 62 - 190, 12, 190, 32);
    newButton.setBounds (W - 62 - 190 - 10 - 130, 12, 130, 32);
    chooseButton.setBounds (dropZone().getCentreX() - 90, dropZone().getBottom() - 92, 180, 40);
    cancelButton.setBounds (W / 2 - 70, 470, 140, 36);

    // review: list left, settings right
    const int rightX = 884, rightW = W - rightX - 22;
    const int listTop = 104 + warningBannerHeight();
    list.setBounds (16, listTop, rightX - 16 - 22, H - listTop - 14);
    int y = 84;
    templateBox.setBounds (rightX, y, rightW - 70, 32);
    saveTemplateButton.setBounds (rightX + rightW - 64, y, 64, 32);
    y += 40;
    kickBass.setBounds (rightX, y, rightW, 24);
    y += 28;
    sendsBox.setBounds (rightX, y, rightW, 30);
    y += 40;
    outputs.setBounds (rightX, y, rightW, outputs.preferredHeight());
    y += outputs.preferredHeight() + 14;
    // names
    y = juce::jmax (y, 500);
    artist.setBounds (rightX, y + 18, rightW / 2 - 4, 32);
    title.setBounds (rightX + rightW / 2 + 4, y + 18, rightW / 2 - 4, 32);
    bpm.setBounds (rightX, y + 56, 70, 32);
    key.setBounds (rightX + 76, y + 56, 64, 32);
    fmt24.setBounds (rightX + 152, y + 56, (rightW - 152) / 2 - 2, 32);
    fmt32.setBounds (fmt24.getRight() + 4, y + 56, rightW - 152 - fmt24.getWidth() - 4, 32);
    folderButton.setBounds (rightX + rightW - 76, y + 122, 76, 24);
    headroomBox.setBounds (rightX, y + 150, rightW, 28);
    keepWavs.setBounds (rightX, y + 182, rightW, 22);
    makeButton.setBounds (rightX, H - 66, rightW, 50);

    // done
    zipChip.setBounds (W - 22 - 420, 104, 420, 76);
    showButton.setBounds (W - 22 - 420, 192, 205, 34);
    againButton.setBounds (W - 22 - 205, 192, 205, 34);
    report.setBounds (16, 250, W - 32, H - 250 - 16);
    redoFloatButton.setBounds (110, 196, 230, 30);

    licensePanel.setBounds (getLocalBounds());
    helpPanel.setBounds (getLocalBounds());
}

void MainComponent::mouseUp (const juce::MouseEvent& e)
{
    if (current == Screen::Empty && dropZone().contains (e.getPosition())) chooseFolder();
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (background);
    // header
    g.setColour (bar);
    g.fillRect (0, 0, W, 56);
    g.setColour (line);
    g.drawHorizontalLine (55, 0.0f, (float) W);
    {
        static const std::unique_ptr<juce::Drawable> logo = juce::Drawable::createFromSVG (*juce::XmlDocument::parse (EphLogo::svg));
        float x = 18.0f;
        if (logo != nullptr)
        {
            const float h = 36.0f, w = h * EphLogo::aspect;
            logo->drawWithin (g, juce::Rectangle<float> (x, 10.0f, w, h), juce::RectanglePlacement::centred, 1.0f);
            x += w + 14.0f;
            g.setColour (line.brighter (0.3f));
            g.fillRect (x, 16.0f, 1.0f, 24.0f);
            x += 15.0f;
        }
        juce::GlyphArrangement ga, gb;
        ga.addLineOfText (font (10.5f, true).withExtraKerningFactor (0.22f), "STEMS", x, 26.0f);
        g.setColour (text);
        ga.draw (g);
        gb.addLineOfText (font (10.5f, true).withExtraKerningFactor (0.22f), "GENERATOR", x, 40.0f);
        g.setColour (lilac);
        gb.draw (g);
    }

    if (current == Screen::Empty)
    {
        // left: the FL Studio steps
        auto card = juce::Rectangle<float> (40.0f, 150.0f, 310.0f, 520.0f);
        g.setColour (panel);
        g.fillRoundedRectangle (card, 14.0f);
        g.setColour (border);
        g.drawRoundedRectangle (card.reduced (0.5f), 14.0f, 1.0f);
        caption (g, "FIRST, IN FL STUDIO", 64, 176, lilac);
        const char* steps[] = { "File  >  Export  >  WAV file", "Tick  \"Split mixer tracks\"", "A Master file in there? Great: it proves the stems add up",
                                "Start. You get a folder with one WAV per mixer track" };
        float y = 206.0f;
        for (int i = 0; i < 4; ++i)
        {
            g.setColour (accent);
            g.fillEllipse (64.0f, y, 26.0f, 26.0f);
            g.setColour (juce::Colours::white);
            g.setFont (font (13.0f, true));
            g.drawText (juce::String (i + 1), juce::Rectangle<float> (64.0f, y, 26.0f, 26.0f), juce::Justification::centred);
            g.setColour (textSoft);
            g.setFont (font (14.0f));
            g.drawFittedText (steps[i], 102, (int) y - 8, 232, 44, juce::Justification::centredLeft, 2, 1.0f);
            y += 70.0f;
        }
        g.setColour (textDim);
        g.setFont (font (12.0f));
        g.drawFittedText ("Your project itself is never touched. Messy names like \"Insert 12\" are fine: the app listens to every track.",
                          64, 520, 266, 120, juce::Justification::topLeft, 5);

        // right: drop zone
        const auto dz = dropZone().toFloat();
        g.setColour (dragOver ? accent.withAlpha (0.16f) : panel);
        g.fillRoundedRectangle (dz, 18.0f);
        juce::Path border;
        border.addRoundedRectangle (dz.reduced (1.0f), 18.0f);
        juce::Path dashed;
        const float dashes[] = { 10.0f, 7.0f };
        juce::PathStrokeType (2.0f).createDashedStroke (dashed, border, dashes, 2);
        g.setColour (dragOver ? accentHi : accent.withAlpha (0.55f));
        g.fillPath (dashed);
        // folder icon
        auto icon = juce::Rectangle<float> (dz.getCentreX() - 46.0f, dz.getY() + 110.0f, 92.0f, 70.0f);
        juce::Path f;
        f.addRoundedRectangle (icon.getX(), icon.getY() + 10.0f, icon.getWidth(), icon.getHeight() - 10.0f, 8.0f);
        f.addRoundedRectangle (icon.getX(), icon.getY(), icon.getWidth() * 0.42f, 20.0f, 6.0f);
        g.setGradientFill (juce::ColourGradient (accent2, icon.getX(), icon.getY(), accent, icon.getRight(), icon.getBottom(), false));
        g.fillPath (f);
        g.setColour (text);
        g.setFont (font (26.0f, true));
        g.drawText ("Drop your exported folder here", dz.withY (dz.getY() + 210.0f).withHeight (36.0f), juce::Justification::centred);
        g.setColour (textDim);
        g.setFont (font (14.5f));
        g.drawText ("or the WAV files themselves  " + dot + "  one click to choose it", dz.withY (dz.getY() + 252.0f).withHeight (24.0f), juce::Justification::centred);
        g.setColour (textSoft);
        g.setFont (font (13.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("Kick \xc2\xb7 Bass \xc2\xb7 Drums \xc2\xb7 Hats \xc2\xb7 Claps \xc2\xb7 Leads \xc2\xb7 Screeches \xc2\xb7 Chords \xc2\xb7 Pads \xc2\xb7 Piano \xc2\xb7 Vocals \xc2\xb7 FX \xc2\xb7 Atmos")),
                    dz.withY (dz.getY() + 296.0f).withHeight (22.0f), juce::Justification::centred);
        return;
    }

    if (current == Screen::Scanning || current == Screen::Exporting)
    {
        juce::String what;
        {
            const juce::ScopedLock sl (workLock);
            what = workText;
        }
        auto card = juce::Rectangle<float> ((float) W / 2 - 320.0f, 250.0f, 640.0f, 280.0f);
        g.setColour (panel);
        g.fillRoundedRectangle (card, 16.0f);
        g.setColour (border);
        g.drawRoundedRectangle (card.reduced (0.5f), 16.0f, 1.0f);
        g.setColour (text);
        g.setFont (font (22.0f, true));
        g.drawText (current == Screen::Scanning ? "Listening to your tracks" : "Making your stems", card.withHeight (110.0f).withY (card.getY() + 20.0f), juce::Justification::centred);
        auto barR = juce::Rectangle<float> (card.getX() + 50.0f, card.getY() + 120.0f, card.getWidth() - 100.0f, 12.0f);
        g.setColour (panelLight);
        g.fillRoundedRectangle (barR, 6.0f);
        g.setGradientFill (juce::ColourGradient (accent2, barR.getX(), 0, accent, barR.getRight(), 0, false));
        g.fillRoundedRectangle (barR.withWidth (juce::jmax (12.0f, barR.getWidth() * juce::jlimit (0.0f, 1.0f, progress.load()))), 6.0f);
        g.setColour (textDim);
        g.setFont (font (13.0f));
        g.drawText (what, barR.translated (0, 22.0f).withHeight (22.0f), juce::Justification::centred, true);
        return;
    }

    if (current == Screen::Review)
    {
        caption (g, "1   YOUR TRACKS", 24, 66, lilac);
        g.setColour (textSoft);
        g.setFont (font (12.5f, true));
        juce::String head = str (proj.projectName());
        if (proj.lengthSec() > 0)
            head << dot << (int) proj.lengthSec() / 60 << ":" << juce::String ((int) proj.lengthSec() % 60).paddedLeft ('0', 2) << dot << proj.sampleRate() << " Hz";
        g.drawText (head, 24, 80, 520, 18, juce::Justification::centredLeft, true);
        g.setColour (textDim);
        g.setFont (font (12.0f));
        g.drawText (summaryLine(), 300, 80, 562, 18, juce::Justification::centredRight, true);
        if (const int bh = warningBannerHeight(); bh > 0)
        {
            auto b = juce::Rectangle<float> (18.0f, 104.0f, 846.0f, (float) bh - 8.0f);
            g.setColour (gold.withAlpha (0.10f));
            g.fillRoundedRectangle (b, 8.0f);
            g.setColour (gold.withAlpha (0.55f));
            g.drawRoundedRectangle (b.reduced (0.5f), 8.0f, 1.0f);
            g.setColour (gold);
            g.setFont (font (12.0f));
            juce::String w;
            for (const auto& x : proj.scanWarnings()) w << (w.isEmpty() ? "" : "\n") << str (x);
            g.drawFittedText (w, b.reduced (12.0f, 6.0f).toNearestInt(), juce::Justification::centredLeft, 6, 0.9f);
        }

        // right column
        const int rightX = 884, rightW = W - rightX - 22;
        g.setColour (panel);
        g.fillRect (rightX - 18, 56, W - rightX + 18, H - 56);
        g.setColour (line);
        g.drawVerticalLine (rightX - 18, 56.0f, (float) H);
        caption (g, "2   YOUR STEMS", rightX, 66, lilac);
        const int namesY = juce::jmax (outputs.getBottom() + 14, 500);
        caption (g, "3   NAMES & FORMAT", rightX, namesY - 4, lilac);
        g.setColour (textDim);
        g.setFont (font (11.0f, true));
        g.drawText ("FIRST FILE", rightX, namesY + 94, 80, 14, juce::Justification::centredLeft);
        g.setColour (textSoft);
        g.setFont (font (11.5f));
        g.drawFittedText (fileNamePreview, rightX + 80, namesY + 90, rightW - 80, 30, juce::Justification::centredLeft, 2, 0.85f);
        g.setColour (textDim);
        g.setFont (font (11.5f));
        const auto where = outputFolder.isDirectory() ? outputFolder.getFullPathName() : juce::String ("next to your tracks");
        g.drawText ("Zip goes " + juce::String (outputFolder.isDirectory() ? "to " : "") + where, rightX, namesY + 122, rightW - 84, 24, juce::Justification::centredLeft, true);
        return;
    }

    if (current == Screen::Done)
    {
        const auto& sc = result.sum;
        const bool good = sc.verdict == sg::SumCheck::Verdict::Perfect || sc.verdict == sg::SumCheck::Verdict::MasterProcessed
                          || (sc.verdict == sg::SumCheck::Verdict::NoMaster && sc.differenceDb < -40.0f);
        const auto c = good ? juce::Colour (0xff7ee787) : gold;
        auto card = juce::Rectangle<float> (16.0f, 76.0f, (float) W - 32.0f - 440.0f, 160.0f);
        g.setColour (panel);
        g.fillRoundedRectangle (card, 14.0f);
        g.setColour (c.withAlpha (0.6f));
        g.drawRoundedRectangle (card.reduced (0.5f), 14.0f, 1.2f);
        // check mark / warning
        auto badge = juce::Rectangle<float> (card.getX() + 24.0f, card.getY() + 24.0f, 52.0f, 52.0f);
        g.setColour (c.withAlpha (0.18f));
        g.fillEllipse (badge);
        g.setColour (c);
        if (good)
        {
            juce::Path p;
            p.startNewSubPath (badge.getX() + 15.0f, badge.getCentreY());
            p.lineTo (badge.getX() + 23.0f, badge.getBottom() - 15.0f);
            p.lineTo (badge.getRight() - 13.0f, badge.getY() + 16.0f);
            g.strokePath (p, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else
        {
            g.setFont (font (30.0f, true));
            g.drawText ("!", badge, juce::Justification::centred);
        }
        g.setColour (text);
        g.setFont (font (22.0f, true));
        g.drawText (juce::String ((int) result.stems.size()) + " stems ready", card.getX() + 94.0f, card.getY() + 22.0f, card.getWidth() - 110.0f, 30.0f, juce::Justification::centredLeft);
        g.setColour (c);
        g.setFont (font (12.0f, true));
        g.drawText (good ? "SUM CHECK OK" : "CHECK THIS", card.getX() + 94.0f, card.getY() + 52.0f, 300.0f, 18.0f, juce::Justification::centredLeft);
        g.setColour (textSoft);
        g.setFont (font (13.5f));
        g.drawFittedText (str (sc.text), (int) card.getX() + 94, (int) card.getY() + 74, (int) card.getWidth() - 116, 40, juce::Justification::topLeft, 3, 0.95f);
        if (! result.warnings.empty())
        {
            juce::String w = str (result.warnings.front());
            if (result.warnings.size() > 1) w << "  (+" << (int) result.warnings.size() - 1 << " more below)";
            g.setColour (gold);
            g.setFont (font (12.5f, true));
            g.drawFittedText (w, (int) card.getX() + (redoFloatButton.isVisible() ? 340 : 94), (int) card.getY() + 118, (int) card.getWidth() - (redoFloatButton.isVisible() ? 356 : 116), 34,
                              juce::Justification::centredLeft, 2, 0.9f);
        }
    }
}
