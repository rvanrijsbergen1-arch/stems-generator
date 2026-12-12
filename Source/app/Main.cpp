// Stems Generator by EPH SAMPLES - standalone app.
#include "MainComponent.h"

class StemsGeneratorApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Stems Generator"; }
    const juce::String getApplicationVersion() override { return SG_VERSION; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
        window = std::make_unique<Window>();
        // a folder or WAVs given on the command line (or dropped on the app icon) are loaded straight away
        juce::Array<juce::File> files;
        for (const auto& a : juce::StringArray::fromTokens (commandLine, true))
        {
            const juce::File f (a.unquoted());
            if (juce::File::isAbsolutePath (a.unquoted()) && f.exists()) files.add (f);
        }
        if (! files.isEmpty()) window->main->load (files);
    }
    void shutdown() override { window = nullptr; }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

private:
    struct Window : public juce::DocumentWindow
    {
        Window() : juce::DocumentWindow ("Stems Generator", juce::Colour (0xff0d0a18), juce::DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            main = new MainComponent();
            setContentOwned (main, true);
            setResizable (false, false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
        MainComponent* main = nullptr;
    };
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (StemsGeneratorApp)
