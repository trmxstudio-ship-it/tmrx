# TRMX Compressor2

JUCE 로 만든 컴프레서 오디오 플러그인입니다. **VST3 / AAX / AU / Standalone** 포맷을 지원합니다.

## 기능

| 파라미터 | 범위 | 설명 |
|---|---|---|
| Threshold | -60 ~ 0 dB | 컴프레션이 시작되는 레벨 |
| Ratio | 1:1 ~ 20:1 | 압축 비율 |
| Knee | 0 ~ 24 dB | 소프트 니 폭 (0 = 하드 니) |
| Attack | 0.1 ~ 200 ms | 게인 리덕션이 걸리는 속도 |
| Release | 5 ~ 2000 ms | 게인 리덕션이 풀리는 속도 |
| Makeup | -12 ~ +24 dB | 출력 보정 게인 |
| Mix | 0 ~ 100 % | Dry/Wet (패럴렐 컴프레션) |
| RMS | on/off | Peak / RMS 디텍터 선택 |

- 스테레오 링크 피드포워드 디자인 (좌우 채널에 동일한 게인 적용 → 스테레오 이미지 유지)
- 로그(dB) 도메인 attack/release 스무딩, 소프트 니
- 레이턴시 0, 모노/스테레오 지원
- 게인 리덕션(GR) 미터

## TRMX DryWet (Dry/Wet 래퍼)

Dry/Wet 노브가 없는 VST3 플러그인에 Mix 노브를 붙여 주는 래퍼 플러그인입니다.
원래 플러그인 파일은 건드리지 않고, 래퍼가 그 플러그인을 안에 불러와서 원음과 섞습니다.

사용법
1. DAW 에서 트랙에 **TRMX DryWet** 을 꽂습니다.
2. **Load** 를 눌러 설치된 VST3 목록에서 고르거나, **Browse...** 로 .vst3 파일을 직접 고릅니다.
3. 불러온 플러그인의 원래 화면이 아래에 그대로 뜨고, 위쪽 **Mix** (0~100 %) 로 섞는 양을 조절합니다.

| 항목 | 내용 |
|---|---|
| Mix | 0 % = 원음, 100 % = 플러그인 소리 (기본값 100 %). DAW 오토메이션 가능 |
| 레이턴시 보정 | 안쪽 플러그인 레이턴시(룩어헤드, 리니어 페이즈 등)만큼 원음을 늦춰서 섞고, 같은 값을 DAW 에 보고 → 위상 꼬임 없음 |
| 세션 저장 | 어떤 플러그인을 불러왔는지 + 그 플러그인 설정 + Mix 값을 DAW 세션에 함께 저장 |
| 플러그인이 없을 때 | 세션을 다른 컴퓨터에서 열어 플러그인이 없으면 원음 통과, 설정은 지우지 않고 보관 (기본 VST3 폴더에서 같은 파일 이름도 찾아봄) |
| 채널 | 모노 / 스테레오 (안쪽 플러그인의 사이드체인 입력은 꺼짐) |

제한
- DAW 오토메이션에는 Mix 만 보입니다. 안쪽 플러그인의 파라미터는 그 플러그인 화면에서 조절합니다.
- 안쪽 플러그인은 래퍼와 같은 프로세스에서 돌기 때문에, 안쪽 플러그인이 죽으면 DAW 도 같이 죽습니다.
- 불러오는 플러그인의 라이선스(정품 인증 등)는 그대로 적용됩니다. 래퍼는 각자 PC 에 설치된 플러그인을 불러올 뿐입니다.

결과물 위치: `build/TMRXDryWet_artefacts/Release/VST3/TRMX DryWet.vst3`

## 프로젝트 구조

```
CMakeLists.txt              빌드 설정 (JUCE 자동 다운로드)
Source/dsp/CompressorDSP.h  컴프레서 DSP 코어 (JUCE 비의존, 테스트 가능)
Source/PluginProcessor.*    파라미터 / 오디오 처리 / 상태 저장
Source/PluginEditor.*       UI (노브 7개 + RMS 토글 + GR 미터)
Source/dsp/DryWetMixer.h    DryWet: 레이턴시 보정 + 부드러운 Mix (JUCE 비의존, 테스트 가능)
Source/DryWet/              DryWet: 안쪽 플러그인 로드/교체/상태 저장, UI
Tests/CompressorTests.cpp   DSP 단위 테스트
Tests/DryWetMixerTests.cpp  DryWet 믹서 단위 테스트
Tests/Integration/          DryWet.vst3 를 실제로 호스트에 올려서 검사하는 통합 테스트
```

## 빌드

필요: CMake 3.22+, C++17 컴파일러 (Windows: Visual Studio 2022, macOS: Xcode, Linux: GCC/Clang)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release          # DSP + DryWet 통합 테스트
```

JUCE 는 처음 configure 할 때 자동으로 받아옵니다. 이미 받아둔 JUCE 가 있다면 `-DJUCE_DIR=/path/to/JUCE` 로 지정하세요.

결과물 위치: `build/TMRXCompressor_artefacts/Release/VST3/TRMX Compressor2.vst3`

빌드 후 DAW 플러그인 폴더로 자동 복사하려면 `-DTMRX_COPY_PLUGIN_AFTER_BUILD=ON` 을 추가하세요.

## AAX (Pro Tools) 빌드

AAX 는 Avid 정책상 SDK 를 저장소에 포함할 수 없어서 추가 절차가 필요합니다.

1. [Avid Developer](https://developer.avid.com/) 계정을 만들고 **AAX SDK** 를 다운로드합니다.
2. SDK 경로를 지정해서 configure 합니다.
   ```bash
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DAAX_SDK_PATH=/path/to/aax-sdk
   cmake --build build --config Release --target TMRXCompressor_AAX
   ```
3. 개발 중 테스트는 **Pro Tools Developer** 버전(Avid 에서 제공)에서 서명 없이 로드할 수 있습니다.
4. 일반 Pro Tools 에서 쓰거나 배포하려면 **PACE Eden 툴 (wraptool)** 로 서명해야 합니다.
   Avid 개발자 프로그램을 통해 PACE 계정을 신청하세요.

AAX 는 Windows / macOS 에서만 빌드됩니다.

## 배포 시 참고

- **macOS**: 배포하려면 Apple Developer ID 로 코드 서명 + 공증(notarization) 이 필요합니다.
- **VST3**: Steinberg VST3 SDK 는 MIT 라이선스라 별도 계약 없이 배포 가능합니다.
- **JUCE**: JUCE 8 은 AGPLv3 / 상용 라이선스 듀얼입니다. 소스를 공개하지 않는 상용 배포라면 JUCE 라이선스(Starter 는 매출 조건부 무료)를 확인하세요.
- `PLUGIN_MANUFACTURER_CODE` (`Tmrx`) / `PLUGIN_CODE` (`Tcm2`) 는 한 번 배포하면 바꾸지 마세요. 바꾸면 DAW 가 다른 플러그인으로 인식해서 기존 세션이 깨집니다.
