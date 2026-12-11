#include "DryWetEditor.h"

namespace DryWetColours
{
    const juce::Colour background { 0xff1b1d22 };
    const juce::Colour panel      { 0xff262a31 };
    const juce::Colour accent     { 0xffff8a3d };
    const juce::Colour text       { 0xffe6e6e6 };
    const juce::Colour dimText    { 0xff8a8f99 };
    const juce::Colour error      { 0xffff5a5a };
}

namespace
{
    constexpr int browseId = 1000000;
    constexpr int unloadId = 1000001;
    constexpr int emptyId  = 1000002;

    // Windows 에서 번들 안쪽 파일(X.vst3/Contents/x86_64-win/X.vst3)을 고른 경우 번들 폴더로 바꿔 줌
    juce::String bundleRootOf (const juce::String& path)
    {
        for (auto f = juce::File (path).getParentDirectory(); f != f.getParentDirectory(); f = f.getParentDirectory())
            if (f.hasFileExtension (".vst3"))
                return f.getFullPathName();

        return path;
    }
}

TMRXDryWetEditor::TMRXDryWetEditor (TMRXDryWetProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    using namespace DryWetColours;

    lookAndFeel.setColour (juce::Slider::trackColourId, accent);
    lookAndFeel.setColour (juce::Slider::backgroundColourId, panel.brighter (0.25f));
    lookAndFeel.setColour (juce::Slider::thumbColourId, text);
    lookAndFeel.setColour (juce::Slider::textBoxTextColourId, text);
    lookAndFeel.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    lookAndFeel.setColour (juce::TextButton::buttonColourId, panel.brighter (0.15f));
    lookAndFeel.setColour (juce::TextButton::textColourOffId, text);
    lookAndFeel.setColour (juce::Label::textColourId, text);
    setLookAndFeel (&lookAndFeel);

    loadButton.onClick = [this] { showLoadMenu(); };
    addAndMakeVisible (loadButton);

    statusLabel.setFont (juce::Font (juce::FontOptions (15.0f)));
    statusLabel.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (statusLabel);

    mixLabel.setText ("Mix", juce::dontSendNotification);
    mixLabel.setJustificationType (juce::Justification::centredRight);
    mixLabel.setColour (juce::Label::textColourId, dimText);
    addAndMakeVisible (mixLabel);

    mixSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    mixSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 22);
    mixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.getState(), DryWetParamIDs::mix, mixSlider);
    addAndMakeVisible (mixSlider);

    processor.addInnerPluginListener (this);

    createInnerEditor();
    updateStatus();
    updateSize();
}

TMRXDryWetEditor::~TMRXDryWetEditor()
{
    processor.removeInnerPluginListener (this);
    deleteInnerEditor();
    setLookAndFeel (nullptr);
}

//==============================================================================
void TMRXDryWetEditor::paint (juce::Graphics& g)
{
    using namespace DryWetColours;

    g.fillAll (background);

    g.setColour (panel);
    g.fillRect (getLocalBounds().removeFromTop (barHeight));

    if (innerEditor == nullptr)
    {
        g.setColour (dimText);
        g.setFont (juce::Font (juce::FontOptions (15.0f)));
        g.drawFittedText ("Click \"Load\" to choose the plugin you want to add Dry/Wet to.",
                          getLocalBounds().withTrimmedTop (barHeight).reduced (20),
                          juce::Justification::centred, 2);
    }
}

void TMRXDryWetEditor::resized()
{
    auto bar = getLocalBounds().removeFromTop (barHeight).reduced (10, 10);

    loadButton.setBounds (bar.removeFromLeft (72));
    bar.removeFromLeft (10);

    auto mixArea = bar.removeFromRight (250);
    mixLabel.setBounds (mixArea.removeFromLeft (34));
    mixSlider.setBounds (mixArea);

    statusLabel.setBounds (bar.reduced (4, 0));

    if (innerEditor != nullptr)
        innerEditor->setTopLeftPosition ((getWidth() - innerEditor->getWidth()) / 2, barHeight);
}

//==============================================================================
void TMRXDryWetEditor::innerPluginWillChange()
{
    deleteInnerEditor();
}

void TMRXDryWetEditor::innerPluginChanged()
{
    createInnerEditor();
    updateStatus();
    updateSize();
    repaint();
}

void TMRXDryWetEditor::componentMovedOrResized (juce::Component& c, bool, bool wasResized)
{
    // 안쪽 플러그인이 스스로 창 크기를 바꾸면 (크기 메뉴 등) 따라서 바꿈
    if (wasResized && &c == innerEditor.get())
        updateSize();
}

void TMRXDryWetEditor::createInnerEditor()
{
    auto* plugin = processor.getInnerPlugin();

    if (plugin == nullptr || innerEditor != nullptr)
        return;

    juce::AudioProcessorEditor* editor = plugin->hasEditor() ? plugin->createEditorIfNeeded() : nullptr;

    if (editor == nullptr) // 자체 UI 가 없는 플러그인: 기본 파라미터 UI
        editor = new juce::GenericAudioProcessorEditor (*plugin);

    innerEditor.reset (editor);
    addAndMakeVisible (*innerEditor);
    innerEditor->addComponentListener (this);
}

void TMRXDryWetEditor::deleteInnerEditor()
{
    if (innerEditor == nullptr)
        return;

    innerEditor->removeComponentListener (this);
    removeChildComponent (innerEditor.get());
    innerEditor.reset();
}

void TMRXDryWetEditor::updateSize()
{
    int width = 600, height = 220;

    if (innerEditor != nullptr)
    {
        width  = juce::jmax (width, innerEditor->getWidth());
        height = innerEditor->getHeight();
    }

    if (getWidth() == width && getHeight() == barHeight + height)
        resized();
    else
        setSize (width, barHeight + height);
}

void TMRXDryWetEditor::updateStatus()
{
    statusLabel.setText (processor.getStatusText(), juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId,
                           processor.hasError() ? DryWetColours::error : DryWetColours::text);
}

void TMRXDryWetEditor::showError (const juce::String& message)
{
    statusLabel.setText (message, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, DryWetColours::error);
}

//==============================================================================
void TMRXDryWetEditor::showLoadMenu()
{
    const auto files = processor.findInstalledPluginFiles();

    juce::PopupMenu menu;

    if (files.isEmpty())
    {
        menu.addItem (juce::PopupMenu::Item ("No VST3 plugins found in the default folders")
                          .setID (emptyId)
                          .setEnabled (false));
    }
    else if (files.size() <= 30)
    {
        for (int i = 0; i < files.size(); ++i)
            menu.addItem (i + 1, juce::File (files[i]).getFileNameWithoutExtension());
    }
    else
    {
        // 플러그인이 많으면 첫 글자별 하위 메뉴로 묶음
        juce::String currentLetter;
        juce::PopupMenu sub;

        for (int i = 0; i < files.size(); ++i)
        {
            const auto name   = juce::File (files[i]).getFileNameWithoutExtension();
            const auto letter = name.substring (0, 1).toUpperCase();

            if (letter != currentLetter && sub.getNumItems() > 0)
            {
                menu.addSubMenu (currentLetter, sub);
                sub = {};
            }

            currentLetter = letter;
            sub.addItem (i + 1, name);
        }

        if (sub.getNumItems() > 0)
            menu.addSubMenu (currentLetter, sub);
    }

    menu.addSeparator();
    menu.addItem (browseId, "Browse...");

    if (processor.getInnerPlugin() != nullptr)
        menu.addItem (unloadId, "Unload");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadButton),
                        [safe = juce::Component::SafePointer<TMRXDryWetEditor> (this), files] (int result)
    {
        if (safe == nullptr || result == 0)
            return;

        if (result == browseId)
            safe->browseForPlugin();
        else if (result == unloadId)
            safe->processor.unloadPlugin();
        else if (result >= 1 && result <= files.size())
            safe->loadFromFile (files[result - 1]);
    });
}

void TMRXDryWetEditor::browseForPlugin()
{
    auto chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;

   #if JUCE_LINUX || JUCE_BSD
    chooserFlags |= juce::FileBrowserComponent::canSelectDirectories; // 리눅스의 .vst3 는 폴더
   #endif

    const auto defaultDirs = juce::VST3PluginFormat().getDefaultLocationsToSearch();
    const auto startDir = defaultDirs.getNumPaths() > 0 ? defaultDirs[0] : juce::File();

    fileChooser = std::make_unique<juce::FileChooser> ("Choose a VST3 plugin", startDir, "*.vst3");
    fileChooser->launchAsync (chooserFlags, [safe = juce::Component::SafePointer<TMRXDryWetEditor> (this)] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();

        if (safe != nullptr && file != juce::File())
            safe->loadFromFile (bundleRootOf (file.getFullPathName()));
    });
}

void TMRXDryWetEditor::loadFromFile (const juce::String& path)
{
    juce::OwnedArray<juce::PluginDescription> types;
    processor.findPluginTypesInFile (path, types);

    if (types.isEmpty())
    {
        showError ("Couldn't read a VST3 plugin from " + juce::File (path).getFileName());
        return;
    }

    if (types.size() == 1)
    {
        loadDescription (*types[0]);
        return;
    }

    // 파일 하나에 플러그인이 여러 개 들어 있는 경우 (번들): 고르게 함
    std::vector<juce::PluginDescription> descriptions;
    juce::PopupMenu menu;

    for (auto* t : types)
    {
        descriptions.push_back (*t);
        menu.addItem ((int) descriptions.size(), t->name);
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadButton),
                        [safe = juce::Component::SafePointer<TMRXDryWetEditor> (this), descriptions] (int result)
    {
        if (safe != nullptr && result > 0)
            safe->loadDescription (descriptions[(size_t) result - 1]);
    });
}

void TMRXDryWetEditor::loadDescription (const juce::PluginDescription& desc)
{
    juce::String error;

    if (! processor.loadPlugin (desc, error))
        showError ("Couldn't load " + desc.name + ": " + error);
}
