juce_add_gui_app(LiveRig
    PRODUCT_NAME "LiveRig"
    COMPANY_NAME "LiveRig"
    BUNDLE_ID "org.liverig.LiveRig"
    VERSION ${PROJECT_VERSION}
    # Core Audio input requires the microphone permission on macOS.
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "LiveRig processes the audio channels coming from your mixer over USB.")

target_sources(LiveRig PRIVATE
    Main.cpp
    MainComponent.cpp
    LiveRigLookAndFeel.cpp
    PluginCatalog.cpp
    ChannelsPanel.cpp
    RecordingsPanel.cpp
    TakeMixerWindow.cpp
    MeterBankComponent.cpp
    RoutingPanel.cpp)

liverig_add_engine(LiveRig)

target_link_libraries(LiveRig PRIVATE juce::juce_gui_basics juce::juce_gui_extra juce::juce_graphics
                                      juce::juce_data_structures juce::juce_audio_processors
                                      juce::juce_audio_utils)

target_compile_definitions(LiveRig PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:LiveRig,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:LiveRig,JUCE_VERSION>")
