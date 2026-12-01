juce_add_console_app(liverig_tests PRODUCT_NAME "liverig-tests")

target_sources(liverig_tests PRIVATE
    TestMain.cpp
    AllocationTracker.cpp
    VirtualAudioDevice.cpp
    CoreTests.cpp
    EngineIntegrationTests.cpp
    PluginTests.cpp
    BuiltinPluginTests.cpp
    RecordingTests.cpp)

target_include_directories(liverig_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
liverig_add_engine(liverig_tests)

# Unit tests and integration tests registered separately so they can be run
# independently (ctest -R unit / ctest -R integration).
add_test(NAME unit_engine      COMMAND liverig_tests Engine)
add_test(NAME unit_session     COMMAND liverig_tests Session)
add_test(NAME integration_virtual_device COMMAND liverig_tests Integration)

# Tests compare exact sample values on purpose (bit-exact passthrough).
target_compile_options(liverig_tests PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wno-float-equal>)
