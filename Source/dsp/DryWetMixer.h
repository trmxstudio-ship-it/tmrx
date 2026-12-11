#pragma once

// JUCE 에 의존하지 않는 Dry/Wet 믹서.
//
// 래퍼 안의 플러그인이 레이턴시(룩어헤드, 리니어 페이즈 등)를 갖고 있으면
// 원음(dry)을 같은 만큼 늦춰야 섞었을 때 콤 필터링(위상 꼬임)이 생기지 않는다.
//
// 사용 순서 (오디오 블록마다):
//   pushDry (입력)      -> 원음을 딜레이 라인에 넣고 레이턴시만큼 늦춘 원음을 보관
//   ...안쪽 플러그인 처리...
//   mixWet  (처리 결과)  -> 보관한 원음과 섞어서 덮어씀

#include <algorithm>
#include <cmath>
#include <vector>

namespace tmrx
{

class DryWetMixer
{
public:
    /** 오디오 스레드 밖에서 호출 (메모리 할당). */
    void prepare (double sampleRate, int numChannels, int maxBlockSize, int maxLatencySamples)
    {
        channels     = std::max (1, numChannels);
        maxBlock     = std::max (1, maxBlockSize);
        maxLatency   = std::max (0, maxLatencySamples);
        ringSize     = maxLatency + 1;
        rampLength   = std::max (1, (int) (sampleRate * rampSeconds));

        ring.assign ((size_t) channels, std::vector<float> ((size_t) ringSize, 0.0f));
        dry.assign  ((size_t) channels, std::vector<float> ((size_t) maxBlock, 0.0f));

        latency = std::min (latency, maxLatency);
        reset();
    }

    /** 딜레이 라인을 비우고 믹스 값을 목표값으로 즉시 맞춘다. */
    void reset()
    {
        for (auto& r : ring)
            std::fill (r.begin(), r.end(), 0.0f);

        writePos  = 0;
        current   = target;
        rampLeft  = 0;
    }

    /** 원음 지연량(샘플). maxLatencySamples 를 넘으면 잘린다. */
    void setLatency (int samples) noexcept   { latency = std::clamp (samples, 0, maxLatency); }
    int  getLatency() const noexcept         { return latency; }
    int  getMaxLatency() const noexcept      { return maxLatency; }
    int  getMaxBlockSize() const noexcept    { return maxBlock; }

    /** 0 = 원음만, 1 = 처리음만. 값이 바뀌면 rampSeconds 동안 부드럽게 이동. */
    void setMix (float wetProportion) noexcept
    {
        wetProportion = std::clamp (wetProportion, 0.0f, 1.0f);

        if (std::abs (wetProportion - target) < 1.0e-7f)
            return;

        target   = wetProportion;
        rampLeft = rampLength;
        step     = (target - current) / (float) rampLength;
    }

    float getCurrentMix() const noexcept { return current; }

    /** numSamples 는 maxBlockSize 이하여야 한다. */
    void pushDry (const float* const* input, int numChannels, int numSamples) noexcept
    {
        numSamples  = std::min (numSamples, maxBlock);
        numChannels = std::min (numChannels, channels);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* r   = ring[(size_t) ch].data();
            auto* out = dry[(size_t) ch].data();
            int w = writePos;

            for (int i = 0; i < numSamples; ++i)
            {
                r[w] = input[ch][i];

                int readPos = w - latency;
                if (readPos < 0)
                    readPos += ringSize;

                out[i] = r[readPos];

                if (++w == ringSize)
                    w = 0;
            }
        }

        writePos = (writePos + numSamples) % ringSize;
    }

    /** io 에는 처리된(wet) 신호가 들어 있어야 하고, 결과로 덮어쓴다. */
    void mixWet (float* const* io, int numChannels, int numSamples) noexcept
    {
        numSamples  = std::min (numSamples, maxBlock);
        numChannels = std::min (numChannels, channels);

        if (rampLeft == 0 && current >= 1.0f)
            return; // 100% wet: 그대로

        for (int i = 0; i < numSamples; ++i)
        {
            if (rampLeft > 0)
            {
                current += step;
                if (--rampLeft == 0)
                    current = target;
            }

            const float wetGain = current;
            const float dryGain = 1.0f - current;

            for (int ch = 0; ch < numChannels; ++ch)
                io[ch][i] = io[ch][i] * wetGain + dry[(size_t) ch][(size_t) i] * dryGain;
        }
    }

    static constexpr double rampSeconds = 0.05;

private:
    int channels = 1, maxBlock = 1, maxLatency = 0, ringSize = 1;
    int latency = 0, writePos = 0;

    float target = 1.0f, current = 1.0f, step = 0.0f;
    int rampLeft = 0, rampLength = 1;

    std::vector<std::vector<float>> ring;
    std::vector<std::vector<float>> dry;
};

} // namespace tmrx
