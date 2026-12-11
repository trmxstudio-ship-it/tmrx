#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DryWetProcessor.h"

/**
    상단 바: [Load] 버튼 / 플러그인 이름 / Mix 슬라이더
    그 아래: 불러온 플러그인의 원래 UI 를 그대로 붙여서 보여줌
*/
class TMRXDryWetEditor final : public juce::AudioProcessorEditor,
                               private TMRXDryWetProcessor::Listener,
                               private juce::ComponentListener
{
public:
    explicit TMRXDryWetEditor (TMRXDryWetProcessor&);
    ~TMRXDryWetEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int barHeight = 48;

private:
    void innerPluginWillChange() override;
    void innerPluginChanged() override;
    void componentMovedOrResized (juce::Component&, bool wasMoved, bool wasResized) override;

    void showLoadMenu();
    void browseForPlugin();
    void loadFromFile (const juce::String& path);
    void loadDescription (const juce::PluginDescription&);
    void showError (const juce::String& message);

    void createInnerEditor();
    void deleteInnerEditor();
    void updateSize();
    void updateStatus();

    TMRXDryWetProcessor& processor;
    juce::LookAndFeel_V4 lookAndFeel;

    juce::TextButton loadButton { "Load" };
    juce::Label statusLabel;
    juce::Label mixLabel;
    juce::Slider mixSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment;

    std::unique_ptr<juce::AudioProcessorEditor> innerEditor;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TMRXDryWetEditor)
};
