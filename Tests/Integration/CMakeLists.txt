# DryWet 래퍼 통합 테스트
#   TMRXTestDelay : 신호를 64 샘플 늦추고 위상을 뒤집는 테스트용 VST3 (레이턴시 64 보고)
#   WrapperHostTest: TRMX DryWet.vst3 를 호스트에 올리고 TMRXTestDelay 를 안에 불러와서 검사

juce_add_plugin(TMRXTestDelay
    COMPANY_NAME                "TMRX Studio"
    PRODUCT_NAME                "TMRX Test Delay"
    BUNDLE_ID                   com.tmrxstudio.testdelay
    PLUGIN_MANUFACTURER_CODE    Tmrx
    PLUGIN_CODE                 Ttd1
    FORMATS                     VST3
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    VST3_CATEGORIES             Fx
    COPY_PLUGIN_AFTER_BUILD     FALSE)

target_sources(TMRXTestDelay PRIVATE TestDelayPlugin.cpp)

target_compile_definitions(TMRXTestDelay PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(TMRXTestDelay
    PRIVATE
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags)

juce_add_console_app(WrapperHostTest PRODUCT_NAME "WrapperHostTest")

target_sources(WrapperHostTest PRIVATE WrapperHostTest.cpp)

target_compile_definitions(WrapperHostTest PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

target_link_libraries(WrapperHostTest
    PRIVATE
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags)

add_dependencies(WrapperHostTest TMRXDryWet_VST3 TMRXTestDelay_VST3)

add_test(NAME DryWetIntegration
         COMMAND WrapperHostTest
                 "$<GENEX_EVAL:$<TARGET_PROPERTY:TMRXDryWet_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
                 "$<GENEX_EVAL:$<TARGET_PROPERTY:TMRXTestDelay_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
