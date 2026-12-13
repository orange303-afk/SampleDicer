#pragma once

#include <JuceHeader.h>
#include <vector>

#include "Engine/DicerEngine.h"
#include "Engine/EngineTypes.h"
#include "Services/OfflineExporter.h"
#include "Services/SampleLoader.h"
#include "Services/StateCodec.h"

class SampleDicerAudioProcessor : public juce::AudioProcessor,
                                  private juce::AudioProcessorValueTreeState::Listener,
                                  private juce::AsyncUpdater
{
public:
    enum class RandomizeAction
    {
        dice,
        samples,
        params,
        slot1,
        slot2,
        slot3,
        slot4
    };

    SampleDicerAudioProcessor();
    ~SampleDicerAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    bool loadSample(int slot, const juce::File& file);
    bool browse(int slot, int direction);
    juce::String sampleName(int slot) const;
    juce::String takeLoadError();
    void clearSample(int slot);
    bool isSampleMissing(int slot) const noexcept;
    juce::String missingSamplePath(int slot) const;
    bool locateMissingSample(int slot, const juce::File& file);
    juce::File sampleFile(int slot) const;
    juce::File sampleFolderForSlot(int slot) const;
    void setSlotFolder(int slot, const juce::File& folder);
    juce::File lastFolder() const;

    void playAuditionSample(const juce::File& file, float gain = 0.8f);
    void stopAudition();
    bool isAuditioning() const noexcept;
    void setAuditionGain(float gain) noexcept;
    float getAuditionGain() const noexcept;

    float playheadPosition(int slot) const;
    float consumePeakLevel(int channel) noexcept { return engine.consumePeakLevel(channel); }

    juce::uint64 startQuickExport(const juce::File& destination,
                                  bool useAiff,
                                  std::function<void(const OfflineExporter::FileResult&)> completion);
    void cancelQuickExport(juce::uint64 jobId);
    bool isExporting() const noexcept;
    juce::File renderDragWavFile();

    uint32_t glitchVisualGeneration() const noexcept { return engine.glitchVisualGeneration(); }

    void dice(bool files = true, bool values = true);
    bool diceSlot(int slot);
    void requestRandomizeAction(RandomizeAction action);
    void triggerUiNote(bool noteOn) noexcept;

    void back();
    void forward();
    bool canGoBack() const noexcept { return historyIndex > 0; }
    bool canGoForward() const noexcept
    {
        return historyIndex >= 0 && historyIndex + 1 < static_cast<int>(history.size());
    }

    void setDefaultDisableMinFade(bool enabled);
    void setDiceSubfolders(bool enabled);
    bool getDiceSubfolders() const noexcept { return diceSubfolders; }

    juce::AudioProcessorValueTreeState state;

private:
    static constexpr int maxHistorySize = 32;

    struct Slot
    {
        juce::File file;
        juce::File pendingFile;
        bool missing = false;
        bool fromRestore = false;
        juce::uint64 loadRequest = 0;
        juce::String missingPath;
    };

    struct Generation
    {
        std::array<juce::File, 4> files;
        std::array<std::array<float, 6>, 4> values {};
        std::array<bool, 4> reverses {};
    };

    struct RtParameters
    {
        std::atomic<float>* gain {};
        std::atomic<float>* pan {};
        std::atomic<float>* pitch {};
        std::atomic<float>* start {};
        std::atomic<float>* shift {};
        std::atomic<float>* fade {};
        std::atomic<float>* startFadeLength {};
        std::atomic<float>* fadeLength {};
        std::atomic<float>* startFadeCurve {};
        std::atomic<float>* fadeCurve {};
        std::atomic<float>* locked {};
        std::atomic<float>* mute {};
        std::atomic<float>* solo {};
        std::atomic<float>* reverse {};
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    static const char* actionParameterId(int index) noexcept;
    juce::String id(int slot, const juce::String& name) const;
    ParameterSnapshot parameterSnapshot() const;
    RenderSnapshot buildRenderSnapshot();

    void parameterChanged(const juce::String& parameterId, float newValue) override;
    void handleAsyncUpdate() override;
    void handleLoadCompletion(const SampleLoader::Completion& completion);

    Generation captureCurrentGeneration() const;
    void pushHistoryState(const Generation& stateBeforeChange);
    void finalizeHistoryState();
    void applyGeneration(const Generation& generation);

    juce::Array<juce::File> collectSampleCandidates(const juce::File& folder, const juce::File& exclude) const;
    bool loadRandomSampleFromFolder(int slot, const juce::File& folder, const juce::File& exclude);
    bool anySlotSolo() const;
    bool isSlotAudible(int slot) const;
    void clampStartFade(int slot);

    DicerEngine engine;
    SampleLoader sampleLoader;
    OfflineExporter exporter;
    std::array<Slot, 4> slots;
    juce::AudioFormatManager formats;
    std::array<RtParameters, 4> rtParameters;

    std::atomic<float>* rtVoices {};
    std::atomic<float>* rtPte {};
    std::atomic<float>* rtKey {};
    std::atomic<float>* rtRoundRobin {};
    std::atomic<float>* rtBurst {};
    std::atomic<float>* rtBurstRate {};
    std::atomic<float>* rtGlitchMode {};
    std::atomic<float>* rtDisableMinFade {};
    std::atomic<float>* rtSoftClip {};
    std::atomic<float>* rtMasterGain {};
    std::atomic<float>* rtMasterAttack {};
    std::atomic<float>* rtMasterDecay {};
    std::atomic<float>* rtMasterSustain {};
    std::atomic<float>* rtMasterRelease {};
    std::atomic<float>* rtRandomVolume {};
    std::atomic<float>* rtRandomPitch {};
    std::atomic<float>* rtRandomStart {};
    std::atomic<float>* rtRandomShift {};
    std::atomic<float>* rtRandomFade {};

    juce::Random uiRandom;
    double hostRate = 44100.0;
    juce::String lastLoadError;
    std::atomic<uint32_t> pendingRandomizeActions { 0 };
    std::atomic<uint32_t> pendingUiNoteEvents { 0 };
    bool transportStateKnown = false;
    bool lastTransportPlaying = false;
    bool diceSubfolders = false;

    std::vector<Generation> history;
    int historyIndex = -1;

    std::unique_ptr<juce::PropertiesFile> settings;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleDicerAudioProcessor)
};
