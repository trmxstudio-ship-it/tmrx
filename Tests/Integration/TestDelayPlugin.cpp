// 통합 테스트용 VST3: 출력 = -입력[n - 64], 레이턴시 64 샘플 보고.
// DryWet 래퍼에서 Mix 50% 로 섞으면 원음 지연이 정확할 때만 완전히 0 이 된다.
#include <juce_audio_processors/juce_audio_processors.h>

class TestDelayProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int delaySamples = 64;

    TestDelayProcessor()
        : AudioProcessor (BusesProperties()
                              .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        setLatencySamples (delaySamples);
    }

    void prepareToPlay (double, int) override
    {
        lines.assign (2, std::vector<float> (delaySamples, 0.0f));
        pos = 0;
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
            && l.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const int n = buffer.getNumSamples();
        int p = pos;

        for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            auto& line = lines[(size_t) ch];
            p = pos;

            for (int i = 0; i < n; ++i)
            {
                const float delayed = line[(size_t) p];
                line[(size_t) p] = d[i];
                d[i] = -delayed;
                p = (p + 1) % delaySamples;
            }
        }

        pos = p;
    }

    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

private:
    std::vector<std::vector<float>> lines;
    int pos = 0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TestDelayProcessor();
}
