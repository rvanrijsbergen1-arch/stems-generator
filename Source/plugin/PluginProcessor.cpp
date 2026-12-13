#include "PluginProcessor.h"

namespace
{
class Editor : public juce::AudioProcessorEditor
{
public:
    explicit Editor (StemsGeneratorProcessor& p) : juce::AudioProcessorEditor (p), main (p.mainComponent())
    {
        addAndMakeVisible (main);
        setSize (MainComponent::W, MainComponent::H);
    }
    ~Editor() override { removeChildComponent (&main); }
    void resized() override { main.setBounds (getLocalBounds()); }

private:
    MainComponent& main;
};
} // namespace

StemsGeneratorProcessor::StemsGeneratorProcessor()
    : juce::AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                             .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

StemsGeneratorProcessor::~StemsGeneratorProcessor()
{
    main = nullptr;   // before the previewer it uses
}

MainComponent& StemsGeneratorProcessor::mainComponent()
{
    if (main == nullptr) main = std::make_unique<MainComponent> (&previewer);
    return *main;
}

void StemsGeneratorProcessor::prepareToPlay (double sampleRate, int samplesPerBlock) { previewer.prepare (sampleRate, samplesPerBlock); }
void StemsGeneratorProcessor::releaseResources() { previewer.release(); }

bool StemsGeneratorProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void StemsGeneratorProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    // the song passes through untouched; a track being listened to is added on top
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear (c, 0, buffer.getNumSamples());
    previewer.render (buffer);
}

juce::AudioProcessorEditor* StemsGeneratorProcessor::createEditor() { return new Editor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StemsGeneratorProcessor(); }
