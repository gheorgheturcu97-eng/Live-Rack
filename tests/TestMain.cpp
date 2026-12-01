#include <juce_events/juce_events.h>

#include <cstdio>

namespace
{
class ConsoleRunner final : public juce::UnitTestRunner
{
    void logMessage (const juce::String& message) override
    {
        std::printf ("%s\n", message.toRawUTF8());
        std::fflush (stdout);
    }
};
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    ConsoleRunner runner;
    runner.setAssertOnFailure (false);

    if (argc > 1)
        runner.runTestsInCategory (juce::String::fromUTF8 (argv[1]));
    else
        runner.runAllTests();

    int failures = 0, passes = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
    {
        failures += runner.getResult (i)->failures;
        passes += runner.getResult (i)->passes;
    }

    std::printf ("\nSUMMARY: %d assertions passed, %d failed, %d test groups\n",
                 passes, failures, runner.getNumResults());
    return failures == 0 ? 0 : 1;
}
