// 빌드된 TRMX DryWet.vst3 를 실제 VST3 호스트처럼 불러와서 검사한다.
//   사용법: WrapperHostTest <TRMX DryWet.vst3> <TMRX Test Delay.vst3>
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>
#include <functional>

using namespace juce;

namespace
{
    int failures = 0;

    void expect (const char* what, bool ok)
    {
        std::printf ("%s %s\n", ok ? "ok:  " : "FAIL:", what);
        std::fflush (stdout);
        if (! ok)
            ++failures;
    }

    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;
    constexpr int innerLatency = 64;

    bool waitFor (const std::function<bool()>& condition, int timeoutMs = 10000)
    {
        const auto end = Time::getMillisecondCounter() + (uint32) timeoutMs;

        while (Time::getMillisecondCounter() < end)
        {
            if (condition())
                return true;

            MessageManager::getInstance()->runDispatchLoopUntil (20);
        }

        return condition();
    }

    // JUCE 호스트의 VST3 상태 형식 (VST3PluginState/IComponent) 으로 래퍼 상태를 감싸고 푼다
    MemoryBlock toHostState (const XmlElement& wrapperXml)
    {
        MemoryBlock raw;
        AudioProcessor::copyXmlToBinary (wrapperXml, raw);

        XmlElement state ("VST3PluginState");
        state.createNewChildElement ("IComponent")->addTextElement (raw.toBase64Encoding());

        MemoryBlock out;
        AudioProcessor::copyXmlToBinary (state, out);
        return out;
    }

    std::unique_ptr<XmlElement> fromHostState (const MemoryBlock& hostState)
    {
        auto state = AudioProcessor::getXmlFromBinary (hostState.getData(), (int) hostState.getSize());
        if (state == nullptr)
            return {};

        auto* comp = state->getChildByName ("IComponent");
        if (comp == nullptr)
            return {};

        MemoryBlock raw;
        raw.fromBase64Encoding (comp->getAllSubText());
        return AudioProcessor::getXmlFromBinary (raw.getData(), (int) raw.getSize());
    }

    AudioProcessorParameter* findParameter (AudioProcessor& p, const String& name)
    {
        for (auto* param : p.getParameters())
            if (param->getName (64) == name)
                return param;

        return nullptr;
    }

    void setMix (AudioProcessor& p, float normalised)
    {
        if (auto* mix = findParameter (p, "Mix"))
        {
            mix->beginChangeGesture();
            mix->setValueNotifyingHost (normalised);
            mix->endChangeGesture();
        }
    }

    /** 노이즈를 흘려서 출력과 (dryGain * x[n-d] + wetGain * x[n-d]) 의 최대 오차를 잰다. */
    float measureMaxError (AudioProcessor& p, float dryGain, float wetGain, int delay)
    {
        constexpr int numBlocks = 60, skipBlocks = 20; // 앞쪽은 믹스 램프(50ms) 구간이라 제외
        Random rng (42);
        std::vector<float> input ((size_t) (numBlocks * blockSize));
        AudioBuffer<float> buffer (2, blockSize);
        MidiBuffer midi;
        float maxError = 0.0f;

        for (int b = 0; b < numBlocks; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float x = rng.nextFloat() * 2.0f - 1.0f;
                input[(size_t) (b * blockSize + i)] = x;
                buffer.setSample (0, i, x);
                buffer.setSample (1, i, x);
            }

            p.processBlock (buffer, midi);

            if (b < skipBlocks)
                continue;

            for (int i = 0; i < blockSize; ++i)
            {
                const int n = b * blockSize + i;
                const float x = input[(size_t) (n - delay)];
                const float expected = dryGain * x + wetGain * x;

                for (int ch = 0; ch < 2; ++ch)
                    maxError = jmax (maxError, std::abs (buffer.getSample (ch, i) - expected));
            }
        }

        return maxError;
    }
}

int main (int argc, char* argv[])
{
    if (argc < 3)
    {
        std::printf ("usage: WrapperHostTest <TRMX DryWet.vst3> <TMRX Test Delay.vst3>\n");
        return 2;
    }

    ScopedJuceInitialiser_GUI juceInit;

    const auto wrapperPath = String::fromUTF8 (argv[1]);
    const auto innerPath   = String::fromUTF8 (argv[2]);

    AudioPluginFormatManager formats;
    formats.addDefaultFormats();
    VST3PluginFormat vst3;

    OwnedArray<PluginDescription> wrapperTypes, innerTypes;
    vst3.findAllTypesForFile (wrapperTypes, wrapperPath);
    vst3.findAllTypesForFile (innerTypes, innerPath);

    expect ("TRMX DryWet.vst3 를 찾음", wrapperTypes.size() == 1);
    expect ("테스트 플러그인을 찾음", innerTypes.size() == 1);

    if (wrapperTypes.isEmpty() || innerTypes.isEmpty())
        return 1;

    auto createWrapper = [&]
    {
        String error;
        auto p = formats.createPluginInstance (*wrapperTypes[0], sampleRate, blockSize, error);

        if (p == nullptr)
            std::printf ("createPluginInstance failed: %s\n", error.toRawUTF8());
        else
            p->prepareToPlay (sampleRate, blockSize);

        return p;
    };

    // 1) 아무것도 안 불러왔을 때: 원음 그대로 통과
    auto wrapper = createWrapper();
    expect ("래퍼 플러그인 생성", wrapper != nullptr);
    if (wrapper == nullptr)
        return 1;

    expect ("Mix 파라미터가 DAW 에 보임", findParameter (*wrapper, "Mix") != nullptr);
    expect ("빈 래퍼는 원음 통과", measureMaxError (*wrapper, 1.0f, 0.0f, 0) < 1.0e-6f);

    // 2) 세션 로드처럼 상태로 안쪽 플러그인을 지정
    {
        XmlElement root ("TMRXDRYWET");
        root.createNewChildElement ("INNER")->addChildElement (innerTypes[0]->createXml().release());
        const auto state = toHostState (root);
        wrapper->setStateInformation (state.getData(), (int) state.getSize());
    }

    expect ("안쪽 플러그인 로드 후 레이턴시 64 를 DAW 에 보고",
            waitFor ([&] { return wrapper->getLatencySamples() == innerLatency; }));

    // 테스트 플러그인 출력 = -x[n-64]
    setMix (*wrapper, 1.0f);
    expect ("Mix 100% = 플러그인 소리 그대로", measureMaxError (*wrapper, 0.0f, -1.0f, innerLatency) < 1.0e-6f);

    setMix (*wrapper, 0.0f);
    expect ("Mix 0% = 원음 (64 샘플 지연 보정됨)", measureMaxError (*wrapper, 1.0f, 0.0f, innerLatency) < 1.0e-6f);

    setMix (*wrapper, 0.5f);
    expect ("Mix 50% = 원음과 위상반전 처리음이 완전히 상쇄 (샘플 단위 정렬)",
            measureMaxError (*wrapper, 0.5f, -0.5f, innerLatency) < 1.0e-6f);

    setMix (*wrapper, 0.25f);
    expect ("Mix 25% = 원음 75% + 처리음 25%", measureMaxError (*wrapper, 0.75f, -0.25f, innerLatency) < 1.0e-5f);

    // 3) 상태 저장 -> 새 인스턴스에 복원 (DAW 세션 저장/열기)
    MemoryBlock saved;
    wrapper->getStateInformation (saved);
    wrapper.reset();

    {
        auto xml = fromHostState (saved);
        auto* innerXml = xml != nullptr ? xml->getChildByName ("INNER") : nullptr;
        expect ("저장된 상태에 안쪽 플러그인 정보가 있음", innerXml != nullptr && innerXml->getChildByName ("PLUGIN") != nullptr);
    }

    auto restored = createWrapper();
    restored->setStateInformation (saved.getData(), (int) saved.getSize());

    expect ("복원 후 안쪽 플러그인 다시 로드됨 (레이턴시 64)",
            waitFor ([&] { return restored->getLatencySamples() == innerLatency; }));

    if (auto* mix = findParameter (*restored, "Mix"))
        expect ("복원 후 Mix 값 유지 (25%)", std::abs (mix->getValue() - 0.25f) < 0.01f);

    expect ("복원된 인스턴스 소리도 동일", measureMaxError (*restored, 0.75f, -0.25f, innerLatency) < 1.0e-5f);
    restored.reset();

    // 4) 플러그인 파일이 없는 세션: 로드는 실패해도 설정은 다시 저장할 때 보존돼야 함
    {
        auto missing = createWrapper();

        PluginDescription gone = *innerTypes[0];
        gone.fileOrIdentifier = File::getSpecialLocation (File::tempDirectory)
                                    .getChildFile ("does-not-exist/Gone.vst3").getFullPathName();
        gone.name = "Gone";

        XmlElement root ("TMRXDRYWET");
        root.createNewChildElement ("INNER")->addChildElement (gone.createXml().release());
        const auto state = toHostState (root);
        missing->setStateInformation (state.getData(), (int) state.getSize());

        MessageManager::getInstance()->runDispatchLoopUntil (500);

        MemoryBlock resaved;
        missing->getStateInformation (resaved);
        auto xml = fromHostState (resaved);
        auto* innerXml = xml != nullptr ? xml->getChildByName ("INNER") : nullptr;
        auto* descXml  = innerXml != nullptr ? innerXml->getChildByName ("PLUGIN") : nullptr;

        expect ("없는 플러그인 정보도 다시 저장할 때 보존",
                descXml != nullptr && descXml->getStringAttribute ("name") == "Gone");
        expect ("없는 플러그인이면 원음 통과 (레이턴시 0)",
                missing->getLatencySamples() == 0 && measureMaxError (*missing, 1.0f, 0.0f, 0) < 1.0e-6f);
    }

    std::printf ("\n%s\n", failures == 0 ? "All DryWet integration tests passed"
                                         : (String (failures) + " DryWet integration test(s) failed").toRawUTF8());
    return failures == 0 ? 0 : 1;
}
