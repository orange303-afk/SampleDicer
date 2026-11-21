#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>

#include <iostream>

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::UnitTestRunner runner;

    juce::String category;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String argument(argv[i]);
        if (argument == "--suite" && i + 1 < argc)
            category = argv[++i];
        else
            category = argument;
    }

    if (category.isNotEmpty())
        runner.runTestsInCategory(category);
    else
        runner.runAllTests();

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        if (const auto* result = runner.getResult(i))
            failures += result->failures;

    if (runner.getNumResults() == 0)
    {
        std::cout << "No tests ran for category: " << category << std::endl;
        return 1;
    }

    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
