#include "PluginProcessor.h"
#include "PluginEditor.h"

VozAgresivaProcessor::VozAgresivaProcessor()
    : AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout VozAgresivaProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterFloat>("hpfHz", "Corte Graves (Hz)", 40.0f, 260.0f, 105.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("sibilanceHz", "Frec. De-Esser (Hz)", 3800.0f, 11500.0f, 6500.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("deEssThresh", "Umbral De-Esser (dB)", -45.0f, -6.0f, -24.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("deEssMax", "Corte De-Esser (dB)", 0.0f, 32.0f, 14.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("crackleAmt", "Anti-Fritura (%)", 0.0f, 100.0f, 88.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("distClean", "Anti-Distorsion (%)", 0.0f, 100.0f, 75.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("compDrive", "Ataque Nivelador (%)", 0.0f, 100.0f, 72.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("compRel", "Soltado Comp (ms)", 15.0f, 220.0f, 60.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("outGainDb", "Salida (dB)", -12.0f, 12.0f, 0.0f));

    return { params.begin(), params.end() };
}

void VozAgresivaProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    dsp.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
}

void VozAgresivaProcessor::releaseResources() {}

bool VozAgresivaProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == mainOut;
}

void VozAgresivaProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    dsp.process(
        buffer,
        apvts.getRawParameterValue("hpfHz")->load(),
        apvts.getRawParameterValue("sibilanceHz")->load(),
        apvts.getRawParameterValue("deEssThresh")->load(),
        apvts.getRawParameterValue("deEssMax")->load(),
        apvts.getRawParameterValue("crackleAmt")->load(),
        apvts.getRawParameterValue("distClean")->load(),
        apvts.getRawParameterValue("compDrive")->load(),
        apvts.getRawParameterValue("compRel")->load(),
        apvts.getRawParameterValue("outGainDb")->load()
    );
}

void VozAgresivaProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void VozAgresivaProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState && xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
}

juce::AudioProcessorEditor* VozAgresivaProcessor::createEditor()
{
    return new VozAgresivaEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VozAgresivaProcessor();
}
