#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "VozAgresivaDSP.h"

class VozAgresivaProcessor : public juce::AudioProcessor
{
public:
    VozAgresivaProcessor();
    ~VozAgresivaProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Voz Agresiva Pro"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    juce::AudioProcessorValueTreeState apvts;

    void learnNoise() { dsp.triggerLearnNoise(); }
    void clearNoise() { dsp.triggerClearNoise(); }

    float getDeEssDb() const noexcept { return dsp.getDeEssDb(); }
    float getCrackleDb() const noexcept { return dsp.getCrackleDb(); }
    float getCompDb() const noexcept { return dsp.getCompDb(); }
    bool hasProfile() const noexcept { return dsp.hasProfile(); }

private:
    VozAgresivaDSP dsp;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VozAgresivaProcessor)
};
