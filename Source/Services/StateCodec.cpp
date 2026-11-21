#include "StateCodec.h"

#include <juce_audio_processors/juce_audio_processors.h>

std::optional<StateCodec::Decoded> StateCodec::decode(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return std::nullopt;

    auto xml = juce::AudioProcessor::getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr)
        return std::nullopt;

    auto tree = juce::ValueTree::fromXml(*xml);
    if (! tree.isValid() || ! tree.hasType("STATE"))
        return std::nullopt;

    const auto schemaVersion = static_cast<int>(tree.getProperty("schemaVersion", 0));
    if (schemaVersion < 0 || schemaVersion > currentSchemaVersion)
        return std::nullopt;

    Decoded decoded;
    decoded.state = tree;
    decoded.schemaVersion = schemaVersion;

    for (int slot = 0; slot < 4; ++slot)
        decoded.files[static_cast<size_t>(slot)] =
            tree.getProperty("file" + juce::String(slot + 1)).toString();

    return decoded;
}

juce::MemoryBlock StateCodec::encode(juce::ValueTree state)
{
    juce::MemoryBlock block;
    if (! state.isValid())
        return block;

    state.setProperty("schemaVersion", currentSchemaVersion, nullptr);
    if (auto xml = state.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, block);

    return block;
}
