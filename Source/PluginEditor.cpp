#include "PluginEditor.h"

namespace
{
    const juce::Rectangle<int> lcdArea { 38, 86, 682, 316 }, lcdBezel { 24, 72, 710, 344 },
                               padTray { 108, 432, 626, 592 };

    const juce::String presetExtension (".bdrumpc");

    juce::File presetFolder()
    {
        const auto library = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);     // ~/Library
        return library.getChildFile ("Audio/Presets/Boeucc/B-DRUMPC");
    }

    /** Shows the interface of an effect, or a plain list of its settings if it has none. */
    class EffectWindow final : public juce::DocumentWindow
    {
    public:
        EffectWindow (const juce::String& name, juce::AudioPluginInstance& instance, std::function<void()> onCloseButton)
            : DocumentWindow (name, Colours::frame, closeButton), onClose (std::move (onCloseButton))
        {
            auto* editor = instance.createEditorAndMakeActive();

            if (editor == nullptr)
                editor = new juce::GenericAudioProcessorEditor (instance);

            setUsingNativeTitleBar (true);
            setContentOwned (editor, true);
            setResizable (editor->isResizable(), false);
            setAlwaysOnTop (true);      // the window of the DAW would cover it
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        ~EffectWindow() override                { clearContentComponent(); }
        void closeButtonPressed() override      { juce::MessageManager::callAsync (onClose); }

    private:
        std::function<void()> onClose;
    };
}

MainView::MainView (BDrumpcProcessor& p)
    : processor (p),
      presetButton ("Preset", FlatButton::panelStyle(), uiFont (15.0f, true)),
      s950Button ("S950 on all pads", FlatButton::panelStyle(), uiFont (15.0f, true)),
      display (p),
      panel (p)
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

    addLabel (title, "B-DRUMPC", uiFont (30.0f, true));
    addLabel (versionLabel, "Version " BDRUMPC_VERSION, uiFont (13.0f), juce::Justification::centred);
    addLabel (channelLabel, "MIDI channel", uiFont (15.0f, true), juce::Justification::centredRight);
    addLabel (masterLabel, "Master", uiFont (15.0f, true), juce::Justification::centredRight);
    addLabel (masterValue, {}, uiFont (15.0f, true));

    for (int i = 1; i <= 16; ++i)
        channelBox.addItem (juce::String (i), i);

    channelBox.setTitle ("MIDI channel");
    channelBox.onChange = [this] { processor.kit.midiChannel = channelBox.getSelectedId(); edited(); };
    addAndMakeVisible (channelBox);

    presetButton.onClick = [this] { showPresetMenu(); };
    addAndMakeVisible (presetButton);

    for (int i = 0; i < EffectRack::numSlots; ++i)
    {
        const auto name = "FX " + juce::String (i + 1);
        addLabel (*effectLabels.add (new juce::Label()), name, uiFont (15.0f, true));
        auto* button = effectButtons.add (new FlatButton ("Load VST3", FlatButton::panelStyle(), uiFont (14.0f, true)));
        button->setTitle (name);
        button->onClick = [this, i]
        {
            if (processor.effects.getInstance (i) != nullptr)
                openEffect (i);
            else
                showEffectMenu (i);
        };
        addAndMakeVisible (button);

        auto* menuButton = effectMenuButtons.add (new FlatButton ("...", FlatButton::panelStyle(), uiFont (14.0f, true)));
        menuButton->setTitle (name + " menu");
        menuButton->onClick = [this, i] { showEffectMenu (i); };
        addChildComponent (menuButton);
    }

    // The window of an effect must be closed before the effect goes away.
    processor.effects.onSlotChanging = [this] (int slot) { effectWindows[(size_t) slot].reset(); };

    s950Button.onClick = [this]
    {
        auto& everywhere = processor.kit.s950OnAllPads;
        everywhere = ! everywhere;
        edited();
    };
    addAndMakeVisible (s950Button);

    masterSlider.setRange (Kit::minDb, Kit::maxDb, 0.5);
    masterSlider.setDoubleClickReturnValue (true, 0.0);
    addAndMakeVisible (masterSlider);
    masterSlider.setTitle ("Master");
    masterSlider.onValueChange = [this] { processor.kit.masterDb = (float) masterSlider.getValue(); edited(); };

    display.onEdit = [this] { edited(); };
    display.onLoad = [this] { chooseSample(); };
    display.onClear = [this] (juce::Component& button) { showClearMenu (button); };
    display.onAssigned = [this] (int firstPad)
    {
        // The slices may have replaced the sample that is shown.
        display.reset();
        panel.reset();
        showBank (firstPad / Kit::padsPerBank);
    };
    display.onDragOverPads = [this] (juce::Point<int> position, bool dropped) { return dragSlice (position, dropped); };
    addAndMakeVisible (display);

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
        button->onRelease = [this] { processor.engine.releasePad (processor.selectedPad); };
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

    panel.onEdit = [this] { edited(); };
    panel.onMessage = [this] (const juce::String& message) { display.showMessage (message); };
    addAndMakeVisible (panel);

    setSize (width, height);
    shownRestoreCount = processor.getRestoreCount();
    panel.reset();
    refresh();
    startTimerHz (10);
}

MainView::~MainView()
{
    stopTimer();
    processor.effects.onSlotChanging = nullptr;
}

void MainView::timerCallback()
{
    if (const auto count = processor.getRestoreCount(); count != shownRestoreCount)
    {
        shownRestoreCount = count;
        panel.reset();
        display.reset();
        refresh();

        juce::StringArray missing;

        for (int i = 0; i < EffectRack::numSlots; ++i)
            if (processor.effects.isMissing (i))
                missing.add (processor.effects.getName (i));

        if (! missing.isEmpty())
            display.showMessage ("Effects not found on this computer: " + missing.joinIntoString (", "));
    }
}

void MainView::selectPad (int pad)
{
    // Hitting the same pad again keeps the values typed in the panel.
    if (std::exchange (processor.selectedPad, pad) != pad)
    {
        panel.reset();
        display.reset();
    }

    display.showMessage ({});
    showBank (pad / Kit::padsPerBank);
}

void MainView::showBank (int bankToShow)
{
    processor.shownBank = bankToShow;
    refresh();
}

int MainView::dragSlice (juce::Point<int> screenPosition, bool dropped)
{
    const auto isOver = [screenPosition] (const juce::Component& component)
    {
        return component.getLocalBounds().contains (component.getLocalPoint (nullptr, screenPosition));
    };

    for (int i = 0; i < Kit::numBanks; ++i)
        if (isOver (*bankButtons[i]))
            processor.shownBank = i;

    auto pad = -1;

    for (int i = 0; i < Kit::padsPerBank; ++i)
        if (isOver (*padButtons[i]))
            pad = bank() * Kit::padsPerBank + i;

    dropPad = dropped ? -1 : pad;
    refresh();
    return pad;
}

void MainView::edited()
{
    refresh();
    processor.kitChanged();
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
                              panel.reset();
                              display.reset();
                              refresh();
                              display.showMessage (error);
                          });
}

void MainView::showPresetMenu()
{
    juce::PopupMenu menu;
    menu.addItem ("Init", [this]
    {
        display.ask ("Init empties all the pads and resets every setting. Continue?", "Init", [this] { processor.init(); timerCallback(); });
    });
    menu.addSeparator();
    menu.addItem ("Save preset...", [this] { choosePresetToSave(); });
    menu.addItem ("Load preset...", [this] { choosePresetToLoad(); });

    auto files = presetFolder().findChildFiles (juce::File::findFiles, false, "*" + presetExtension);

    if (! files.isEmpty())
    {
        files.sort();
        menu.addSeparator();

        for (const auto& file : files)
            menu.addItem (file.getFileNameWithoutExtension(), [this, file] { loadPreset (file); });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton).withDeletionCheck (*this));
}

void MainView::choosePresetToSave()
{
    presetFolder().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save preset", presetFolder().getChildFile ("My kit" + presetExtension), "*" + presetExtension);

    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto chosen = fc.getResult();

                              if (chosen == juce::File())
                                  return;

                              const auto hasExtension = chosen.hasFileExtension (presetExtension);
                              const auto file = hasExtension ? chosen : chosen.getSiblingFile (chosen.getFileName() + presetExtension);
                              const auto save = [this, file] { display.showMessage (processor.savePreset (file)); };

                              // The dialog has only asked about the name without the extension.
                              if (! hasExtension && file.existsAsFile())
                                  display.ask ("The preset " + file.getFileNameWithoutExtension() + " already exists. Replace it?", "Replace", save);
                              else
                                  save();
                          });
}

void MainView::choosePresetToLoad()
{
    chooser = std::make_unique<juce::FileChooser> ("Load preset", presetFolder(), "*" + presetExtension);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (const auto file = fc.getResult(); file != juce::File())
                                  loadPreset (file);
                          });
}

void MainView::loadPreset (const juce::File& file)
{
    display.ask ("Load preset " + file.getFileNameWithoutExtension() + "? It replaces all the pads and every setting.", "Load", [this, file]
    {
        const auto error = processor.loadPreset (file);
        timerCallback();
        display.showMessage (error);
    });
}

void MainView::showClearMenu (juce::Component& button)
{
    const auto pad = processor.selectedPad;

    juce::PopupMenu menu;
    menu.addSectionHeader ("Pad " + Kit::padName (pad));
    menu.addItem ("Initialize pad", [this, pad]
    {
        display.ask ("Initialize pad " + Kit::padName (pad) + "? This removes its sample and resets all its settings.", "Initialize", [this, pad]
        {
            processor.initPad (pad);
            panel.reset();
            display.reset();
            refresh();
        });
    });
    menu.addItem ("Replace sample, keep settings...", [this] { chooseSample(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withDeletionCheck (*this));
}

void MainView::showEffectMenu (int slot)
{
    const auto& effects = processor.effects;
    const auto name = effects.getName (slot);
    const auto isLoaded = effects.getInstance (slot) != nullptr;

    juce::PopupMenu installed;

    for (const auto& file : EffectRack::findInstalled())
        if (const auto fileName = file.getFileNameWithoutExtension(); fileName != processor.getName())
            installed.addItem (fileName, [this, slot, file] { chooseEffect (slot, file); });

    if (installed.getNumItems() == 0)
        installed.addItem ("No VST3 plug-ins found", false, false, nullptr);

    juce::PopupMenu menu;

    if (name.isEmpty())
    {
        menu = std::move (installed);
    }
    else
    {
        menu.addSectionHeader (isLoaded ? name : name + " (not found)");
        menu.addItem ("Open", isLoaded, false, [this, slot] { openEffect (slot); });
        menu.addSubMenu ("Replace with", installed);
        menu.addItem ("Remove", [this, slot] { processor.removeEffect (slot); refresh(); });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (effectButtons[slot]).withDeletionCheck (*this));
}

void MainView::chooseEffect (int slot, const juce::File& file)
{
    const auto found = EffectRack::findEffects (file);

    if (found.isEmpty())
        display.showMessage (file.getFileNameWithoutExtension() + " can't be used: it has no effect that this plug-in can load");
    else if (found.size() == 1)
        loadEffect (slot, found.getReference (0));
    else
    {
        // Some files hold many effects.
        juce::PopupMenu menu;

        for (const auto& description : found)
            menu.addItem (description.name, [this, slot, description] { loadEffect (slot, description); });

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (effectButtons[slot]).withDeletionCheck (*this));
    }
}

void MainView::loadEffect (int slot, const juce::PluginDescription& description)
{
    const auto error = processor.loadEffect (slot, description);
    refresh();
    display.showMessage (error);

    if (error.isEmpty())
        openEffect (slot);
}

void MainView::openEffect (int slot)
{
    // Always a new window: the DAW can close or hide the old one without a notice, and it would never come back.
    auto& window = effectWindows[(size_t) slot];
    window.reset();

    if (auto* instance = processor.effects.getInstance (slot))
        window = std::make_unique<EffectWindow> ("FX " + juce::String (slot + 1) + ": " + processor.effects.getName (slot), *instance,
                                                 [safe = juce::Component::SafePointer<MainView> (this), slot]
                                                 {
                                                     if (safe != nullptr)
                                                         safe->effectWindows[(size_t) slot].reset();
                                                 });
}

void MainView::refresh()
{
    const auto& kit = processor.kit;
    const auto anySolo = std::any_of (kit.pads.begin(), kit.pads.end(), [] (auto& pad) { return pad.solo.load(); });
    const auto quietly = juce::dontSendNotification;

    channelBox.setSelectedId (kit.midiChannel, quietly);
    s950Button.setToggleState (kit.s950OnAllPads, quietly);
    masterSlider.setValue (kit.masterDb, quietly);
    masterValue.setText (dbText (kit.masterDb), quietly);

    for (int i = 0; i < EffectRack::numSlots; ++i)
    {
        const auto name = processor.effects.getName (i);
        effectButtons[i]->setButtonText (name.isEmpty() ? "Load VST3" : processor.effects.isMissing (i) ? "Missing: " + name : name);

        const auto isLoaded = processor.effects.getInstance (i) != nullptr;
        effectButtons[i]->setSize (isLoaded ? 66 : 86, 34);
        effectMenuButtons[i]->setVisible (isLoaded);
    }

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
        content.id = Kit::padName (index) + (kit.usesS950 (index) ? "  S950" : "");
        content.note = Kit::noteName (pad.note);
        content.sampleName = sampleName (index);
        content.output = Outputs::name (pad.output);
        content.selected = index == processor.selectedPad;
        content.silent = pad.mute || (anySolo && ! pad.solo);
        content.mute = pad.mute;
        content.solo = pad.solo;
        content.dropTarget = index == dropPad;
        padButtons[i]->setContent (content);
    }

    display.refresh();
    panel.refresh();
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
}

void MainView::resized()
{
    title.setBounds (24, 20, 176, 36);
    presetButton.setBounds (206, 21, 84, 34);

    for (int i = 0; i < EffectRack::numSlots; ++i)
    {
        effectLabels[i]->setBounds (304 + i * 126, 20, 32, 36);
        effectButtons[i]->setBounds (337 + i * 126, 21, effectMenuButtons[i]->isVisible() ? 66 : 86, 34);
        effectMenuButtons[i]->setBounds (405 + i * 126, 21, 18, 34);
    }

    channelLabel.setBounds (684, 20, 96, 36);
    channelBox.setBounds (786, 21, 56, 34);
    s950Button.setBounds (856, 21, 138, 34);
    masterLabel.setBounds (1000, 20, 46, 36);
    masterSlider.setBounds (1046, 20, 140, 36);
    masterValue.setBounds (1192, 20, 64, 36);

    display.setTopLeftPosition (lcdArea.getPosition());

    bankLabel.setBounds (24, 432, 70, 17);
    versionLabel.setBounds (20, 1004, 78, 18);

    for (int i = 0; i < bankButtons.size(); ++i)
        bankButtons[i]->setBounds (24, 459 + i * 66, 70, 56);

    const auto inner = padTray.reduced (12).toFloat();
    const auto padWidth = (inner.getWidth() - 36.0f) / 4.0f, padHeight = (inner.getHeight() - 36.0f) / 4.0f;

    // Pad 1 is at the bottom left, as on an MPC.
    for (int i = 0; i < padButtons.size(); ++i)
        padButtons[i]->setBounds (juce::Rectangle<float> (inner.getX() + (float) (i % 4) * (padWidth + 12.0f),
                                                          inner.getY() + (float) (3 - i / 4) * (padHeight + 12.0f),
                                                          padWidth, padHeight).expanded (4.0f).toNearestInt());

    panel.setTopLeftPosition (754, 72);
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
