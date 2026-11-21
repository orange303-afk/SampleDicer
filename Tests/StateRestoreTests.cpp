#include <functional>

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_events/juce_events.h>

#include "PluginProcessor.h"
#include "Services/StateCodec.h"

namespace
{
juce::File createTestWav(const juce::File& directory, const juce::String& name, float value)
{
    auto file = directory.getChildFile(name);
    file.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (stream == nullptr)
        return {};

    juce::WavAudioFormat format;
    const auto options = juce::AudioFormatWriterOptions {}
                             .withSampleRate(48000.0)
                             .withNumChannels(1)
                             .withBitsPerSample(16);

    auto writer = format.createWriterFor(stream, options);
    if (writer == nullptr)
        return {};

    juce::AudioBuffer<float> buffer(1, 4800);
    juce::FloatVectorOperations::fill(buffer.getWritePointer(0), value, 4800);
    writer->writeFromAudioSampleBuffer(buffer, 0, 4800);
    writer.reset();
    return file;
}

juce::MemoryBlock makeState(SampleDicerAudioProcessor& processor,
                            const std::array<juce::String, 4>& files)
{
    auto tree = processor.state.copyState();
    for (int slot = 0; slot < 4; ++slot)
        tree.setProperty("file" + juce::String(slot + 1), files[static_cast<size_t>(slot)], nullptr);

    return StateCodec::encode(tree);
}

bool pumpUntil(const std::function<bool()>& condition, int timeoutMs = 4000)
{
    const auto start = juce::Time::currentTimeMillis();
    while (juce::Time::currentTimeMillis() - start < timeoutMs)
    {
        if (condition())
            return true;

        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    }

    return condition();
}

void pumpFor(int milliseconds)
{
    const auto start = juce::Time::currentTimeMillis();
    while (juce::Time::currentTimeMillis() - start < milliseconds)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
}

bool rendersSilence(SampleDicerAudioProcessor& processor)
{
    processor.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> output(2, 512);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
    processor.processBlock(output, midi);
    return output.getMagnitude(0, 0, 512) < 1.0e-5f;
}
} // namespace

class StateRestoreTests final : public juce::UnitTest
{
public:
    StateRestoreTests() : juce::UnitTest("StateRestore", "StateRestore") {}

    void runTest() override
    {
        testLegacyRoundTrip();
        testEmptyStateClearsPreviousSample();
        testMissingSampleNeverPlaysPreviousAudio();
        testMalformedStatePreservesCurrent();
        testFutureSchemaIsRejected();
        testRestoreSupersedesPendingLoad();
        testSecondRestoreWins();
        testRestoreDoesNotWriteGlobalFolder();
    }

private:
    void testLegacyRoundTrip()
    {
        beginTest("A saved state restores its samples");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "kick.wav", 0.6f);

        SampleDicerAudioProcessor first;
        const auto state = makeState(first, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        first.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        expect(pumpUntil([&] { return first.sampleFile(0) == file; }));

        juce::MemoryBlock saved;
        first.getStateInformation(saved);

        SampleDicerAudioProcessor second;
        second.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        expect(pumpUntil([&] { return second.sampleFile(0) == file; }));
        expect(! second.isSampleMissing(0));
    }

    void testEmptyStateClearsPreviousSample()
    {
        beginTest("An empty saved path clears the slot instead of keeping the old sample");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "snare.wav", 0.5f);

        SampleDicerAudioProcessor processor;
        auto loaded = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(loaded.getData(), static_cast<int>(loaded.getSize()));
        expect(pumpUntil([&] { return processor.sampleFile(0) == file; }));

        auto cleared = makeState(processor, std::array<juce::String, 4> {});
        processor.setStateInformation(cleared.getData(), static_cast<int>(cleared.getSize()));
        pumpFor(150);

        expect(processor.sampleFile(0) == juce::File {});
        expectEquals(processor.sampleName(0), juce::String("Drop a sample"));
        expect(rendersSilence(processor));
    }

    void testMissingSampleNeverPlaysPreviousAudio()
    {
        beginTest("A missing file never falls back to the previously loaded sample");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "hat.wav", 0.5f);

        SampleDicerAudioProcessor processor;
        auto loaded = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(loaded.getData(), static_cast<int>(loaded.getSize()));
        expect(pumpUntil([&] { return processor.sampleFile(0) == file; }));

        const juce::String missingPath = folder.getChildFile("gone.wav").getFullPathName();
        auto missing = makeState(processor, std::array<juce::String, 4> { missingPath, {}, {}, {} });
        processor.setStateInformation(missing.getData(), static_cast<int>(missing.getSize()));
        pumpFor(150);

        expect(processor.isSampleMissing(0));
        expectEquals(processor.missingSamplePath(0), missingPath);
        expect(processor.sampleName(0).startsWith("Missing:"));
        expect(rendersSilence(processor));
    }

    void testMalformedStatePreservesCurrent()
    {
        beginTest("Malformed state leaves the current samples untouched");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "loop.wav", 0.5f);

        SampleDicerAudioProcessor processor;
        auto loaded = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(loaded.getData(), static_cast<int>(loaded.getSize()));
        expect(pumpUntil([&] { return processor.sampleFile(0) == file; }));

        const char junk[] = "this is not a valid state";
        processor.setStateInformation(junk, static_cast<int>(sizeof(junk)));
        pumpFor(100);

        expect(processor.sampleFile(0) == file);
        expect(! processor.isSampleMissing(0));
    }

    void testFutureSchemaIsRejected()
    {
        beginTest("A newer schema version is rejected without changing the current state");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "bass.wav", 0.5f);

        SampleDicerAudioProcessor processor;
        auto loaded = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(loaded.getData(), static_cast<int>(loaded.getSize()));
        expect(pumpUntil([&] { return processor.sampleFile(0) == file; }));

        auto tree = processor.state.copyState();
        tree.setProperty("schemaVersion", 99, nullptr);
        juce::MemoryBlock futureState;
        juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), futureState);

        processor.setStateInformation(futureState.getData(), static_cast<int>(futureState.getSize()));
        pumpFor(100);

        expect(processor.sampleFile(0) == file);
    }

    void testRestoreSupersedesPendingLoad()
    {
        beginTest("A restore cancels an older pending load");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "old.wav", 0.5f);

        SampleDicerAudioProcessor processor;
        auto loading = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(loading.getData(), static_cast<int>(loading.getSize()));

        auto cleared = makeState(processor, std::array<juce::String, 4> {});
        processor.setStateInformation(cleared.getData(), static_cast<int>(cleared.getSize()));

        pumpFor(400);

        expectEquals(processor.sampleName(0), juce::String("Drop a sample"));
        expect(rendersSilence(processor));
    }

    void testSecondRestoreWins()
    {
        beginTest("The last of two rapid restores wins");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto firstFile = createTestWav(folder, "first.wav", 0.5f);
        const auto secondFile = createTestWav(folder, "second.wav", 0.5f);

        SampleDicerAudioProcessor processor;
        const auto firstState = makeState(processor, std::array<juce::String, 4> { firstFile.getFullPathName(), {}, {}, {} });
        const auto secondState = makeState(processor, std::array<juce::String, 4> { secondFile.getFullPathName(), {}, {}, {} });

        processor.setStateInformation(firstState.getData(), static_cast<int>(firstState.getSize()));
        processor.setStateInformation(secondState.getData(), static_cast<int>(secondState.getSize()));

        expect(pumpUntil([&] { return processor.sampleFile(0) == secondFile; }));
        expect(processor.sampleFile(0) == secondFile);
    }

    void testRestoreDoesNotWriteGlobalFolder()
    {
        beginTest("Restoring a project does not change the global last-used folder");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "pad.wav", 0.5f);

        SampleDicerAudioProcessor processor;
        const auto before = processor.lastFolder().getFullPathName();

        auto state = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        expect(pumpUntil([&] { return processor.sampleFile(0) == file; }));

        expectEquals(processor.lastFolder().getFullPathName(), before);
    }
};

static StateRestoreTests stateRestoreTests;
