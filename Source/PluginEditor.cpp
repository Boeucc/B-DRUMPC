#include "PluginEditor.h"

namespace
{
    const juce::Rectangle<int> lcdArea { 38, 86, 682, 316 }, lcdBezel { 24, 72, 710, 344 },
                               padTray { 108, 432, 626, 592 }, sidePanel { 754, 72, 502, 952 };

    juce::String dbText (float db)
    {
        return db <= Kit::minDb ? "-inf dB" : (db > 0.0f ? "+" : "") + juce::String (db, 1) + " dB";
    }

    juce::String panText (float pan)
    {
        const auto amount = juce::roundToInt (std::abs (pan) * 50.0f);
        return amount == 0 ? juce::String ("C") : (pan < 0.0f ? "L" : "R") + juce::String (amount);
    }

    juce::String chokeText (uint64_t mask)
    {
        juce::StringArray names;

        for (int i = 0; i < Kit::numPads; ++i)
            if ((mask & Kit::bit (i)) != 0)
                names.add (Kit::padName (i));

        return names.isEmpty() ? juce::String ("None") : names.joinIntoString (", ");
    }
}

MainView::MainView (BDrumpcProcessor& p)
    : processor (p),
      loadButton ("Load sample", FlatButton::lcdStyle(), lcdFont (14.0f)),
      chokeButton ("None", FlatButton::panelStyle(), uiFont (13.0f, true))
{
    const auto addLabel = [this] (juce::Label& label, const juce::String& text, const juce::Font& font,
                                  juce::Justification justification = juce::Justification::centredLeft)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (font);
        label.setJustificationType (justification);
        label.setBorderSize ({});
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
    };

    const auto addSlider = [this] (juce::Slider& slider, double low, double high, double step)
    {
        slider.setRange (low, high, step);
        slider.setDoubleClickReturnValue (true, 0.0);
        addAndMakeVisible (slider);
    };

    addLabel (title, "B-DRUMPC", uiFont (30.0f, true));
    addLabel (channelLabel, "MIDI channel", uiFont (15.0f, true), juce::Justification::centredRight);
    addLabel (masterLabel, "Master", uiFont (15.0f, true), juce::Justification::centredRight);
    addLabel (masterValue, {}, uiFont (15.0f, true));

    for (int i = 1; i <= 16; ++i)
        channelBox.addItem (juce::String (i), i);

    channelBox.setTitle ("MIDI channel");
    channelBox.onChange = [this] { processor.kit.midiChannel = channelBox.getSelectedId(); edited(); };
    addAndMakeVisible (channelBox);

    addSlider (masterSlider, Kit::minDb, Kit::maxDb, 0.5);
    masterSlider.setTitle ("Master");
    masterSlider.onValueChange = [this] { processor.kit.masterDb = (float) masterSlider.getValue(); edited(); };

    addLabel (lcdName, {}, lcdFont (18.0f));
    addLabel (lcdChannels, {}, lcdFont (14.0f), juce::Justification::centredRight);
    addLabel (lcdMessage, {}, lcdFont (14.0f));
    lcdName.setColour (juce::Label::textColourId, Colours::lcdText);
    lcdChannels.setColour (juce::Label::textColourId, Colours::lcdText);
    lcdMessage.setColour (juce::Label::textColourId, Colours::lcdError);
    loadButton.onClick = [this] { chooseSample(); };
    addAndMakeVisible (loadButton);

    addLabel (bankLabel, "Bank", uiFont (14.0f, true), juce::Justification::centred);

    for (int i = 0; i < Kit::numBanks; ++i)
    {
        const auto name = juce::String::charToString (static_cast<juce::juce_wchar> ('A' + i));
        auto* button = bankButtons.add (new FlatButton (name, FlatButton::panelStyle(), uiFont (22.0f, true)));
        button->setTitle ("Bank " + name);
        button->onClick = [this, i] { selectPad (i * Kit::padsPerBank + processor.selectedPad % Kit::padsPerBank); };
        addAndMakeVisible (button);
    }

    for (int i = 0; i < Kit::padsPerBank; ++i)
    {
        auto* button = padButtons.add (new PadButton());
        const auto pad = [this, i] { return bank() * Kit::padsPerBank + i; };

        button->onHit = [this, pad]
        {
            processor.engine.triggerPad (pad());
            selectPad (pad());
        };
        button->muteButton.onClick = [this, pad]
        {
            auto& mute = processor.kit.pads[(size_t) pad()].mute;
            mute = ! mute;
            edited();
        };
        button->soloButton.onClick = [this, pad]
        {
            auto& solo = processor.kit.pads[(size_t) pad()].solo;
            solo = ! solo;
            edited();
        };
        addAndMakeVisible (button);
    }

    addLabel (padTitle, {}, uiFont (22.0f, true));
    addLabel (noteLabel, "Note", uiFont (14.0f, true));
    addLabel (outputLabel, "Output", uiFont (14.0f, true));
    addLabel (chokeLabel, "Choked by", uiFont (14.0f, true));

    for (int i = 0; i < 128; ++i)
        noteBox.addItem (Kit::noteName (i), i + 1);

    noteBox.setTitle ("Note");
    noteBox.onChange = [this] { selected().note = noteBox.getSelectedId() - 1; edited(); };
    addAndMakeVisible (noteBox);

    for (int i = 0; i < Outputs::total; ++i)
        outputBox.addItem (Outputs::name (i), i + 1);

    outputBox.setTitle ("Output");
    outputBox.onChange = [this] { selected().output = outputBox.getSelectedId() - 1; edited(); };
    addAndMakeVisible (outputBox);

    chokeButton.setTitle ("Choked by");
    chokeButton.onClick = [this]
    {
        if (chokeList.isVisible())
            chokeList.setVisible (false);
        else
            chokeList.show (processor.selectedPad, selected().chokedBy, processor.kit);
    };
    addAndMakeVisible (chokeButton);

    chokeList.onChange = [this] (uint64_t mask) { selected().chokedBy = mask; edited(); };
    chokeList.onClose = [this] { chokeList.setVisible (false); };
    addChildComponent (chokeList);

    addLabel (soundTitle, "Sound", uiFont (16.0f, true));
    addLabel (volumeLabel, "Volume", uiFont (14.0f, true), juce::Justification::centred);
    addLabel (volumeValue, {}, uiFont (13.0f, true), juce::Justification::centred);
    addLabel (panLabel, "Pan", uiFont (14.0f, true), juce::Justification::centred);
    addLabel (panValue, {}, uiFont (13.0f, true), juce::Justification::centred);

    for (auto* knob : { &volumeKnob, &panKnob })
        knob->setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);

    addSlider (volumeKnob, Kit::minDb, Kit::maxDb, 0.1);
    volumeKnob.setSkewFactorFromMidPoint (-12.0);
    volumeKnob.setTitle ("Volume");
    volumeKnob.onValueChange = [this] { selected().volumeDb = (float) volumeKnob.getValue(); edited(); };
    addSlider (panKnob, -1.0, 1.0, 0.02);
    panKnob.setTitle ("Pan");
    panKnob.onValueChange = [this] { selected().pan = (float) panKnob.getValue(); edited(); };

    setSize (width, height);
    shownRestoreCount = processor.getRestoreCount();
    refresh();
    startTimerHz (10);
}

MainView::~MainView()
{
    stopTimer();
}

void MainView::timerCallback()
{
    if (const auto count = processor.getRestoreCount(); count != shownRestoreCount)
    {
        shownRestoreCount = count;
        chokeList.setVisible (false);
        lcdMessage.setText ({}, juce::dontSendNotification);
        refresh();
    }
}

void MainView::selectPad (int pad)
{
    processor.selectedPad = pad;
    chokeList.setVisible (false);
    lcdMessage.setText ({}, juce::dontSendNotification);
    refresh();
}

void MainView::edited()
{
    refresh();
    processor.kitChanged();
}

void MainView::showError (const juce::String& message)
{
    lcdMessage.setText (message, juce::dontSendNotification);
}

void MainView::chooseSample()
{
    static juce::File lastFolder = juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    const auto pad = processor.selectedPad;
    chooser = std::make_unique<juce::FileChooser> ("Load sample to pad " + Kit::padName (pad), lastFolder,
                                                   formats.getWildcardForAllFormats());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, pad] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();

                              if (file == juce::File())
                                  return;

                              lastFolder = file.getParentDirectory();
                              const auto error = processor.loadSample (pad, file);
                              refresh();
                              showError (error);
                          });
}

void MainView::refresh()
{
    const auto& kit = processor.kit;
    const auto anySolo = std::any_of (kit.pads.begin(), kit.pads.end(), [] (auto& pad) { return pad.solo.load(); });
    const auto quietly = juce::dontSendNotification;

    channelBox.setSelectedId (kit.midiChannel, quietly);
    masterSlider.setValue (kit.masterDb, quietly);
    masterValue.setText (dbText (kit.masterDb), quietly);

    for (int i = 0; i < Kit::numBanks; ++i)
        bankButtons[i]->setToggleState (i == bank(), quietly);

    const auto sampleName = [&kit] (int pad)
    {
        const auto sample = kit.getSample (pad);
        return sample != nullptr ? sample->name : juce::String ("Empty");
    };

    for (int i = 0; i < Kit::padsPerBank; ++i)
    {
        const auto index = bank() * Kit::padsPerBank + i;
        const auto& pad = kit.pads[(size_t) index];

        PadButton::Content content;
        content.id = Kit::padName (index);
        content.note = Kit::noteName (pad.note);
        content.sampleName = sampleName (index);
        content.output = Outputs::name (pad.output);
        content.selected = index == processor.selectedPad;
        content.silent = pad.mute || (anySolo && ! pad.solo);
        content.mute = pad.mute;
        content.solo = pad.solo;
        padButtons[i]->setContent (content);
    }

    const auto& pad = selected();
    const auto heading = Kit::padName (processor.selectedPad) + " " + sampleName (processor.selectedPad);
    lcdName.setText (heading, quietly);
    padTitle.setText (heading, quietly);

    const auto sample = kit.getSample (processor.selectedPad);
    const auto channels = sample != nullptr ? sample->audio.getNumChannels() : 0;
    lcdChannels.setText (channels == 0 ? "" : channels == 1 ? "Mono" : "Stereo", quietly);

    noteBox.setSelectedId (pad.note + 1, quietly);
    outputBox.setSelectedId (pad.output + 1, quietly);
    chokeButton.setButtonText (chokeText (pad.chokedBy));
    volumeKnob.setValue (pad.volumeDb, quietly);
    volumeValue.setText (dbText (pad.volumeDb), quietly);
    panKnob.setValue (pad.pan, quietly);
    panValue.setText (panText (pad.pan), quietly);
}

void MainView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::frame);

    g.setColour (Colours::bezel);
    g.fillRoundedRectangle (lcdBezel.toFloat(), 8.0f);
    g.setColour (Colours::lcd);
    g.fillRoundedRectangle (lcdArea.toFloat(), 4.0f);
    g.setColour (Colours::padTray);
    g.fillRoundedRectangle (padTray.toFloat(), 8.0f);
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (sidePanel.toFloat(), 8.0f);
    g.setColour (Colours::divider);
    g.fillRect (sidePanel.getX() + 18, 296, sidePanel.getWidth() - 36, 1);
}

void MainView::resized()
{
    title.setBounds (24, 20, 300, 36);
    channelLabel.setBounds (780, 20, 110, 36);
    channelBox.setBounds (896, 21, 60, 34);
    masterLabel.setBounds (980, 20, 60, 36);
    masterSlider.setBounds (1046, 20, 140, 36);
    masterValue.setBounds (1192, 20, 64, 36);

    lcdName.setBounds (50, 96, 420, 28);
    lcdChannels.setBounds (480, 96, 110, 28);
    loadButton.setBounds (602, 96, 106, 28);
    lcdMessage.setBounds (50, 130, 640, 24);

    bankLabel.setBounds (24, 432, 70, 17);

    for (int i = 0; i < bankButtons.size(); ++i)
        bankButtons[i]->setBounds (24, 459 + i * 66, 70, 56);

    const auto inner = padTray.reduced (12).toFloat();
    const auto padWidth = (inner.getWidth() - 36.0f) / 4.0f, padHeight = (inner.getHeight() - 36.0f) / 4.0f;

    // Pad 1 is at the bottom left, as on an MPC.
    for (int i = 0; i < padButtons.size(); ++i)
        padButtons[i]->setBounds (juce::Rectangle<float> (inner.getX() + (float) (i % 4) * (padWidth + 12.0f),
                                                          inner.getY() + (float) (3 - i / 4) * (padHeight + 12.0f),
                                                          padWidth, padHeight).expanded (4.0f).toNearestInt());

    padTitle.setBounds (772, 86, 466, 28);
    noteLabel.setBounds (772, 122, 34, 28);
    noteBox.setBounds (808, 122, 80, 28);
    outputLabel.setBounds (900, 122, 46, 28);
    outputBox.setBounds (948, 122, 110, 28);
    chokeLabel.setBounds (1070, 122, 68, 28);
    chokeButton.setBounds (1140, 122, 98, 28);
    chokeList.setBounds (1008, 156, 230, 330);

    soundTitle.setBounds (772, 306, 100, 28);
    volumeLabel.setBounds (921, 342, 74, 18);
    volumeKnob.setBounds (926, 363, 64, 64);
    volumeValue.setBounds (921, 430, 74, 17);
    panLabel.setBounds (996, 342, 74, 18);
    panKnob.setBounds (1001, 363, 64, 64);
    panValue.setBounds (996, 430, 74, 17);
}

//==============================================================================
BDrumpcEditor::BDrumpcEditor (BDrumpcProcessor& p) : AudioProcessorEditor (p), bdrumpc (p), view (p)
{
    view.setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (view);

    constexpr auto ratio = (double) MainView::width / MainView::height;
    auto initialWidth = bdrumpc.editorWidth;

    if (initialWidth == 0)
    {
        initialWidth = MainView::width;

        // The full size does not fit on a laptop screen.
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            initialWidth = juce::jmin (initialWidth, juce::roundToInt (display->userBounds.getHeight() * 0.85 * ratio));
    }

    setResizable (true, true);
    setResizeLimits (640, 524, 2560, 2096);
    getConstrainer()->setFixedAspectRatio (ratio);
    setSize (initialWidth, juce::roundToInt (initialWidth / ratio));
}

BDrumpcEditor::~BDrumpcEditor()
{
    view.setLookAndFeel (nullptr);
}

void BDrumpcEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::frame);
}

void BDrumpcEditor::resized()
{
    bdrumpc.editorWidth = getWidth();
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / MainView::width));
}
