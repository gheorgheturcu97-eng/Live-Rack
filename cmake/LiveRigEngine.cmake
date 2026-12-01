# Shared engine + session sources.
#
# JUCE modules are CMake INTERFACE libraries that compile their sources into
# each consuming target, so the engine is added to each executable as sources
# rather than as a separate static library (avoids duplicate JUCE symbols).

set(LIVERIG_SRC_DIR ${CMAKE_CURRENT_LIST_DIR}/../src)

set(LIVERIG_ENGINE_SOURCES
    ${LIVERIG_SRC_DIR}/engine/EngineTypes.cpp
    ${LIVERIG_SRC_DIR}/engine/ChannelMap.cpp
    ${LIVERIG_SRC_DIR}/engine/MeterBank.cpp
    ${LIVERIG_SRC_DIR}/engine/MeterMath.cpp
    ${LIVERIG_SRC_DIR}/engine/PerformanceMonitor.cpp
    ${LIVERIG_SRC_DIR}/engine/PassthroughProcessor.cpp
    ${LIVERIG_SRC_DIR}/engine/EngineConfig.cpp
    ${LIVERIG_SRC_DIR}/engine/DeviceDiscovery.cpp
    ${LIVERIG_SRC_DIR}/engine/AudioEngine.cpp
    ${LIVERIG_SRC_DIR}/session/SettingsStore.cpp
    ${LIVERIG_SRC_DIR}/plugins/ChannelFxRack.cpp
    ${LIVERIG_SRC_DIR}/plugins/BuiltinPlugins.cpp
    ${LIVERIG_SRC_DIR}/recording/MultitrackRecorder.cpp
    ${LIVERIG_SRC_DIR}/recording/TakeMixer.cpp
    ${LIVERIG_SRC_DIR}/recording/TakeStreamer.cpp)

function(liverig_add_engine target)
    target_sources(${target} PRIVATE ${LIVERIG_ENGINE_SOURCES})
    target_include_directories(${target} PRIVATE ${LIVERIG_SRC_DIR})
    target_link_libraries(${target}
        PRIVATE
            juce::juce_core
            juce::juce_events
            juce::juce_audio_basics
            juce::juce_audio_devices
            juce::juce_audio_processors_headless
            juce::juce_audio_formats
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    target_compile_definitions(${target} PRIVATE
        JUCE_USE_CURL=0
        JUCE_WEB_BROWSER=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        # Plugin hosting (Module B): VST3 everywhere, Audio Units on macOS.
        JUCE_PLUGINHOST_VST3=1
        $<$<PLATFORM_ID:Darwin>:JUCE_PLUGINHOST_AU=1>
        # Windows: ASIO (pro drivers, e.g. Allen & Heath Qu ASIO) + WASAPI.
        # JUCE 9 bundles the Steinberg ASIO headers (GPLv3). DirectSound off:
        # its latency is unsuitable for live use.
        $<$<PLATFORM_ID:Windows>:JUCE_ASIO=1>
        $<$<PLATFORM_ID:Windows>:JUCE_WASAPI=1>
        $<$<PLATFORM_ID:Windows>:JUCE_DIRECTSOUND=0>)

    if(APPLE)
        # Hosting Audio Units needs these frameworks (AUGenericView lives in
        # CoreAudioKit). JUCE links them only for targets declared with
        # PLUGINHOST_AU, so link them explicitly for every LiveRig target.
        target_link_libraries(${target} PRIVATE "-framework AudioUnit" "-framework CoreAudioKit")
    endif()

    if(MSVC)
        # Static C/C++ runtime: LiveRig.exe runs without installing the
        # Visual C++ Redistributable. (MinGW is not supported by JUCE.)
        set_property(TARGET ${target} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        target_compile_options(${target} PRIVATE /utf-8 /MP)
    endif()
endfunction()
