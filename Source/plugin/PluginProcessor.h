#pragma once
// Stems Generator as a VST3 / AU: the same window as the app, inside the DAW. Audio passes through untouched;
// the "listen" button of a track plays it through this plugin's output (put it on the master).
#include "../app/MainComponent.h"

#include <juce_audio_processors/juce_audio_processors.h>

class StemsGeneratorProcessor : public juce::AudioProcessor
{
public:
    StemsGeneratorProcessor();
    ~StemsGeneratorProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Stems Generator"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    /** The window lives as long as the plugin, so the loaded tracks stay when the editor is closed and reopened. */
    MainComponent& mainComponent();

private:
    Previewer previewer { false };
    std::unique_ptr<MainComponent> main;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemsGeneratorProcessor)
};
