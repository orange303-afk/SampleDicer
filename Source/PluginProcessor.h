#pragma once
#include <JuceHeader.h>
#include "Engine/DicerEngine.h"
#include "Engine/EngineTypes.h"
#include "Services/SampleLoader.h"
#include "Services/StateCodec.h"
#include "Services/OfflineExporter.h"

class SampleDicerAudioProcessor : public juce::AudioProcessor,
                                  private juce::AudioProcessorValueTreeState::Listener,
                                  private juce::AsyncUpdater {
public:
  enum class RandomizeAction { dice, samples, params, slot1, slot2, slot3, slot4 };
  SampleDicerAudioProcessor();
  ~SampleDicerAudioProcessor() override;
  void prepareToPlay(double,int) override; void releaseResources() override;
  bool isBusesLayoutSupported(const BusesLayout&) const override;
  void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
  juce::AudioProcessorEditor* createEditor() override; bool hasEditor() const override{return true;}
  const juce::String getName() const override{return JucePlugin_Name;} bool acceptsMidi() const override{return true;}
  bool producesMidi() const override{return false;} bool isMidiEffect() const override{return false;}
  double getTailLengthSeconds() const override{return 10;} int getNumPrograms() override{return 1;}
  int getCurrentProgram() override{return 0;} void setCurrentProgram(int) override{}
  const juce::String getProgramName(int) override{return{};} void changeProgramName(int,const juce::String&) override{}
  void getStateInformation(juce::MemoryBlock&) override; void setStateInformation(const void*,int) override;
  bool loadSample(int,const juce::File&); bool browse(int,int); juce::String sampleName(int) const;
  void clearSample(int slot);
  bool isSampleMissing(int slot) const noexcept;
  juce::String missingSamplePath(int slot) const;
  bool locateMissingSample(int slot, const juce::File& file);
  juce::File sampleFile(int) const;
  juce::File sampleFolderForSlot(int slot) const;
  void setSlotFolder(int slot, const juce::File& folder);
  juce::File lastFolder() const;
  void playAuditionSample(const juce::File& file, float gain = 0.8f);
  void stopAudition();
  bool isAuditioning() const noexcept;
  void setAuditionGain(float gain) noexcept;
  float getAuditionGain() const noexcept;
  float playheadPosition(int) const;
  bool renderCurrentSoundToFile(const juce::File&, bool useAiff, juce::String& errorMessage);
  juce::uint64 startQuickExport(const juce::File& destination, bool useAiff,
                                std::function<void(const OfflineExporter::FileResult&)> completion);
  void cancelQuickExport(juce::uint64 jobId);
  bool isExporting() const noexcept;
  uint32_t glitchVisualGeneration() const noexcept { return engine.glitchVisualGeneration(); }
  void dice(bool files=true,bool values=true); bool diceSlot(int slot); juce::AudioProcessorValueTreeState state;
  void requestRandomizeAction(RandomizeAction action);
  void back();
  bool canGoBack() const noexcept { return hasPreviousGeneration; }
private:
  struct Slot { juce::File file; bool missing=false; bool fromRestore=false; juce::uint64 loadRequest=0; juce::String missingPath; };
  struct Generation { std::array<juce::File,4> files; std::array<std::array<float,5>,4> values{}; };
  struct RtParameters { std::atomic<float>* gain{}; std::atomic<float>* pitch{}; std::atomic<float>* start{}; std::atomic<float>* shift{}; std::atomic<float>* fade{}; std::atomic<float>* startFadeLength{}; std::atomic<float>* fadeLength{}; std::atomic<float>* startFadeCurve{}; std::atomic<float>* fadeCurve{}; std::atomic<float>* locked{}; std::atomic<float>* mute{}; std::atomic<float>* solo{}; };
  static juce::AudioProcessorValueTreeState::ParameterLayout layout();
  static const char* actionParameterId(int index) noexcept;
  juce::String id(int,const juce::String&) const;
  ParameterSnapshot parameterSnapshot() const;
  RenderSnapshot buildRenderSnapshot();
  void parameterChanged(const juce::String& parameterId, float newValue) override;
  void handleAsyncUpdate() override;
  void handleLoadCompletion(const SampleLoader::Completion& completion);
  void captureGeneration();
  juce::Array<juce::File> collectSampleCandidates(const juce::File&, const juce::File&) const;
  bool loadRandomSampleFromFolder(int, const juce::File&, const juce::File&);
  bool anySlotSolo() const;
  bool isSlotAudible(int) const;
  void clampStartFade(int slot);
  DicerEngine engine;
  SampleLoader sampleLoader;
  OfflineExporter exporter;
  std::array<Slot,4> slots; juce::AudioFormatManager formats;
  std::array<RtParameters,4> rtParameters;
  std::atomic<float>* rtVoices{}; std::atomic<float>* rtPte{}; std::atomic<float>* rtKey{}; std::atomic<float>* rtRoundRobin{}; std::atomic<float>* rtBurst{}; std::atomic<float>* rtBurstRate{}; std::atomic<float>* rtGlitchMode{};
  std::atomic<float>* rtMasterGain{};
  std::atomic<float>* rtMasterAttack{}; std::atomic<float>* rtMasterDecay{};
  std::atomic<float>* rtMasterSustain{}; std::atomic<float>* rtMasterRelease{};
  std::atomic<float>* rtRandomVolume{}; std::atomic<float>* rtRandomPitch{}; std::atomic<float>* rtRandomStart{}; std::atomic<float>* rtRandomShift{}; std::atomic<float>* rtRandomFade{};
  juce::Random uiRandom; double hostRate=44100;
  std::atomic<uint32_t> pendingRandomizeActions { 0 };
  bool transportStateKnown=false, lastTransportPlaying=false;
  Generation previousGeneration; bool hasPreviousGeneration=false;
  std::unique_ptr<juce::PropertiesFile> settings;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleDicerAudioProcessor)
};
