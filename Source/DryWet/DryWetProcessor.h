#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <memory>
#include <optional>
#include "dsp/DryWetMixer.h"

namespace DryWetParamIDs
{
    inline constexpr auto mix = "mix";
}

/**
    다른 VST3 플러그인을 안에 불러와서 Dry/Wet 믹스를 붙여주는 래퍼.

    - 안쪽 플러그인의 생성/교체/삭제는 항상 메시지 스레드에서만 한다.
    - 오디오 스레드는 audioLock 을 tryLock 으로만 잡는다 (교체 중이면 그 블록은 원음 통과).
    - 안쪽 플러그인 레이턴시만큼 원음을 늦추고, 같은 레이턴시를 DAW 에 보고한다.
*/
class TMRXDryWetProcessor final : public juce::AudioProcessor,
                                  private juce::AudioProcessorListener,
                                  private juce::AsyncUpdater
{
public:
    TMRXDryWetProcessor();
    ~TMRXDryWetProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return innerTailSeconds.load(); }

    int getNumPrograms() override                             { return 1; }
    int getCurrentProgram() override                          { return 0; }
    void setCurrentProgram (int) override                     {}
    const juce::String getProgramName (int) override          { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }

    //==============================================================================
    // 안쪽 플러그인 관리 (모두 메시지 스레드 전용)

    /** 기본 VST3 폴더에서 찾은 .vst3 파일 경로들 (플러그인을 실제로 로드하지는 않음). */
    juce::StringArray findInstalledPluginFiles();

    /** 파일 하나에 들어 있는 플러그인 종류들 (이 과정에서 플러그인 모듈이 로드됨). */
    void findPluginTypesInFile (const juce::String& path, juce::OwnedArray<juce::PluginDescription>& results);

    bool loadPlugin (const juce::PluginDescription&, juce::String& errorMessage,
                     const juce::MemoryBlock* stateToRestore = nullptr);
    void unloadPlugin();

    juce::AudioPluginInstance* getInnerPlugin() const noexcept { return inner.get(); }

    /** UI 상단에 보여줄 문구 (플러그인 이름 / 오류). */
    juce::String getStatusText() const;
    bool hasError() const { return statusIsError; }

    struct Listener
    {
        virtual ~Listener() = default;
        /** 안쪽 플러그인이 지워지기 직전. 에디터는 여기서 안쪽 플러그인 UI 를 지워야 한다. */
        virtual void innerPluginWillChange() = 0;
        virtual void innerPluginChanged() = 0;
    };

    void addInnerPluginListener (Listener* l)    { listeners.add (l); }
    void removeInnerPluginListener (Listener* l) { listeners.remove (l); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    struct StoredPlugin
    {
        juce::PluginDescription description;
        juce::MemoryBlock state;
    };

    void processChunk (juce::AudioBuffer<float>& buffer, int start, int numSamples, juce::MidiBuffer& midi);

    void replaceInner (std::unique_ptr<juce::AudioPluginInstance> newInner, const juce::PluginDescription& desc);
    void prepareInnerInstance (juce::AudioPluginInstance&);
    void adoptInnerLocked();
    void applyLatencyLocked (int newLatency);
    void restoreStoredPlugin (const StoredPlugin&);
    void applyPendingRestore();
    std::optional<juce::PluginDescription> resolveDescription (const juce::PluginDescription&);
    bool isThisPlugin (const juce::PluginDescription&) const;
    void setStatus (const juce::String& text, bool isError);

    void audioProcessorChanged (juce::AudioProcessor*, const juce::AudioProcessorListener::ChangeDetails&) override;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void handleAsyncUpdate() override;

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float>* mixParam = nullptr;

    juce::AudioPluginFormatManager formatManager;

    // inner 포인터 교체: loadLock(메시지 스레드끼리) + audioLock(오디오 스레드와)
    juce::CriticalSection loadLock;
    juce::SpinLock audioLock;
    std::unique_ptr<juce::AudioPluginInstance> inner;
    juce::PluginDescription innerDescription;
    int innerOutputChannels = 0;

    std::optional<StoredPlugin> pendingRestore;  // 세션 로드 후 메시지 스레드에서 로드 대기 중
    std::optional<StoredPlugin> missingPlugin;   // 로드 실패: 세션을 다시 저장해도 지워지지 않게 보관

    tmrx::DryWetMixer mixer;
    juce::AudioBuffer<float> innerBuffer;
    juce::MidiBuffer chunkMidi;

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    bool isPrepared = false;

    std::atomic<double> innerTailSeconds { 0.0 };

    juce::String statusText;
    bool statusIsError = false;

    juce::ListenerList<Listener> listeners;
    std::shared_ptr<bool> aliveToken = std::make_shared<bool> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TMRXDryWetProcessor)
};
