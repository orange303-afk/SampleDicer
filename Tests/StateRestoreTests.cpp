#include <functional>

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_events/juce_events.h>

#include "PluginProcessor.h"
#include "Services/StateCodec.h"

namespace
{
juce::File createTestWav(const juce::File& directory, const juce::String& name, float value, int numSamples = 4800)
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

    juce::AudioBuffer<float> buffer(1, numSamples);
    juce::FloatVectorOperations::fill(buffer.getWritePointer(0), value, numSamples);
    writer->writeFromAudioSampleBuffer(buffer, 0, numSamples);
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
        testStateWithoutSchemaVersionLoads();
        testWrongRootTypeIsIgnored();
        testClearSupersedesPendingLoad();
        testMissingRestoreSupersedesPendingLoad();
        testCorruptRestoredFileBecomesMissing();
        testNewParametersAndHistoryUndoRedo();
        testDisableMinFadePersistsAcrossInstancesAndDoesNotClobber();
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


    void testStateWithoutSchemaVersionLoads()
    {
        beginTest("A legacy state without schemaVersion still loads");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "legacy.wav", 0.5f);

        SampleDicerAudioProcessor processor;
        auto tree = processor.state.copyState();
        tree.removeProperty("schemaVersion", nullptr);
        tree.setProperty("file1", file.getFullPathName(), nullptr);

        juce::MemoryBlock legacyState;
        juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), legacyState);
        processor.setStateInformation(legacyState.getData(), static_cast<int>(legacyState.getSize()));

        expect(pumpUntil([&] { return processor.sampleFile(0) == file; }));
    }

    void testWrongRootTypeIsIgnored()
    {
        beginTest("A valid XML tree with a foreign root type is ignored");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "kept.wav", 0.5f);

        SampleDicerAudioProcessor processor;
        auto loaded = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(loaded.getData(), static_cast<int>(loaded.getSize()));
        expect(pumpUntil([&] { return processor.sampleFile(0) == file; }));

        juce::ValueTree foreign("OTHER");
        foreign.copyPropertiesFrom(processor.state.copyState(), nullptr);
        juce::MemoryBlock foreignState;
        juce::AudioProcessor::copyXmlToBinary(*foreign.createXml(), foreignState);
        processor.setStateInformation(foreignState.getData(), static_cast<int>(foreignState.getSize()));
        pumpFor(100);

        expect(processor.sampleFile(0) == file);
    }

    void testClearSupersedesPendingLoad()
    {
        beginTest("Clearing a slot cancels a decode that is still running");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "pending.wav", 0.5f, 240000);

        SampleDicerAudioProcessor processor;
        auto state = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        processor.clearSample(0);

        pumpFor(500);

        expect(processor.sampleFile(0) == juce::File {});
        expect(rendersSilence(processor));
    }

    void testMissingRestoreSupersedesPendingLoad()
    {
        beginTest("Restoring a missing slot cancels a decode that is still running");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = createTestWav(folder, "pending2.wav", 0.5f, 240000);

        SampleDicerAudioProcessor processor;
        auto loading = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(loading.getData(), static_cast<int>(loading.getSize()));

        const auto missingPath = folder.getChildFile("absent.wav").getFullPathName();
        auto missing = makeState(processor, std::array<juce::String, 4> { missingPath, {}, {}, {} });
        processor.setStateInformation(missing.getData(), static_cast<int>(missing.getSize()));

        pumpFor(500);

        expect(processor.isSampleMissing(0));
        expect(rendersSilence(processor));
    }


    void testCorruptRestoredFileBecomesMissing()
    {
        beginTest("An unreadable restored file becomes Missing and reports the error");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto file = folder.getChildFile("broken.wav");
        file.replaceWithText("this is not audio");

        SampleDicerAudioProcessor processor;
        auto state = makeState(processor, std::array<juce::String, 4> { file.getFullPathName(), {}, {}, {} });
        processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));

        expect(pumpUntil([&] { return processor.isSampleMissing(0); }));
        expect(processor.takeLoadError().isNotEmpty());
        expect(rendersSilence(processor));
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

    void testNewParametersAndHistoryUndoRedo()
    {
        beginTest("New parameters round-trip and multi-step dice history supports back and forward");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto f1 = createTestWav(folder, "one.wav", 0.4f);
        const auto f2 = createTestWav(folder, "two.wav", 0.5f);

        SampleDicerAudioProcessor first;
        first.state.getParameter("global.disableMinFade")->setValueNotifyingHost(1.0f);
        first.state.getParameter("global.softClip")->setValueNotifyingHost(1.0f);
        first.state.getParameter("slot1.pan")->setValueNotifyingHost(0.25f);
        first.state.getParameter("slot1.reverse")->setValueNotifyingHost(1.0f);
        first.loadSample(0, f1);
        expect(pumpUntil([&] { return first.sampleFile(0) == f1; }));

        juce::MemoryBlock saved;
        first.getStateInformation(saved);

        SampleDicerAudioProcessor second;
        second.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        expect(pumpUntil([&] { return second.sampleFile(0) == f1; }));
        expect(second.state.getRawParameterValue("global.disableMinFade")->load() > 0.5f);
        expect(second.state.getRawParameterValue("global.softClip")->load() > 0.5f);
        expect(std::abs(second.state.getRawParameterValue("slot1.pan")->load() - (-0.5f)) < 1.0e-4f);
        expect(second.state.getRawParameterValue("slot1.reverse")->load() > 0.5f);

        juce::ignoreUnused(f2);
        second.state.getParameter("random.volume")->setValueNotifyingHost(1.0f);
        const auto initialGain = second.state.getRawParameterValue("slot1.gain")->load();
        expect(! second.canGoBack());
        expect(! second.canGoForward());

        second.dice(false, true);
        const auto afterDice1 = second.state.getRawParameterValue("slot1.gain")->load();
        second.dice(false, true);
        const auto afterDice2 = second.state.getRawParameterValue("slot1.gain")->load();

        expect(second.canGoBack());
        second.back();
        expect(std::abs(second.state.getRawParameterValue("slot1.gain")->load() - afterDice1) < 1.0e-3f);
        expect(second.canGoForward());
        second.back();
        expect(std::abs(second.state.getRawParameterValue("slot1.gain")->load() - initialGain) < 1.0e-3f);
        expect(! second.canGoBack());

        second.forward();
        expect(std::abs(second.state.getRawParameterValue("slot1.gain")->load() - afterDice1) < 1.0e-3f);
        second.forward();
        expect(std::abs(second.state.getRawParameterValue("slot1.gain")->load() - afterDice2) < 1.0e-3f);
    }

    void testDisableMinFadePersistsAcrossInstancesAndDoesNotClobber()
    {
        beginTest("Saved disableMinFade persists in APVTS, audio, state save, and survives multi-instance writes");

        juce::PropertiesFile::Options options;
        options.applicationName = "Sample Dicer";
        options.filenameSuffix = "settings";
        options.folderName = "Ilya Orange/Sample Dicer";
        options.osxLibrarySubFolder = "Application Support";

        struct SettingsRestoreGuard
        {
            juce::PropertiesFile::Options opts;
            bool hadDisableMinFade = false;
            bool origDisableMinFade = false;
            bool hadLastFolder = false;
            juce::String origLastFolder;
            bool hadSlotFolder1 = false;
            juce::String origSlotFolder1;

            explicit SettingsRestoreGuard(juce::PropertiesFile::Options o) : opts(std::move(o))
            {
                juce::PropertiesFile f(opts);
                hadDisableMinFade = f.containsKey("disableMinFade");
                origDisableMinFade = f.getBoolValue("disableMinFade", false);
                hadLastFolder = f.containsKey("lastFolder");
                origLastFolder = f.getValue("lastFolder");
                hadSlotFolder1 = f.containsKey("slotFolder1");
                origSlotFolder1 = f.getValue("slotFolder1");
            }

            ~SettingsRestoreGuard()
            {
                juce::PropertiesFile f(opts);
                if (hadDisableMinFade) f.setValue("disableMinFade", origDisableMinFade);
                else f.removeValue("disableMinFade");

                if (hadLastFolder) f.setValue("lastFolder", origLastFolder);
                else f.removeValue("lastFolder");

                if (hadSlotFolder1) f.setValue("slotFolder1", origSlotFolder1);
                else f.removeValue("slotFolder1");

                f.saveIfNeeded();
            }
        } guard(options);

        {
            juce::PropertiesFile f(options);
            f.setValue("disableMinFade", false);
            f.saveIfNeeded();
        }

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();
        const auto wavFile = createTestWav(folder, "transient.wav", 0.5f, 4800);

        {
            auto instanceA = std::make_unique<SampleDicerAudioProcessor>();
            auto instanceB = std::make_unique<SampleDicerAudioProcessor>();
            instanceB->setDefaultDisableMinFade(true);

            // Instance A updates its slot folder and is destroyed; it must not clobber instance B's setting.
            instanceA->setSlotFolder(0, folder);
            instanceA.reset();
        }

        {
            juce::PropertiesFile f(options);
            expect(f.getBoolValue("disableMinFade", false));
        }

        SampleDicerAudioProcessor instanceC;
        expect(instanceC.state.getRawParameterValue("global.disableMinFade")->load() > 0.5f);

        instanceC.loadSample(0, wavFile);
        expect(pumpUntil([&] { return instanceC.sampleFile(0) == wavFile; }));
        instanceC.prepareToPlay(48000.0, 128);

        juce::AudioBuffer<float> output(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        instanceC.processBlock(output, midi);
        expect(std::abs(output.getSample(0, 0) - 0.5f) < 0.05f);

        juce::MemoryBlock saved;
        instanceC.getStateInformation(saved);

        {
            juce::PropertiesFile f(options);
            f.setValue("disableMinFade", false);
            f.saveIfNeeded();
        }

        SampleDicerAudioProcessor instanceD;
        expect(instanceD.state.getRawParameterValue("global.disableMinFade")->load() < 0.5f);
        instanceD.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        expect(instanceD.state.getRawParameterValue("global.disableMinFade")->load() > 0.5f);
    }
};

static StateRestoreTests stateRestoreTests;
