// JUCE 없이 빌드되는 Dry/Wet 믹서 테스트
#include "dsp/DryWetMixer.h"

#include <cmath>
#include <cstdio>
#include <vector>

using tmrx::DryWetMixer;

static int failures = 0;

static void expect (const char* what, bool ok)
{
    std::printf ("%s %s\n", ok ? "ok:  " : "FAIL:", what);
    if (! ok)
        ++failures;
}

static float noiseSample (unsigned& seed)
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (seed >> 8) / (float) (1u << 24) * 2.0f - 1.0f;
}

// "레이턴시 L 짜리 플러그인" 을 흉내 냄: wet = gain * x[n - L]
// 믹서를 통과시킨 결과와 기대값의 최대 오차를 돌려준다 (램프가 끝난 뒤 구간만 비교).
static float runMaxError (float mix, int latency, float wetGain, int blockSize)
{
    const double fs = 48000.0;
    const int total = 48000;

    DryWetMixer mixer;
    mixer.setMix (mix);
    mixer.prepare (fs, 2, blockSize, 4096);
    mixer.setLatency (latency);
    mixer.reset();

    unsigned seed = 1234;
    std::vector<float> in ((size_t) total);
    for (auto& s : in)
        s = noiseSample (seed);

    std::vector<float> delayed ((size_t) total, 0.0f);
    for (int n = latency; n < total; ++n)
        delayed[(size_t) n] = in[(size_t) (n - latency)];

    std::vector<float> l ((size_t) blockSize), r ((size_t) blockSize);
    float maxErr = 0.0f;

    for (int start = 0; start + blockSize <= total; start += blockSize)
    {
        for (int i = 0; i < blockSize; ++i)
            l[(size_t) i] = r[(size_t) i] = in[(size_t) (start + i)];

        const float* inPtrs[] = { l.data(), r.data() };
        mixer.pushDry (inPtrs, 2, blockSize);

        // 플러그인 처리 흉내
        for (int i = 0; i < blockSize; ++i)
            l[(size_t) i] = r[(size_t) i] = wetGain * delayed[(size_t) (start + i)];

        float* ioPtrs[] = { l.data(), r.data() };
        mixer.mixWet (ioPtrs, 2, blockSize);

        for (int i = 0; i < blockSize; ++i)
        {
            const int n = start + i;
            const float expected = (1.0f - mix) * delayed[(size_t) n] + mix * wetGain * delayed[(size_t) n];
            maxErr = std::max ({ maxErr, std::abs (l[(size_t) i] - expected), std::abs (r[(size_t) i] - expected) });
        }
    }

    return maxErr;
}

int main()
{
    const float tol = 1.0e-5f;

    expect ("mix 0%   -> 레이턴시만큼 늦춘 원음",           runMaxError (0.0f, 64, -1.0f, 512) < tol);
    expect ("mix 100% -> 처리음 그대로",                    runMaxError (1.0f, 64, -1.0f, 512) < tol);
    expect ("mix 50%  -> 정확히 반반",                       runMaxError (0.5f, 64,  0.3f, 512) < tol);
    expect ("mix 50%  + 위상 반전 처리음 -> 완전 상쇄 (정렬 확인)", runMaxError (0.5f, 64, -1.0f, 512) < tol);
    expect ("레이턴시 0",                                    runMaxError (0.3f, 0,  -1.0f, 512) < tol);
    expect ("레이턴시가 블록보다 큼 (3000 > 256)",            runMaxError (0.5f, 3000, -1.0f, 256) < tol);
    expect ("블록 크기 1",                                    runMaxError (0.5f, 7, -1.0f, 1) < tol);

    // 믹스 값 변경 시 클릭 없이 램프
    {
        DryWetMixer mixer;
        mixer.setMix (1.0f);
        mixer.prepare (48000.0, 1, 4800, 0);
        mixer.setMix (0.0f);

        std::vector<float> dry (4800, 1.0f), wet (4800, 0.0f);
        const float* in[] = { dry.data() };
        float* io[] = { wet.data() };
        mixer.pushDry (in, 1, 4800);
        mixer.mixWet (io, 1, 4800);

        // 50 ms = 2400 샘플 동안 0 -> 1 로 선형 증가 (wet 이 0 이므로 출력 = dryGain)
        float maxJump = 0.0f;
        for (size_t i = 1; i < wet.size(); ++i)
            maxJump = std::max (maxJump, std::abs (wet[i] - wet[i - 1]));

        expect ("램프 중 샘플 간 변화가 작음 (클릭 없음)", maxJump < 0.001f);
        expect ("램프 중간 (1200 샘플) 에 절반 근처", std::abs (wet[1199] - 0.5f) < 0.01f);
        expect ("램프가 끝나면 목표값", wet.back() == 1.0f && mixer.getCurrentMix() == 0.0f);
    }

    expect ("최대 레이턴시를 넘으면 잘림", []
    {
        DryWetMixer m;
        m.prepare (48000.0, 2, 512, 100);
        m.setLatency (5000);
        return m.getLatency() == 100;
    }());

    if (failures == 0)
        std::printf ("\nAll DryWetMixer tests passed\n");
    else
        std::printf ("\n%d DryWetMixer test(s) failed\n", failures);

    return failures == 0 ? 0 : 1;
}
