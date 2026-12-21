// Offline A/B renderer: loads a .vst3 by path, optionally applies a Basilica
// preset JSON (and IR files) through the plug-in's own state, processes a WAV.
//
//   render <plugin.vst3> <in.wav> <out.wav> [--preset p.json] [--ir-a f.wav] [--ir-b f.wav]
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

namespace
{
constexpr juce::uint32 xmlMagic = 0x21324356; // AudioProcessor::copyXmlToBinary

int fail (const juce::String& message)
{
    std::fprintf (stderr, "render: %s\n", message.toRawUTF8());
    return 1;
}

void pump (int milliseconds)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
}

void setParameter (juce::XmlElement& state, const juce::String& id, const juce::String& value)
{
    for (auto* child : state.getChildIterator())
        if (child->getStringAttribute ("id") == id)
        {
            child->setAttribute ("value", value);
            return;
        }

    auto* param = state.createNewChildElement ("PARAM");
    param->setAttribute ("id", id);
    param->setAttribute ("value", value);
}

// The hosted state is XML "VST3PluginState" whose IComponent child holds the
// plug-in's own getStateInformation() blob followed by JUCE's private data.
juce::String applyState (juce::AudioPluginInstance& plugin, const juce::File& preset,
                         const juce::File& irA, const juce::File& irB)
{
    juce::MemoryBlock hosted;
    plugin.getStateInformation (hosted);

    auto outer = juce::AudioProcessor::getXmlFromBinary (hosted.getData(), (int) hosted.getSize());
    if (outer == nullptr)
        return "cannot parse hosted state";

    auto* component = outer->getChildByName ("IComponent");
    juce::MemoryBlock raw;
    if (component == nullptr || ! raw.fromBase64Encoding (component->getAllSubText()) || raw.getSize() < 9)
        return "no IComponent state";

    const auto* bytes = static_cast<const char*> (raw.getData());
    if (juce::ByteOrder::littleEndianInt (bytes) != xmlMagic)
        return "plug-in state is not copyXmlToBinary data";

    const auto length = (size_t) juce::ByteOrder::littleEndianInt (bytes + 4);
    const auto used = length + 9; // header, text, terminating zero
    if (used > raw.getSize())
        return "truncated plug-in state";

    auto inner = juce::AudioProcessor::getXmlFromBinary (bytes, (int) used);
    if (inner == nullptr)
        return "cannot parse plug-in state";

    if (preset != juce::File())
    {
        const auto json = juce::JSON::parse (preset);
        auto* parameters = json["parameters"].getDynamicObject();
        if (parameters == nullptr)
            return "preset has no parameters: " + preset.getFullPathName();

        for (const auto& property : parameters->getProperties())
            setParameter (*inner, property.name.toString(), property.value.toString());

        if (json.hasProperty ("stateVersion"))
            inner->setAttribute ("stateVersion", (int) json["stateVersion"]);
    }

    // Nave's state properties.
    // Embedded audio wins over a path, so drop what a default instance embeds.
    if (irA != juce::File())
    {
        inner->removeAttribute ("base64:irAudioA");
        inner->setAttribute ("irFilePath", irA.getFullPathName());
    }
    if (irB != juce::File())
    {
        inner->removeAttribute ("base64:irAudioB");
        inner->setAttribute ("irFilePathB", irB.getFullPathName());
    }

    if (std::getenv ("RENDER_DEBUG") != nullptr)
        std::fprintf (stderr, "%s\n", inner->toString().toRawUTF8());

    juce::MemoryBlock rebuilt;
    juce::AudioProcessor::copyXmlToBinary (*inner, rebuilt);
    rebuilt.append (bytes + used, raw.getSize() - used);

    component->deleteAllTextElements();
    component->addTextElement (rebuilt.toBase64Encoding());
    if (auto* controller = outer->getChildByName ("IEditController"))
        outer->removeChildElement (controller, true);

    juce::MemoryBlock result;
    juce::AudioProcessor::copyXmlToBinary (*outer, result);
    plugin.setStateInformation (result.getData(), (int) result.getSize());

    // Also drive the parameters through the host API, the way a DAW does: some
    // plug-ins only react to parameter changes, not to a replaced state.
    if (preset != juce::File())
    {
        const auto json = juce::JSON::parse (preset);
        int mapped = 0;
        for (const auto& property : json["parameters"].getDynamicObject()->getProperties())
        {
            const auto id = property.name.toString();
            const juce::StringArray candidates { juce::String (id.hashCode()),
                                                 juce::String ((juce::uint32) id.hashCode()),
                                                 juce::String (id.hashCode() & 0x7fffffff) };
            for (auto* parameter : plugin.getParameters())
                if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (parameter);
                    hosted != nullptr && candidates.contains (hosted->getParameterID()))
                {
                    const double raw = (double) property.value;
                    const float normalised = parameter->isDiscrete() && parameter->getNumSteps() > 1
                                                 ? (float) (raw / (parameter->getNumSteps() - 1))
                                                 : parameter->getValueForText (juce::String (raw));
                    parameter->setValue (juce::jlimit (0.0f, 1.0f, normalised));
                    ++mapped;
                    break;
                }
        }
        std::fprintf (stderr, "mapped %d parameters\n", mapped);
    }

    if (std::getenv ("RENDER_DEBUG") != nullptr)
    {
        juce::MemoryBlock again;
        plugin.getStateInformation (again);
        if (auto readBack = juce::AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize()))
            if (auto* comp = readBack->getChildByName ("IComponent"))
            {
                juce::MemoryBlock raw2;
                raw2.fromBase64Encoding (comp->getAllSubText());
                if (auto x = juce::AudioProcessor::getXmlFromBinary (raw2.getData(), (int) raw2.getSize()))
                    std::fprintf (stderr, "READBACK %s\n", x->toString().toRawUTF8());
            }
        for (auto* p : plugin.getParameters())
            std::fprintf (stderr, "P %s %s = %f\n", p->getName (40).toRawUTF8(),
                          dynamic_cast<juce::HostedAudioProcessorParameter*> (p)->getParameterID().toRawUTF8(), p->getValue());
    }
    return {};
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::StringArray args (argv + 1, argc - 1);
    if (args.size() < 3)
        return fail ("usage: render <plugin.vst3> <in.wav> <out.wav> [--preset j] [--ir-a w] [--ir-b w]");

    const auto cwd = juce::File::getCurrentWorkingDirectory();
    juce::File preset, irA, irB;
    for (int i = 3; i + 1 < args.size(); i += 2)
    {
        if (args[i] == "--preset") preset = cwd.getChildFile (args[i + 1]);
        else if (args[i] == "--ir-a") irA = cwd.getChildFile (args[i + 1]);
        else if (args[i] == "--ir-b") irB = cwd.getChildFile (args[i + 1]);
        else return fail ("unknown option " + args[i]);
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (cwd.getChildFile (args[1])));
    if (reader == nullptr)
        return fail ("cannot read " + args[1]);

    const auto sampleRate = reader->sampleRate;
    const int length = (int) reader->lengthInSamples;
    const int blockSize = 512;

    juce::VST3PluginFormat vst3;
    juce::OwnedArray<juce::PluginDescription> types;
    vst3.findAllTypesForFile (types, cwd.getChildFile (args[0]).getFullPathName());
    if (types.isEmpty())
        return fail ("no plug-in found in " + args[0]);

    juce::String error;
    auto plugin = vst3.createInstanceFromDescription (*types[0], sampleRate, blockSize, error);
    if (plugin == nullptr)
        return fail ("cannot load " + args[0] + ": " + error);

    plugin->enableAllBuses();
    plugin->setNonRealtime (true);
    plugin->prepareToPlay (sampleRate, blockSize);
    pump (500);

    const auto stateError = applyState (*plugin, preset, irA, irB);
    if (stateError.isNotEmpty())
        return fail (stateError);

    // Let message-thread reconfiguration and IR loading finish, then re-prepare
    // so parameter smoothers start at their target values.
    pump (std::getenv ("RENDER_SETTLE_MS") != nullptr ? juce::String (std::getenv ("RENDER_SETTLE_MS")).getIntValue() : 1500);
    plugin->releaseResources();
    plugin->prepareToPlay (sampleRate, blockSize);
    pump (500);

    const int channels = juce::jmax (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels(), 2);
    juce::AudioBuffer<float> input (2, length);
    reader->read (&input, 0, length, 0, true, true);

    const int latency = plugin->getLatencySamples();
    juce::AudioBuffer<float> output (2, length);
    juce::AudioBuffer<float> block (channels, blockSize);
    juce::MidiBuffer midi;

    for (int position = 0; position < length + latency; position += blockSize)
    {
        block.clear();
        const int available = juce::jlimit (0, blockSize, length - position);
        for (int channel = 0; channel < 2 && available > 0; ++channel)
            block.copyFrom (channel, 0, input, channel, position, available);

        plugin->processBlock (block, midi);

        for (int i = 0; i < blockSize; ++i)
        {
            const int target = position + i - latency;
            if (target >= 0 && target < length)
                for (int channel = 0; channel < 2; ++channel)
                    output.setSample (channel, target, block.getSample (channel, i));
        }
    }

    const auto outFile = cwd.getChildFile (args[2]);
    outFile.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (outFile.createOutputStream());
    juce::WavAudioFormat wav;
    // 32-bit float so that anything above full scale survives for measuring.
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                   .withSampleRate (sampleRate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (32)
                                                   .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (output, 0, length))
        return fail ("cannot write " + args[2]);

    std::printf ("ok latency=%d peak=%.4f\n", latency, output.getMagnitude (0, length));
    return 0;
}
