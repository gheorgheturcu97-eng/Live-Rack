# Console tool: macOS attributes the microphone (audio input) permission to the
# terminal app that launches it (Terminal / iTerm), which must be allowed in
# System Settings > Privacy & Security > Microphone.
juce_add_console_app(liverig_probe PRODUCT_NAME "liverig-probe")

target_sources(liverig_probe PRIVATE ProbeMain.cpp)
liverig_add_engine(liverig_probe)

# Binary is called liverig-probe(.exe) on every platform.
set_target_properties(liverig_probe PROPERTIES OUTPUT_NAME "liverig-probe")
