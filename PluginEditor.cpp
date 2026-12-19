#include "PluginEditor.h"

VozAgresivaEditor::VozAgresivaEditor(VozAgresivaProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    struct ParamMeta { const char* id; const char* title; };
    const std::array<ParamMeta, 9> meta {{
        { "hpfHz",       "Corte Graves" },
        { "sibilanceHz", "Frec. De-Esser" },
        { "deEssThresh", "Umbral De-Ess" },
        { "deEssMax",    "Corte De-Ess" },
        { "crackleAmt",  "Anti-Fritura" },
        { "distClean",   "Anti-Distorsion" },
        { "compDrive",   "Ataque Nivel" },
        { "compRel",     "Soltado ms" },
        { "outGainDb",   "Salida dB" }
    }};

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& item = knobs[i];
        item.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        item.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 68, 18);
        item.slider.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xffef4444));
        item.slider.setColour(juce::Slider::thumbColourId, juce::Colour(0xfff8fafc));
        addAndMakeVisible(item.slider);

        item.label.setText(meta[i].title, juce::dontSendNotification);
        item.label.setJustificationType(juce::Justification::centred);
        item.label.setColour(juce::Label::textColourId, juce::Colour(0xffe2e8f0));
        addAndMakeVisible(item.label);

        item.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.apvts, meta[i].id, item.slider);
    }

    learnButton.onClick = [this]() { processor.learnNoise(); };
    clearButton.onClick = [this]() { processor.clearNoise(); };
    addAndMakeVisible(learnButton);
    addAndMakeVisible(clearButton);

    setSize(780, 420);
    startTimerHz(24);
}

void VozAgresivaEditor::timerCallback()
{
    deEssDb = processor.getDeEssDb();
    crackleDb = processor.getCrackleDb();
    compDb = processor.getCompDb();
    hasProf = processor.hasProfile();
    repaint();
}

void VozAgresivaEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff0f0a0a));

    g.setColour(juce::Colour(0xff271b1b));
    g.fillRoundedRectangle(16.0f, 12.0f, static_cast<float>(getWidth() - 32), 52.0f, 8.0f);

    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(19.0f, juce::Font::bold));
    g.drawText("VOZ AGRESIVA PRO  |  De-Esser + Anti-Fritura + Nivelador", 28, 18, 480, 38, juce::Justification::centredLeft);

    g.setFont(juce::FontOptions(12.0f));
    g.setColour(hasProf ? juce::Colour(0xff4ade80) : juce::Colour(0xfffbbf24));
    g.drawText(hasProf ? "Perfil listo" : "Auto-ruido", getWidth() - 360, 15, 330, 18, juce::Justification::centredRight);

    g.setColour(juce::Colour(0xffe2e8f0));
    g.drawText("De-Ess: " + juce::String(deEssDb, 1) + " dB  |  NR: " + juce::String(crackleDb, 1) + " dB  |  Comp: " + juce::String(compDb, 1) + " dB",
               getWidth() - 420, 36, 390, 18, juce::Justification::centredRight);
}

void VozAgresivaEditor::resized()
{
    const int cols = 5;
    const int rows = 2;
    const int marginX = 20;
    const int startY = 78;
    const int bottomH = 44;
    const int cellW = (getWidth() - marginX * 2) / cols;
    const int cellH = (getHeight() - startY - bottomH - 22) / rows;

    for (int i = 0; i < static_cast<int>(knobs.size()); ++i)
    {
        const int r = i / cols;
        const int c = i % cols;
        const int x = marginX + c * cellW;
        const int y = startY + r * cellH;

        knobs[i].label.setBounds(x, y, cellW, 20);
        knobs[i].slider.setBounds(x + 8, y + 22, cellW - 16, cellH - 28);
    }

    const int btnY = getHeight() - bottomH - 10;
    learnButton.setBounds(20, btnY, 160, 34);
    clearButton.setBounds(192, btnY, 150, 34);
}
