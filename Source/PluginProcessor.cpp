#include "PluginProcessor.h"
#include "Database/SampleDatabase.h"
#include "PluginEditor.h"
#include "Services/OfflineExporter.h"

namespace
{
juce::PropertiesFile::Options processorSettingsOptions()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "Sample Dicer";
    options.filenameSuffix = "settings";
    options.folderName = "Ilya Orange/Sample Dicer";
    options.osxLibrarySubFolder = "Application Support";
    return options;
}

bool readSavedBoolSetting(const juce::String& key, bool defaultValue = false)
{
    juce::PropertiesFile file(processorSettingsOptions());
    return file.getBoolValue(key, defaultValue);
}

juce::String readSavedStringSetting(const juce::String& key, const juce::String& defaultValue = {})
{
    juce::PropertiesFile file(processorSettingsOptions());
    return file.getValue(key, defaultValue);
}

template <typename ValueType>
void writeSavedSetting(const juce::String& key, const ValueType& value)
{
    juce::PropertiesFile file(processorSettingsOptions());
    file.setValue(key, value);
    file.saveIfNeeded();
}
} // namespace

SampleDicerAudioProcessor::SampleDicerAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "STATE", layout()),
      sampleLoader(engine.sampleExchange())
{
    formats.registerBasicFormats();
    sampleLoader.setFinishedCallback([this] { triggerAsyncUpdate(); });

    for (int s = 0; s < 4; ++s)
    {
        auto& rt = rtParameters[static_cast<size_t>(s)];
        rt.gain = state.getRawParameterValue(id(s, "gain"));
        rt.pan = state.getRawParameterValue(id(s, "pan"));
        rt.pitch = state.getRawParameterValue(id(s, "pitch"));
        rt.start = state.getRawParameterValue(id(s, "start"));
        rt.shift = state.getRawParameterValue(id(s, "shift"));
        rt.fade = state.getRawParameterValue(id(s, "fade"));
        rt.startFadeLength = state.getRawParameterValue(id(s, "startFadeLength"));
        rt.fadeLength = state.getRawParameterValue(id(s, "fadeLength"));
        rt.startFadeCurve = state.getRawParameterValue(id(s, "startFadeCurve"));
        rt.fadeCurve = state.getRawParameterValue(id(s, "fadeCurve"));
        rt.locked = state.getRawParameterValue(id(s, "lock"));
        rt.mute = state.getRawParameterValue(id(s, "mute"));
        rt.solo = state.getRawParameterValue(id(s, "solo"));
        rt.reverse = state.getRawParameterValue(id(s, "reverse"));
    }

    rtVoices = state.getRawParameterValue("global.voices");
    rtPte = state.getRawParameterValue("global.pte");
    rtKey = state.getRawParameterValue("global.key");
    rtRoundRobin = state.getRawParameterValue("global.roundRobin");
    rtBurst = state.getRawParameterValue("global.burst");
    rtBurstRate = state.getRawParameterValue("global.burstRate");
    rtGlitchMode = state.getRawParameterValue("global.glitchMode");
    rtDisableMinFade = state.getRawParameterValue("global.disableMinFade");
    rtSoftClip = state.getRawParameterValue("global.softClip");
    rtMasterGain = state.getRawParameterValue("global.masterGain");
    rtMasterAttack = state.getRawParameterValue("global.masterAttack");
    rtMasterDecay = state.getRawParameterValue("global.masterDecay");
    rtMasterSustain = state.getRawParameterValue("global.masterSustain");
    rtMasterRelease = state.getRawParameterValue("global.masterRelease");
    rtRandomVolume = state.getRawParameterValue("random.volume");
    rtRandomPitch = state.getRawParameterValue("random.pitch");
    rtRandomStart = state.getRawParameterValue("random.start");
    rtRandomShift = state.getRawParameterValue("random.shift");
    rtRandomFade = state.getRawParameterValue("random.fade");

    for (int action = 0; action < 7; ++action)
        state.addParameterListener(actionParameterId(action), this);

    diceSubfolders = readSavedBoolSetting("diceSubfolders", false);
}

SampleDicerAudioProcessor::~SampleDicerAudioProcessor()
{
    cancelPendingUpdate();
    sampleLoader.setFinishedCallback({});

    for (int action = 0; action < 7; ++action)
        state.removeParameterListener(actionParameterId(action), this);
}

juce::AudioProcessorValueTreeState::ParameterLayout SampleDicerAudioProcessor::layout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    for (int s = 1; s <= 4; ++s)
    {
        const auto x = "slot" + juce::String(s) + ".";
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "gain", "Volume", -60.f, 6.f, 0.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "pan", "Pan", -1.f, 1.f, 0.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "pitch", "Pitch", -24.f, 24.f, 0.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "start", "Start", 0.f, .99f, 0.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "shift", "Shift", 0.f, 250.f, 0.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "fade", "Fade End", .01f, 1.f, 1.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "startFadeLength", "Start Fade Length", 1.f, 250.f, 10.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "fadeLength", "Fade Length", 1.f, 250.f, 10.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "startFadeCurve", "Start Fade Curve", -1.f, 1.f, 0.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(x + "fadeCurve", "Fade Curve", -1.f, 1.f, 0.f));
        p.push_back(std::make_unique<juce::AudioParameterBool>(x + "lock", "Lock Slot", false));
        p.push_back(std::make_unique<juce::AudioParameterBool>(x + "mute", "Mute Slot", false));
        p.push_back(std::make_unique<juce::AudioParameterBool>(x + "solo", "Solo Slot", false));
        p.push_back(std::make_unique<juce::AudioParameterBool>(x + "reverse", "Reverse Slot", false));
    }

    for (auto n : { "volume", "pitch", "start", "shift", "fade" })
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            "random." + juce::String(n), "Random " + juce::String(n), 0.f, 1.f, .15f));

    p.push_back(std::make_unique<juce::AudioParameterInt>("global.voices", "Maximum Voices", 1, 16, 8));
    p.push_back(std::make_unique<juce::AudioParameterBool>("global.burst", "Burst", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        "global.burstRate", "Burst Rate", juce::NormalisableRange<float>(1.f, 30.f, .1f, 0.45f), 8.f));
    p.push_back(std::make_unique<juce::AudioParameterBool>("global.pte", "Per-trigger Randomization", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>("global.key", "Chromatic Keytrack", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>("global.roundRobin", "Random Round Robin", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>("global.glitchMode", "Glitch Mode", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        "global.disableMinFade", "Disable Slot Fades", readSavedBoolSetting("disableMinFade", false)));
    p.push_back(std::make_unique<juce::AudioParameterBool>("global.softClip", "Master Soft Clipper", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("global.masterGain", "Master Volume", -60.f, 6.f, 0.f));

    const juce::NormalisableRange<float> envelopeTimeRange(0.f, 10000.f, 1.f, 0.35f);
    p.push_back(std::make_unique<juce::AudioParameterFloat>("global.masterAttack", "Master Attack", envelopeTimeRange, 0.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("global.masterDecay", "Master Decay", envelopeTimeRange, 0.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("global.masterSustain", "Master Sustain", 0.f, 1.f, 1.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("global.masterRelease", "Master Release", envelopeTimeRange, 10000.f));

    p.push_back(std::make_unique<juce::AudioParameterBool>("action.dice", "DICE Trigger", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>("action.samples", "Randomize Samples Trigger", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>("action.params", "Randomize Parameters Trigger", false));
    for (int slot = 1; slot <= 4; ++slot)
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            "action.slot" + juce::String(slot), "Randomize Slot " + juce::String(slot) + " Sample Trigger", false));

    return { p.begin(), p.end() };
}

const char* SampleDicerAudioProcessor::actionParameterId(int index) noexcept
{
    static constexpr const char* ids[] {
        "action.dice", "action.samples", "action.params",
        "action.slot1", "action.slot2", "action.slot3", "action.slot4"
    };
    return juce::isPositiveAndBelow(index, 7) ? ids[index] : ids[0];
}

void SampleDicerAudioProcessor::prepareToPlay(double r, int blockSize)
{
    hostRate = r;
    engine.prepare({ r, blockSize, juce::jmax(1, getTotalNumOutputChannels()) });
    transportStateKnown = false;
}

void SampleDicerAudioProcessor::releaseResources()
{
    engine.stopAllVoices();
    transportStateKnown = false;
}

bool SampleDicerAudioProcessor::isBusesLayoutSupported(const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::mono()
        || l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

juce::String SampleDicerAudioProcessor::id(int s, const juce::String& n) const
{
    return "slot" + juce::String(s + 1) + "." + n;
}

bool SampleDicerAudioProcessor::loadSample(int s, const juce::File& f)
{
    if (! juce::isPositiveAndBelow(s, 4) || ! f.existsAsFile())
        return false;

    auto& slot = slots[static_cast<size_t>(s)];
    slot.fromRestore = false;
    slot.pendingFile = f;
    state.state.setProperty("file" + juce::String(s + 1), f.getFullPathName(), nullptr);
    slot.loadRequest = sampleLoader.requestLoad(s, f);
    return true;
}

void SampleDicerAudioProcessor::clearSample(int s)
{
    if (! juce::isPositiveAndBelow(s, 4))
        return;

    auto& slot = slots[static_cast<size_t>(s)];
    slot.loadRequest = sampleLoader.requestClear(s);
    slot.file = juce::File {};
    slot.pendingFile = juce::File {};
    slot.missing = false;
    slot.missingPath.clear();
    slot.fromRestore = false;
    state.state.setProperty("file" + juce::String(s + 1), juce::String {}, nullptr);
}

bool SampleDicerAudioProcessor::browse(int s, int direction)
{
    if (! juce::isPositiveAndBelow(s, 4) || ! slots[static_cast<size_t>(s)].file.existsAsFile())
        return false;

    juce::Array<juce::File> fs;
    const auto wildcard = sampledicer::SampleDatabase::supportedAudioWildcard();
    for (const auto& entry : juce::RangedDirectoryIterator(
             slots[static_cast<size_t>(s)].file.getParentDirectory(), false, wildcard, juce::File::findFiles))
        fs.add(entry.getFile());

    fs.sort();
    if (fs.isEmpty())
        return false;

    auto i = fs.indexOf(slots[static_cast<size_t>(s)].file);
    i = (juce::jmax(0, i) + (direction < 0 ? -1 : 1) + fs.size()) % fs.size();
    return loadSample(s, fs[i]);
}

juce::String SampleDicerAudioProcessor::sampleName(int s) const
{
    if (! juce::isPositiveAndBelow(s, 4))
        return "Drop a sample";

    const auto& slot = slots[static_cast<size_t>(s)];
    if (slot.missing)
        return "Missing: " + juce::File(slot.missingPath).getFileName();
    if (slot.file.existsAsFile())
        return slot.file.getFileName();
    return "Drop a sample";
}

bool SampleDicerAudioProcessor::isSampleMissing(int s) const noexcept
{
    return juce::isPositiveAndBelow(s, 4) && slots[static_cast<size_t>(s)].missing;
}

juce::String SampleDicerAudioProcessor::missingSamplePath(int s) const
{
    return juce::isPositiveAndBelow(s, 4) ? slots[static_cast<size_t>(s)].missingPath : juce::String {};
}

bool SampleDicerAudioProcessor::locateMissingSample(int s, const juce::File& f)
{
    if (! juce::isPositiveAndBelow(s, 4) || ! f.existsAsFile())
        return false;

    slots[static_cast<size_t>(s)].missingPath.clear();
    return loadSample(s, f);
}

juce::File SampleDicerAudioProcessor::sampleFile(int s) const
{
    return juce::isPositiveAndBelow(s, 4) ? slots[static_cast<size_t>(s)].file : juce::File {};
}

float SampleDicerAudioProcessor::playheadPosition(int s) const
{
    return juce::isPositiveAndBelow(s, 4) ? engine.playheadPosition(s) : -1.0f;
}

RenderSnapshot SampleDicerAudioProcessor::buildRenderSnapshot()
{
    const auto seed = static_cast<uint32_t>(uiRandom.nextInt());
    auto snapshot = engine.captureRenderSnapshot(parameterSnapshot(), hostRate > 0.0 ? hostRate : 44100.0, seed);
    for (int slot = 0; slot < 4; ++slot)
        if (! isSlotAudible(slot))
            snapshot.samples[static_cast<size_t>(slot)].reset();
    return snapshot;
}

juce::uint64 SampleDicerAudioProcessor::startQuickExport(const juce::File& destination,
                                                         bool useAiff,
                                                         std::function<void(const OfflineExporter::FileResult&)> completion)
{
    auto snapshot = buildRenderSnapshot();
    if (! snapshot.hasAnySample())
    {
        OfflineExporter::FileResult result;
        result.destination = destination;
        result.error = "Load at least one sample before exporting.";
        if (completion)
            juce::MessageManager::callAsync([completion, result] { completion(result); });
        return 0;
    }

    OfflineExporter::Request request;
    request.snapshot = std::move(snapshot);
    request.destination = destination;
    request.useAiff = useAiff;
    return exporter.start(std::move(request), std::move(completion));
}

void SampleDicerAudioProcessor::cancelQuickExport(juce::uint64 jobId)
{
    exporter.cancel(jobId);
}

bool SampleDicerAudioProcessor::isExporting() const noexcept
{
    return exporter.isRunning();
}

juce::File SampleDicerAudioProcessor::renderDragWavFile()
{
    auto snapshot = buildRenderSnapshot();
    if (! snapshot.hasAnySample())
        return {};

    auto dragDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("SampleDicerDrag");
    if (! dragDir.createDirectory())
        return {};

    auto existing = dragDir.findChildFiles(juce::File::findFiles, false, "*.wav");
    if (existing.size() >= 16)
    {
        std::sort(existing.begin(), existing.end(),
                  [](const juce::File& a, const juce::File& b)
                  {
                      return a.getLastModificationTime() < b.getLastModificationTime();
                  });
        const int toDelete = existing.size() - 15;
        for (int i = 0; i < toDelete; ++i)
            existing[i].deleteFile();
    }

    juce::String baseName = "SampleDicer";
    for (int s = 0; s < 4; ++s)
    {
        if (slots[static_cast<size_t>(s)].file.existsAsFile())
        {
            baseName = slots[static_cast<size_t>(s)].file.getFileNameWithoutExtension();
            break;
        }
    }
    baseName = juce::File::createLegalFileName(baseName.trim());
    if (baseName.isEmpty())
        baseName = "SampleDicer";

    const auto stamp = juce::String(juce::Time::getHighResolutionTicks());
    const auto destination = dragDir.getNonexistentChildFile(baseName + "_" + stamp, ".wav", false);
    const auto tempPart = dragDir.getChildFile("." + destination.getFileNameWithoutExtension() + ".part");
    tempPart.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = tempPart.createOutputStream();
    if (stream == nullptr)
        return {};

    juce::WavAudioFormat wavFormat;
    const auto options = juce::AudioFormatWriterOptions {}
                             .withSampleRate(snapshot.sampleRate)
                             .withNumChannels(2)
                             .withBitsPerSample(24);
    auto writer = wavFormat.createWriterFor(stream, options);
    if (writer == nullptr)
    {
        tempPart.deleteFile();
        return {};
    }

    bool writeFailed = false;
    const auto result = OfflineExporter::render(snapshot, [&](const juce::AudioBuffer<float>& block)
    {
        if (! writer->writeFromAudioSampleBuffer(block, 0, block.getNumSamples()))
        {
            writeFailed = true;
            return false;
        }
        return true;
    });
    writer.reset();

    if (! result.success || writeFailed)
    {
        tempPart.deleteFile();
        return {};
    }

    if (! tempPart.moveFileTo(destination))
    {
        tempPart.deleteFile();
        return {};
    }

    return destination;
}

juce::Array<juce::File> SampleDicerAudioProcessor::collectSampleCandidates(const juce::File& folder,
                                                                           const juce::File& exclude) const
{
    juce::Array<juce::File> candidates;
    if (! folder.isDirectory())
        return candidates;

    const bool searchSubfolders = readSavedBoolSetting("diceSubfolders", diceSubfolders);
    if (searchSubfolders)
    {
        auto indexed = sampledicer::SampleDatabase::getInstance().getAllFilesInFolderRecursive(folder);
        for (const auto& candidate : indexed)
            if (candidate.existsAsFile())
                candidates.add(candidate);
    }

    if (candidates.isEmpty())
    {
        const auto wildcard = sampledicer::SampleDatabase::supportedAudioWildcard();
        for (const auto& entry : juce::RangedDirectoryIterator(folder, searchSubfolders, wildcard, juce::File::findFiles))
            candidates.add(entry.getFile());
    }

    if (exclude.existsAsFile() && candidates.size() > 1)
        candidates.removeFirstMatchingValue(exclude);

    return candidates;
}

juce::File SampleDicerAudioProcessor::sampleFolderForSlot(int s) const
{
    if (juce::isPositiveAndBelow(s, 4))
    {
        if (slots[static_cast<size_t>(s)].file.existsAsFile())
            return slots[static_cast<size_t>(s)].file.getParentDirectory();

        const auto slotFolder = state.state.getProperty("slotFolder" + juce::String(s + 1)).toString();
        if (slotFolder.isNotEmpty())
            return juce::File(slotFolder);
    }

    auto path = readSavedStringSetting("lastFolder");
    if (path.isEmpty())
        path = state.state.getProperty("lastFolder").toString();
    return juce::File(path);
}

void SampleDicerAudioProcessor::setSlotFolder(int s, const juce::File& folder)
{
    if (! juce::isPositiveAndBelow(s, 4) || ! folder.isDirectory())
        return;

    state.state.setProperty("slotFolder" + juce::String(s + 1), folder.getFullPathName(), nullptr);
    state.state.setProperty("lastFolder", folder.getFullPathName(), nullptr);
    juce::PropertiesFile file(processorSettingsOptions());
    file.setValue("slotFolder" + juce::String(s + 1), folder.getFullPathName());
    file.setValue("lastFolder", folder.getFullPathName());
    file.saveIfNeeded();
}

juce::File SampleDicerAudioProcessor::lastFolder() const
{
    auto path = readSavedStringSetting("lastFolder");
    if (path.isEmpty())
        path = state.state.getProperty("lastFolder").toString();
    return juce::File(path);
}

void SampleDicerAudioProcessor::playAuditionSample(const juce::File& file, float gain)
{
    if (! file.existsAsFile())
    {
        stopAudition();
        return;
    }

    engine.setAuditionGain(gain);
    sampleLoader.requestAudition(file);
}

void SampleDicerAudioProcessor::stopAudition()
{
    engine.stopAudition();
}

bool SampleDicerAudioProcessor::isAuditioning() const noexcept
{
    return engine.isAuditioning();
}

void SampleDicerAudioProcessor::setAuditionGain(float gain) noexcept
{
    engine.setAuditionGain(gain);
}

float SampleDicerAudioProcessor::getAuditionGain() const noexcept
{
    return engine.getAuditionGain();
}

bool SampleDicerAudioProcessor::loadRandomSampleFromFolder(int s, const juce::File& folder, const juce::File& exclude)
{
    const auto candidates = collectSampleCandidates(folder, exclude);
    if (candidates.isEmpty())
        return false;

    return loadSample(s, candidates[uiRandom.nextInt(candidates.size())]);
}

bool SampleDicerAudioProcessor::anySlotSolo() const
{
    for (int s = 0; s < 4; ++s)
        if (rtParameters[static_cast<size_t>(s)].solo->load() > 0.5f && engine.hasPublishedSample(s))
            return true;
    return false;
}

bool SampleDicerAudioProcessor::isSlotAudible(int s) const
{
    if (! juce::isPositiveAndBelow(s, 4))
        return false;
    if (rtParameters[static_cast<size_t>(s)].mute->load() > 0.5f)
        return false;
    if (anySlotSolo() && rtParameters[static_cast<size_t>(s)].solo->load() <= 0.5f)
        return false;
    return true;
}

void SampleDicerAudioProcessor::clampStartFade(int s)
{
    if (! juce::isPositiveAndBelow(s, 4))
        return;

    const auto start = state.getRawParameterValue(id(s, "start"))->load();
    const auto fade = state.getRawParameterValue(id(s, "fade"))->load();
    if (start > fade)
        if (auto* parameter = state.getParameter(id(s, "fade")))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(start));
}

void SampleDicerAudioProcessor::requestRandomizeAction(RandomizeAction action)
{
    const auto index = static_cast<int>(action);
    if (! juce::isPositiveAndBelow(index, 7))
        return;

    if (auto* parameter = state.getParameter(actionParameterId(index)))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(1.0f);
        parameter->endChangeGesture();
    }
}

void SampleDicerAudioProcessor::triggerUiNote(bool noteOn) noexcept
{
    pendingUiNoteEvents.fetch_or(noteOn ? 1u : 2u, std::memory_order_release);
}

void SampleDicerAudioProcessor::setDefaultDisableMinFade(bool enabled)
{
    writeSavedSetting("disableMinFade", enabled);
}

void SampleDicerAudioProcessor::setDiceSubfolders(bool enabled)
{
    diceSubfolders = enabled;
    writeSavedSetting("diceSubfolders", enabled);
}

bool SampleDicerAudioProcessor::getDiceSubfolders() const
{
    return readSavedBoolSetting("diceSubfolders", diceSubfolders);
}

void SampleDicerAudioProcessor::parameterChanged(const juce::String& parameterId, float newValue)
{
    if (newValue <= 0.5f)
        return;

    for (int action = 0; action < 7; ++action)
    {
        if (parameterId == actionParameterId(action))
        {
            pendingRandomizeActions.fetch_or(1u << static_cast<uint32_t>(action), std::memory_order_release);
            triggerAsyncUpdate();
            break;
        }
    }
}

void SampleDicerAudioProcessor::handleAsyncUpdate()
{
    const auto actions = pendingRandomizeActions.exchange(0, std::memory_order_acq_rel);
    for (int action = 0; action < 7; ++action)
        if ((actions & (1u << static_cast<uint32_t>(action))) != 0)
            if (auto* parameter = state.getParameter(actionParameterId(action)))
                parameter->setValueNotifyingHost(0.0f);

    if ((actions & 1u) != 0)
        dice(true, true);
    if ((actions & 2u) != 0)
        dice(true, false);
    if ((actions & 4u) != 0)
        dice(false, true);

    for (int slot = 0; slot < 4; ++slot)
        if ((actions & (1u << static_cast<uint32_t>(slot + 3))) != 0)
            diceSlot(slot);

    SampleLoader::Completion completion;
    while (sampleLoader.popCompletion(completion))
        handleLoadCompletion(completion);

    engine.reclaimSamples();
}

juce::String SampleDicerAudioProcessor::takeLoadError()
{
    auto error = lastLoadError;
    lastLoadError.clear();
    return error;
}

void SampleDicerAudioProcessor::handleLoadCompletion(const SampleLoader::Completion& completion)
{
    if (! juce::isPositiveAndBelow(completion.target, 4))
        return;

    auto& slot = slots[static_cast<size_t>(completion.target)];
    if (completion.request != slot.loadRequest)
        return;

    if (! completion.success)
    {
        lastLoadError = completion.error;
        slot.pendingFile = juce::File {};
        if (slot.fromRestore || ! completion.file.existsAsFile())
        {
            slot.file = completion.file;
            slot.missing = true;
            slot.missingPath = completion.file.getFullPathName();
        }
        else
        {
            state.state.setProperty("file" + juce::String(completion.target + 1),
                                    slot.file.existsAsFile() ? slot.file.getFullPathName() : juce::String {},
                                    nullptr);
        }
        slot.fromRestore = false;
        return;
    }

    const auto& f = completion.file;
    const auto s = completion.target;
    slot.file = f;
    slot.pendingFile = juce::File {};
    slot.missing = false;
    slot.missingPath.clear();

    if (slot.fromRestore)
    {
        slot.fromRestore = false;
        return;
    }

    state.state.setProperty("file" + juce::String(s + 1), f.getFullPathName(), nullptr);
    state.state.setProperty("slotFolder" + juce::String(s + 1), f.getParentDirectory().getFullPathName(), nullptr);
    state.state.setProperty("lastFolder", f.getParentDirectory().getFullPathName(), nullptr);
    writeSavedSetting("lastFolder", f.getParentDirectory().getFullPathName());
}

ParameterSnapshot SampleDicerAudioProcessor::parameterSnapshot() const
{
    ParameterSnapshot parameters;
    for (size_t i = 0; i < parameters.slots.size(); ++i)
    {
        const auto& rt = rtParameters[i];
        auto& slot = parameters.slots[i];
        slot.gainDb = rt.gain->load();
        slot.pan = rt.pan->load();
        slot.pitch = rt.pitch->load();
        slot.start = rt.start->load();
        slot.shift = rt.shift->load();
        slot.fade = rt.fade->load();
        slot.startFadeLengthMs = rt.startFadeLength->load();
        slot.fadeLengthMs = rt.fadeLength->load();
        slot.startFadeCurve = rt.startFadeCurve->load();
        slot.fadeCurve = rt.fadeCurve->load();
        slot.locked = rt.locked->load() > 0.5f;
        slot.mute = rt.mute->load() > 0.5f;
        slot.solo = rt.solo->load() > 0.5f;
        slot.reverse = rt.reverse->load() > 0.5f;
    }

    auto& g = parameters.global;
    g.voices = juce::roundToInt(rtVoices->load());
    g.burst = rtBurst->load() > 0.5f;
    g.burstRate = rtBurstRate->load();
    g.pte = rtPte->load() > 0.5f;
    g.keytrack = rtKey->load() > 0.5f;
    g.roundRobin = rtRoundRobin->load() > 0.5f;
    g.glitchMode = rtGlitchMode->load() > 0.5f;
    g.disableMinFade = rtDisableMinFade->load() > 0.5f;
    g.masterSoftClip = rtSoftClip->load() > 0.5f;
    g.masterGainDb = rtMasterGain->load();
    g.masterAttackMs = rtMasterAttack->load();
    g.masterDecayMs = rtMasterDecay->load();
    g.masterSustain = rtMasterSustain->load();
    g.masterReleaseMs = rtMasterRelease->load();
    g.randomVolume = rtRandomVolume->load();
    g.randomPitch = rtRandomPitch->load();
    g.randomStart = rtRandomStart->load();
    g.randomShift = rtRandomShift->load();
    g.randomFade = rtRandomFade->load();
    return parameters;
}

void SampleDicerAudioProcessor::processBlock(juce::AudioBuffer<float>& out, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals n;
    out.clear();

    const auto uiEvents = pendingUiNoteEvents.exchange(0, std::memory_order_acq_rel);
    if ((uiEvents & 1u) != 0u && (uiEvents & 2u) != 0u)
    {
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), juce::jmax(0, out.getNumSamples() - 1));
    }
    else
    {
        if ((uiEvents & 2u) != 0u)
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        if ((uiEvents & 1u) != 0u)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    }

    const auto parameters = parameterSnapshot();
    if (auto* playHead = getPlayHead())
    {
        if (auto position = playHead->getPosition())
        {
            const auto playing = position->getIsPlaying();
            if (transportStateKnown && playing != lastTransportPlaying)
                engine.stopAllVoices();
            lastTransportPlaying = playing;
            transportStateKnown = true;
        }
    }

    engine.process(out, midi, parameters);
}

SampleDicerAudioProcessor::Generation SampleDicerAudioProcessor::captureCurrentGeneration() const
{
    Generation generation;
    for (int s = 0; s < 4; ++s)
    {
        const auto& slot = slots[static_cast<size_t>(s)];
        generation.files[static_cast<size_t>(s)] = slot.pendingFile.existsAsFile() ? slot.pendingFile : slot.file;

        int index = 0;
        for (auto name : { "gain", "pitch", "start", "shift", "fade", "pan" })
            generation.values[static_cast<size_t>(s)][static_cast<size_t>(index++)] =
                state.getRawParameterValue(id(s, name))->load();

        generation.reverses[static_cast<size_t>(s)] =
            state.getRawParameterValue(id(s, "reverse"))->load() > 0.5f;
    }
    return generation;
}

void SampleDicerAudioProcessor::pushHistoryState(const Generation& stateBeforeChange)
{
    if (historyIndex >= 0 && historyIndex + 1 < static_cast<int>(history.size()))
        history.erase(history.begin() + historyIndex + 1, history.end());

    if (history.empty())
    {
        history.push_back(stateBeforeChange);
        historyIndex = 0;
    }
    else
    {
        history[static_cast<size_t>(historyIndex)] = stateBeforeChange;
    }
}

void SampleDicerAudioProcessor::finalizeHistoryState()
{
    history.push_back(captureCurrentGeneration());
    while (static_cast<int>(history.size()) > maxHistorySize)
        history.erase(history.begin());
    historyIndex = static_cast<int>(history.size()) - 1;
}

void SampleDicerAudioProcessor::applyGeneration(const Generation& generation)
{
    for (int s = 0; s < 4; ++s)
    {
        const auto& file = generation.files[static_cast<size_t>(s)];
        if (file.existsAsFile())
            loadSample(s, file);
        else
            clearSample(s);

        int index = 0;
        for (auto name : { "gain", "pitch", "start", "shift", "fade", "pan" })
        {
            if (auto* p = state.getParameter(id(s, name)))
                p->setValueNotifyingHost(p->convertTo0to1(generation.values[static_cast<size_t>(s)][static_cast<size_t>(index)]));
            ++index;
        }

        if (auto* revParam = state.getParameter(id(s, "reverse")))
            revParam->setValueNotifyingHost(generation.reverses[static_cast<size_t>(s)] ? 1.0f : 0.0f);

        clampStartFade(s);
    }
}

void SampleDicerAudioProcessor::dice(bool files, bool values)
{
    pushHistoryState(captureCurrentGeneration());

    for (int s = 0; s < 4; ++s)
    {
        if (state.getRawParameterValue(id(s, "lock"))->load() > 0.5f)
            continue;

        if (files)
        {
            const auto& slot = slots[static_cast<size_t>(s)];
            const auto current = slot.pendingFile.existsAsFile() ? slot.pendingFile : slot.file;
            loadRandomSampleFromFolder(s, sampleFolderForSlot(s), current);
        }

        if (values)
        {
            for (auto name : { "gain", "pitch", "start", "shift", "fade" })
            {
                auto* p = state.getParameter(id(s, name));
                const auto amount = state.getRawParameterValue(
                    "random." + juce::String(juce::String(name) == "gain" ? "volume" : name))->load();
                p->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, p->getValue() + (uiRandom.nextFloat() * 2.0f - 1.0f) * amount));
            }
        }

        clampStartFade(s);
    }

    finalizeHistoryState();
}

bool SampleDicerAudioProcessor::diceSlot(int s)
{
    if (! juce::isPositiveAndBelow(s, 4))
        return false;

    pushHistoryState(captureCurrentGeneration());
    const auto& slot = slots[static_cast<size_t>(s)];
    const auto current = slot.pendingFile.existsAsFile() ? slot.pendingFile : slot.file;
    const bool loaded = loadRandomSampleFromFolder(s, sampleFolderForSlot(s), current);
    finalizeHistoryState();
    return loaded;
}

void SampleDicerAudioProcessor::back()
{
    if (! canGoBack())
        return;

    history[static_cast<size_t>(historyIndex)] = captureCurrentGeneration();
    --historyIndex;
    applyGeneration(history[static_cast<size_t>(historyIndex)]);
}

void SampleDicerAudioProcessor::forward()
{
    if (! canGoForward())
        return;

    history[static_cast<size_t>(historyIndex)] = captureCurrentGeneration();
    ++historyIndex;
    applyGeneration(history[static_cast<size_t>(historyIndex)]);
}

void SampleDicerAudioProcessor::getStateInformation(juce::MemoryBlock& b)
{
    auto tree = state.copyState();
    b = StateCodec::encode(tree);
}

void SampleDicerAudioProcessor::setStateInformation(const void* d, int z)
{
    const auto decoded = StateCodec::decode(d, z);
    if (! decoded.has_value())
        return;

    state.replaceState(decoded->state);
    history.clear();
    historyIndex = -1;
    engine.requestStopAllVoices();

    for (int s = 0; s < 4; ++s)
    {
        sampleLoader.requestClear(s);
        slots[static_cast<size_t>(s)].file = juce::File {};
        slots[static_cast<size_t>(s)].pendingFile = juce::File {};
        slots[static_cast<size_t>(s)].missing = false;
        slots[static_cast<size_t>(s)].missingPath.clear();
        slots[static_cast<size_t>(s)].fromRestore = true;
        slots[static_cast<size_t>(s)].loadRequest = 0;
    }

    for (int s = 0; s < 4; ++s)
    {
        const auto path = decoded->files[static_cast<size_t>(s)];
        if (path.isEmpty())
        {
            slots[static_cast<size_t>(s)].loadRequest = sampleLoader.requestClear(s);
            slots[static_cast<size_t>(s)].fromRestore = false;
            continue;
        }

        const juce::File f(path);
        if (! f.existsAsFile())
        {
            slots[static_cast<size_t>(s)].file = f;
            slots[static_cast<size_t>(s)].missing = true;
            slots[static_cast<size_t>(s)].missingPath = path;
            slots[static_cast<size_t>(s)].fromRestore = false;
            continue;
        }

        slots[static_cast<size_t>(s)].loadRequest = sampleLoader.requestLoad(s, f);
    }
}

juce::AudioProcessorEditor* SampleDicerAudioProcessor::createEditor()
{
    return new SampleDicerAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SampleDicerAudioProcessor();
}
