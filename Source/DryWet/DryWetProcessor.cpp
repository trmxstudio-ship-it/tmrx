#include "DryWetProcessor.h"
#include "DryWetEditor.h"

namespace
{
    constexpr auto stateTag    = "TMRXDRYWET";
    constexpr auto innerTag    = "INNER";
    constexpr auto innerData   = "STATE";
    constexpr int  maxChannels = 2;

    juce::String fileNameOf (const juce::String& path)
    {
        // 다른 OS 에서 저장된 경로일 수도 있어서 / 와 \ 둘 다 처리
        return path.fromLastOccurrenceOf ("/", false, false)
                   .fromLastOccurrenceOf ("\\", false, false);
    }
}

TMRXDryWetProcessor::TMRXDryWetProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    mixParam = apvts.getRawParameterValue (DryWetParamIDs::mix);
    formatManager.addDefaultFormats();

    mixer.setMix (mixParam->load() * 0.01f);
    mixer.prepare (currentSampleRate, maxChannels, currentBlockSize, (int) currentSampleRate * 2);

    setStatus ("No plugin loaded", false);
}

TMRXDryWetProcessor::~TMRXDryWetProcessor()
{
    aliveToken.reset();
    cancelPendingUpdate();

    if (inner != nullptr)
    {
        inner->removeListener (this);
        inner->releaseResources();
        inner.reset();
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout TMRXDryWetProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { DryWetParamIDs::mix, 1 }, "Mix",
                                                       NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
                                                       AudioParameterFloatAttributes()
                                                           .withLabel ("%")
                                                           .withStringFromValueFunction ([] (float v, int)
                                                                                         { return String (v, 0) + " %"; })));
    return layout;
}

//==============================================================================
void TMRXDryWetProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const juce::ScopedLock sl (loadLock);

    currentSampleRate = sampleRate;
    currentBlockSize  = juce::jmax (1, samplesPerBlock);

    int latency = 0;

    {
        const juce::SpinLock::ScopedLockType al (audioLock);
        isPrepared = true;

        mixer.setMix (mixParam->load() * 0.01f);
        mixer.prepare (sampleRate, maxChannels, currentBlockSize, (int) sampleRate * 2);

        if (inner != nullptr)
        {
            inner->releaseResources();
            prepareInnerInstance (*inner);
            adoptInnerLocked();
            latency = inner->getLatencySamples();
        }

        chunkMidi.ensureSize (4096);
    }

    setLatencySamples (latency);
}

void TMRXDryWetProcessor::releaseResources()
{
    const juce::ScopedLock sl (loadLock);
    const juce::SpinLock::ScopedLockType al (audioLock);

    isPrepared = false;

    if (inner != nullptr)
        inner->releaseResources();
}

bool TMRXDryWetProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return out == layouts.getMainInputChannelSet();
}

void TMRXDryWetProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    for (auto ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    // 안쪽 플러그인을 교체하는 중이면 이번 블록은 원음 그대로 통과
    const juce::SpinLock::ScopedTryLockType lock (audioLock);

    if (! lock.isLocked() || inner == nullptr || ! isPrepared)
        return;

    mixer.setMix (mixParam->load() * 0.01f);
    inner->setPlayHead (getPlayHead()); // 템포 싱크 딜레이 등을 위해 DAW 재생 정보 전달

    const int numSamples = buffer.getNumSamples();
    const int maxChunk   = mixer.getMaxBlockSize();

    if (numSamples <= maxChunk)
    {
        processChunk (buffer, 0, numSamples, midi);
        return;
    }

    // DAW 가 prepareToPlay 에서 알려준 것보다 큰 블록을 보낸 경우: 나눠서 처리
    for (int start = 0; start < numSamples; start += maxChunk)
    {
        const int len = juce::jmin (maxChunk, numSamples - start);
        chunkMidi.clear();
        chunkMidi.addEvents (midi, start, len, -start);
        processChunk (buffer, start, len, chunkMidi);
    }
}

void TMRXDryWetProcessor::processChunk (juce::AudioBuffer<float>& buffer, int start, int numSamples,
                                        juce::MidiBuffer& midi)
{
    const int numChannels = juce::jmin (buffer.getNumChannels(), getTotalNumOutputChannels(), maxChannels);

    float* io[maxChannels] = {};
    for (int ch = 0; ch < numChannels; ++ch)
        io[ch] = buffer.getWritePointer (ch, start);

    mixer.pushDry (io, numChannels, numSamples);

    // 안쪽 플러그인은 채널 수가 다를 수 있어서 (모노 전용 등) 별도 버퍼에서 처리
    innerBuffer.setSize (innerBuffer.getNumChannels(), numSamples, false, false, true);

    for (int ch = 0; ch < innerBuffer.getNumChannels(); ++ch)
    {
        if (ch < numChannels)
            innerBuffer.copyFrom (ch, 0, io[ch], numSamples);
        else
            innerBuffer.clear (ch, 0, numSamples);
    }

    inner->processBlock (innerBuffer, midi);

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const int source = ch < innerOutputChannels ? ch : (innerOutputChannels == 1 ? 0 : -1);

        if (source >= 0)
            juce::FloatVectorOperations::copy (io[ch], innerBuffer.getReadPointer (source), numSamples);
        else
            juce::FloatVectorOperations::clear (io[ch], numSamples);
    }

    mixer.mixWet (io, numChannels, numSamples);
}

//==============================================================================
juce::AudioProcessorEditor* TMRXDryWetProcessor::createEditor()
{
    return new TMRXDryWetEditor (*this);
}

void TMRXDryWetProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // 안쪽 VST3 의 상태 읽기는 메시지 스레드에서 해야 한다.
    // 잠금 순서: 메시지 매니저 -> loadLock (로드 중인 메시지 스레드와 교착되지 않게)
    const juce::MessageManagerLock mmLock;

    juce::XmlElement root (stateTag);

    if (auto params = apvts.copyState().createXml())
        root.addChildElement (params.release());

    std::optional<StoredPlugin> toSave;

    {
        const juce::ScopedLock sl (loadLock);

        if (pendingRestore.has_value())
        {
            toSave = pendingRestore;
        }
        else if (inner != nullptr)
        {
            StoredPlugin s;
            s.description = innerDescription;
            inner->getStateInformation (s.state);
            toSave = std::move (s);
        }
        else if (missingPlugin.has_value())
        {
            toSave = missingPlugin;
        }
    }

    if (toSave.has_value() && toSave->description.fileOrIdentifier.isNotEmpty())
    {
        auto* innerXml = root.createNewChildElement (innerTag);
        innerXml->addChildElement (toSave->description.createXml().release());
        innerXml->createNewChildElement (innerData)->addTextElement (toSave->state.toBase64Encoding());
    }

    copyXmlToBinary (root, destData);
}

void TMRXDryWetProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);

    if (xml == nullptr || ! xml->hasTagName (stateTag))
        return;

    if (auto* params = xml->getChildByName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*params));

    StoredPlugin stored; // description 이 비어 있으면 "안쪽 플러그인 없음"

    if (auto* innerXml = xml->getChildByName (innerTag))
    {
        if (auto* descXml = innerXml->getChildByName ("PLUGIN"))
            stored.description.loadFromXml (*descXml);

        if (auto* stateXml = innerXml->getChildByName (innerData))
            stored.state.fromBase64Encoding (stateXml->getAllSubText());
    }

    {
        const juce::ScopedLock sl (loadLock);
        pendingRestore = std::move (stored);
    }

    // VST3 플러그인 생성은 메시지 스레드에서만 가능
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        applyPendingRestore();
    }
    else
    {
        juce::MessageManager::callAsync ([weak = std::weak_ptr<bool> (aliveToken), this]
        {
            if (weak.lock() != nullptr)
                applyPendingRestore();
        });
    }
}

void TMRXDryWetProcessor::applyPendingRestore()
{
    std::optional<StoredPlugin> p;

    {
        const juce::ScopedLock sl (loadLock);
        std::swap (p, pendingRestore);
    }

    if (! p.has_value())
        return;

    if (p->description.fileOrIdentifier.isEmpty())
        unloadPlugin();
    else
        restoreStoredPlugin (*p);
}

void TMRXDryWetProcessor::restoreStoredPlugin (const StoredPlugin& stored)
{
    juce::String error;

    if (loadPlugin (stored.description, error, &stored.state))
        return;

    // 플러그인을 못 찾음 (삭제/다른 컴퓨터). 다시 저장해도 설정이 사라지지 않게 보관해 둔다.
    replaceInner (nullptr, {});

    {
        const juce::ScopedLock sl (loadLock);
        missingPlugin = stored;
    }

    setStatus ("Missing: " + stored.description.name + "  (" + error + ")", true);
    listeners.call ([] (Listener& l) { l.innerPluginChanged(); });
}

//==============================================================================
juce::StringArray TMRXDryWetProcessor::findInstalledPluginFiles()
{
    juce::StringArray files;

    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* format = formatManager.getFormat (i);
        files.addArray (format->searchPathsForPlugins (format->getDefaultLocationsToSearch(), true, false));
    }

    files.removeDuplicates (true);

    juce::StringArray result;
    for (auto& f : files)
        if (! fileNameOf (f).startsWithIgnoreCase (JucePlugin_Name))
            result.add (f);

    std::sort (result.begin(), result.end(), [] (const juce::String& a, const juce::String& b)
    {
        return fileNameOf (a).compareNatural (fileNameOf (b)) < 0;
    });

    return result;
}

void TMRXDryWetProcessor::findPluginTypesInFile (const juce::String& path,
                                                 juce::OwnedArray<juce::PluginDescription>& results)
{
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* format = formatManager.getFormat (i);

        if (format->fileMightContainThisPluginType (path))
            format->findAllTypesForFile (results, path);
    }

    for (int i = results.size(); --i >= 0;)
        if (isThisPlugin (*results[i]))
            results.remove (i);
}

bool TMRXDryWetProcessor::isThisPlugin (const juce::PluginDescription& d) const
{
    return d.name == JucePlugin_Name && d.manufacturerName == JucePlugin_Manufacturer;
}

std::optional<juce::PluginDescription> TMRXDryWetProcessor::resolveDescription (const juce::PluginDescription& desc)
{
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* format = formatManager.getFormat (i);

        if (format->getName() != desc.pluginFormatName)
            continue;

        if (format->doesPluginStillExist (desc))
            return desc;

        // 파일이 옮겨졌거나 다른 컴퓨터에서 연 세션: 기본 폴더에서 같은 파일 이름을 찾는다
        const auto wantedFile = fileNameOf (desc.fileOrIdentifier);

        for (auto& path : format->searchPathsForPlugins (format->getDefaultLocationsToSearch(), true, false))
        {
            if (! fileNameOf (path).equalsIgnoreCase (wantedFile))
                continue;

            juce::OwnedArray<juce::PluginDescription> types;
            format->findAllTypesForFile (types, path);

            for (auto* t : types)
                if (t->uniqueId == desc.uniqueId || t->name == desc.name)
                    return *t;
        }
    }

    return std::nullopt;
}

bool TMRXDryWetProcessor::loadPlugin (const juce::PluginDescription& desc, juce::String& errorMessage,
                                      const juce::MemoryBlock* stateToRestore)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (isThisPlugin (desc))
    {
        errorMessage = juce::String (JucePlugin_Name) + " can't be loaded inside itself.";
        return false;
    }

    const auto resolved = resolveDescription (desc);

    if (! resolved.has_value())
    {
        errorMessage = "Plugin file not found: " + desc.fileOrIdentifier;
        return false;
    }

    double rate;
    int maxBlock;

    {
        const juce::ScopedLock sl (loadLock);
        rate     = currentSampleRate;
        maxBlock = currentBlockSize;
    }

    auto instance = formatManager.createPluginInstance (*resolved, rate, maxBlock, errorMessage);

    if (instance == nullptr)
    {
        if (errorMessage.isEmpty())
            errorMessage = "Couldn't create the plugin.";

        return false;
    }

    if (stateToRestore != nullptr && stateToRestore->getSize() > 0)
        instance->setStateInformation (stateToRestore->getData(), (int) stateToRestore->getSize());

    replaceInner (std::move (instance), *resolved);
    return true;
}

void TMRXDryWetProcessor::unloadPlugin()
{
    replaceInner (nullptr, {});
}

//==============================================================================
void TMRXDryWetProcessor::prepareInnerInstance (juce::AudioPluginInstance& p)
{
    // 사이드체인 등 보조 버스는 끄고, 메인 버스를 래퍼와 같은 채널 구성으로 맞춘다
    const auto mainSet = getMainBusNumOutputChannels() == 1 ? juce::AudioChannelSet::mono()
                                                            : juce::AudioChannelSet::stereo();
    p.disableNonMainBuses();

    auto layout = p.getBusesLayout();

    if (! layout.inputBuses.isEmpty())
        layout.inputBuses.getReference (0) = mainSet;

    if (! layout.outputBuses.isEmpty())
        layout.outputBuses.getReference (0) = mainSet;

    p.setBusesLayout (layout); // 지원하지 않으면 플러그인 기본 구성 그대로 사용

    p.setProcessingPrecision (juce::AudioProcessor::singlePrecision);
    p.setNonRealtime (isNonRealtime());
    p.setRateAndBufferSizeDetails (currentSampleRate, currentBlockSize);

    if (isPrepared)
        p.prepareToPlay (currentSampleRate, currentBlockSize);
}

void TMRXDryWetProcessor::adoptInnerLocked()
{
    if (inner == nullptr)
    {
        innerOutputChannels = 0;
        applyLatencyLocked (0);
        return;
    }

    innerOutputChannels = inner->getTotalNumOutputChannels();
    const int channels = juce::jmax (1, inner->getTotalNumInputChannels(), innerOutputChannels);
    innerBuffer.setSize (channels, currentBlockSize, false, true, false);

    applyLatencyLocked (inner->getLatencySamples());
    mixer.reset();
}

void TMRXDryWetProcessor::applyLatencyLocked (int newLatency)
{
    newLatency = juce::jmax (0, newLatency);

    if (newLatency > mixer.getMaxLatency())
        mixer.prepare (currentSampleRate, maxChannels, currentBlockSize, newLatency * 2);

    mixer.setLatency (newLatency);
}

void TMRXDryWetProcessor::replaceInner (std::unique_ptr<juce::AudioPluginInstance> newInner,
                                        const juce::PluginDescription& desc)
{
    JUCE_ASSERT_MESSAGE_THREAD

    // 에디터가 안쪽 플러그인 UI 를 먼저 지우게 한다
    listeners.call ([] (Listener& l) { l.innerPluginWillChange(); });

    std::unique_ptr<juce::AudioPluginInstance> old;
    int latency = 0;

    {
        const juce::ScopedLock sl (loadLock);

        // 준비(prepare)는 오디오 스레드를 막지 않는 곳에서 미리 해 둔다
        if (newInner != nullptr)
            prepareInnerInstance (*newInner);

        {
            const juce::SpinLock::ScopedLockType al (audioLock);
            old = std::exchange (inner, std::move (newInner));
            innerDescription = desc;
            adoptInnerLocked();
        }

        latency = inner != nullptr ? inner->getLatencySamples() : 0;
        missingPlugin.reset();
    }

    setLatencySamples (latency);
    innerTailSeconds = inner != nullptr ? inner->getTailLengthSeconds() : 0.0;

    if (old != nullptr)
    {
        old->removeListener (this);
        old->releaseResources();
        old.reset();
    }

    if (inner != nullptr)
    {
        inner->addListener (this);
        setStatus (desc.name + (desc.manufacturerName.isNotEmpty() ? "  -  " + desc.manufacturerName : juce::String()),
                   false);
    }
    else
    {
        setStatus ("No plugin loaded", false);
    }

    listeners.call ([] (Listener& l) { l.innerPluginChanged(); });
}

void TMRXDryWetProcessor::setStatus (const juce::String& text, bool isError)
{
    statusText = text;
    statusIsError = isError;
}

juce::String TMRXDryWetProcessor::getStatusText() const
{
    return statusText;
}

//==============================================================================
void TMRXDryWetProcessor::audioProcessorChanged (juce::AudioProcessor*,
                                                 const juce::AudioProcessorListener::ChangeDetails& details)
{
    // 안쪽 플러그인이 레이턴시를 바꿈 (예: 룩어헤드 켜기). 아무 스레드에서나 올 수 있음.
    if (details.latencyChanged)
        triggerAsyncUpdate();
}

void TMRXDryWetProcessor::handleAsyncUpdate()
{
    int latency = 0;

    {
        const juce::ScopedLock sl (loadLock);

        if (inner == nullptr)
            return;

        latency = inner->getLatencySamples();
        innerTailSeconds = inner->getTailLengthSeconds();

        const juce::SpinLock::ScopedLockType al (audioLock);
        applyLatencyLocked (latency);
    }

    setLatencySamples (latency);
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TMRXDryWetProcessor();
}
