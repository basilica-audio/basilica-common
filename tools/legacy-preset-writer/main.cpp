// Legacy preset writer harness.
//
// Compiled once per (plugin, release tag) together with that tag's own,
// unmodified src/presets/PresetManager.{h,cpp} and src/params/ParameterLayout.cpp
// (the build picks them up from LEGACY_SRC_DIR, see CMakeLists.txt). The program
//
//   1. builds a processor with that tag's ParameterLayout,
//   2. drives the OLD PresetManager::saveUserPreset() through a fixed set of
//      parameter scenarios, so the files on disk are what that release wrote,
//   3. loads every file back through the OLD PresetManager and records the plain
//      parameter values the old code ends up applying ("expected"),
//   4. optionally imports a directory of factory preset JSON files the same way,
//   5. writes everything to <out>/result.json: the layout descriptor, the
//      scenarios and the expected values.
//
// Nothing here is part of the shipped library; it only produces test data.

#include <juce_audio_processors/juce_audio_processors.h>

#include "presets/PresetManager.h"

#if defined(LEGACY_HAS_IR_REFERENCE)
 #include "presets/IrReference.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#ifndef LEGACY_LAYOUT_NAMESPACE
 #error "LEGACY_LAYOUT_NAMESPACE must name the namespace of the plugin's createParameterLayout()"
#endif

#include "params/ParameterLayout.h"

namespace
{
    using basilica::presets::PresetManager;
    using basilica::presets::PresetManagerConfig;

    class HarnessProcessor : public juce::AudioProcessor
    {
    public:
        HarnessProcessor()
            : juce::AudioProcessor (BusesProperties()
                                        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
              apvts (*this, nullptr, "Parameters", LEGACY_LAYOUT_NAMESPACE::createParameterLayout())
        {
        }

        const juce::String getName() const override { return "LegacyPresetWriterHarness"; }
        void prepareToPlay (double, int) override {}
        void releaseResources() override {}
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
        using juce::AudioProcessor::processBlock;
        double getTailLengthSeconds() const override { return 0.0; }
        bool acceptsMidi() const override { return false; }
        bool producesMidi() const override { return false; }
        juce::AudioProcessorEditor* createEditor() override { return nullptr; }
        bool hasEditor() const override { return false; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}
        void getStateInformation (juce::MemoryBlock&) override {}
        void setStateInformation (const void*, int) override {}

        juce::AudioProcessorValueTreeState apvts;
    };

    std::vector<juce::RangedAudioParameter*> rangedParameters (HarnessProcessor& processor)
    {
        std::vector<juce::RangedAudioParameter*> result;

        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                result.push_back (ranged);

        return result;
    }

    // Plain value as the old code reports it: normalised value read back from
    // the parameter, converted to the plain range.
    double plainValueOf (juce::RangedAudioParameter& parameter)
    {
        return static_cast<double> (parameter.convertFrom0to1 (parameter.getValue()));
    }

    juce::var valuesObject (HarnessProcessor& processor)
    {
        auto* object = new juce::DynamicObject();

        for (auto* parameter : rangedParameters (processor))
            object->setProperty (parameter->paramID, plainValueOf (*parameter));

        return juce::var (object);
    }

    // Describes a parameter's mapping well enough for a test processor built
    // from plain NormalisableRange<float> to reproduce it: start/end/interval
    // plus either a power skew, a base-10 logarithmic mapping or a power taper. The mapping is
    // then verified against the real parameter at several points; a layout
    // whose mapping cannot be reproduced stops the run instead of producing a
    // corpus the test cannot interpret.
    juce::var describe (juce::RangedAudioParameter& parameter)
    {
        // Choice, bool and int parameters are rebuilt as the same JUCE type, so
        // their rounding rules are the real ones.
        auto* described = new juce::DynamicObject();
        described->setProperty ("id", parameter.paramID);
        described->setProperty ("name", parameter.getName (128));

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&parameter))
        {
            juce::Array<juce::var> names;

            for (auto& name : choice->choices)
                names.add (name);

            described->setProperty ("kind", "choice");
            described->setProperty ("choices", names);
            described->setProperty ("default", static_cast<int> (parameter.convertFrom0to1 (parameter.getDefaultValue())));
            return juce::var (described);
        }

        if (dynamic_cast<juce::AudioParameterBool*> (&parameter) != nullptr)
        {
            described->setProperty ("kind", "bool");
            described->setProperty ("default", parameter.getDefaultValue() >= 0.5f);
            return juce::var (described);
        }

        if (auto* integer = dynamic_cast<juce::AudioParameterInt*> (&parameter))
        {
            described->setProperty ("kind", "int");
            described->setProperty ("min", integer->getRange().getStart());
            described->setProperty ("max", integer->getRange().getEnd());
            described->setProperty ("default", static_cast<int> (parameter.convertFrom0to1 (parameter.getDefaultValue())));
            return juce::var (described);
        }

        const auto& range = parameter.getNormalisableRange();
        const float start = range.start, end = range.end, interval = range.interval;

        // Candidate 1: whatever NormalisableRange's own skew says.
        // Candidate 2: base-10 logarithmic (juce::mapToLog10).
        // The sample points avoid exact rounding ties.
        const auto matches = [&] (auto&& toPlain)
        {
            for (const float normalised : { 0.0f, 0.0731f, 0.1937f, 0.3173f, 0.5391f, 0.6127f, 0.8219f, 0.9371f, 1.0f })
            {
                const auto expected = parameter.convertFrom0to1 (normalised);
                const auto candidate = toPlain (normalised);
                const auto snappedCandidate = juce::NormalisableRange<float> (start, end, interval).snapToLegalValue (candidate);

                if (std::abs (expected - snappedCandidate) > 1.0e-4f * std::max (1.0f, std::abs (expected)))
                    return false;
            }

            return true;
        };

        juce::String mapping;
        float skew = range.skew;

        // Candidate 3: power taper, start + (end - start) * n^exponent, with the
        // exponent fitted at the midpoint (seraph's doubleDetune).
        float exponent = 1.0f;

        if (end > start)
        {
            const auto proportion = (parameter.convertFrom0to1 (0.5f) - start) / (end - start);

            if (proportion > 0.0f && proportion < 1.0f)
                exponent = std::log (proportion) / std::log (0.5f);
        }

        if (matches ([&] (float n) { return juce::NormalisableRange<float> (start, end, 0.0f, skew).convertFrom0to1 (n); }))
            mapping = "skew";
        else if (start > 0.0f && matches ([&] (float n) { return juce::mapToLog10 (n, start, end); }))
            mapping = "log10";
        else if (matches ([&] (float n) { return start + (end - start) * std::pow (n, exponent); }))
            mapping = "power";
        else
        {
            std::fprintf (stderr, "unsupported parameter mapping for '%s'\n", parameter.paramID.toRawUTF8());
            std::exit (3);
        }

        described->setProperty ("kind", "float");
        described->setProperty ("min", static_cast<double> (start));
        described->setProperty ("max", static_cast<double> (end));
        described->setProperty ("interval", static_cast<double> (interval));
        described->setProperty ("mapping", mapping);

        if (mapping == "skew")
            described->setProperty ("skew", static_cast<double> (skew));

        if (mapping == "power")
            described->setProperty ("exponent", static_cast<double> (exponent));

        described->setProperty ("default", static_cast<double> (parameter.convertFrom0to1 (parameter.getDefaultValue())));
        return juce::var (described);
    }

    struct Arguments
    {
        juce::String pluginId, pluginName, pluginVersion;
        juce::File outDirectory, importDirectory;
        juce::String legacyCutoff;
        juce::StringArray legacyDefaults; // "id=value"
        bool naveMigration = false;
        bool irReference = false;
    };

    Arguments parseArguments (int argc, char** argv)
    {
        Arguments arguments;

        for (int i = 1; i < argc; ++i)
        {
            const juce::String flag (argv[i]);
            const auto next = [&] { return i + 1 < argc ? juce::String (argv[++i]) : juce::String(); };

            if (flag == "--plugin-id") arguments.pluginId = next();
            else if (flag == "--plugin-name") arguments.pluginName = next();
            else if (flag == "--plugin-version") arguments.pluginVersion = next();
            else if (flag == "--out") arguments.outDirectory = juce::File (next());
            else if (flag == "--import-dir") arguments.importDirectory = juce::File (next());
            else if (flag == "--legacy-cutoff") arguments.legacyCutoff = next();
            else if (flag == "--legacy-default") arguments.legacyDefaults.add (next());
            else if (flag == "--nave-migration") arguments.naveMigration = true;
            else if (flag == "--ir-reference") arguments.irReference = true;
        }

        return arguments;
    }

    // A deterministic stream in [0, 1): the scenarios must be reproducible.
    struct Lcg
    {
        explicit Lcg (juce::uint32 seed) : state (seed) {}

        float next()
        {
            state = state * 1664525u + 1013904223u;
            return static_cast<float> (state >> 8) / static_cast<float> (1u << 24);
        }

        juce::uint32 state;
    };

    void setAllNormalised (HarnessProcessor& processor, const std::vector<float>& normalised)
    {
        const auto parameters = rangedParameters (processor);

        for (size_t i = 0; i < parameters.size(); ++i)
            parameters[i]->setValueNotifyingHost (normalised[i]);
    }

    std::vector<float> filled (size_t count, float value) { return std::vector<float> (count, value); }
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto arguments = parseArguments (argc, argv);

    if (arguments.pluginId.isEmpty() || ! arguments.outDirectory.getFullPathName().isNotEmpty())
    {
        std::fprintf (stderr, "usage: legacy_writer --plugin-id ID --plugin-name NAME --plugin-version V --out DIR "
                              "[--import-dir DIR] [--legacy-cutoff V --legacy-default id=value ...] "
                              "[--nave-migration] [--ir-reference]\n");
        return 2;
    }

    HarnessProcessor processor;
    const auto parameters = rangedParameters (processor);

    const auto presetsDirectory = arguments.outDirectory.getChildFile ("user");
    presetsDirectory.deleteRecursively();
    presetsDirectory.createDirectory();

    PresetManagerConfig config;
    config.pluginId = arguments.pluginId;
    config.pluginName = arguments.pluginName;
    config.manufacturerName = "Basilica Audio";
    config.pluginVersion = arguments.pluginVersion;
    config.userPresetsDirectoryOverrideForTests = presetsDirectory;

#if defined(LEGACY_HAS_LEGACY_PARAMETER_DEFAULTS)
    // Crypta's production wiring (PluginProcessor.cpp, makeConfig): the
    // back-fill that pins pre-v0.3.0 presets to the Classic engines. Without
    // it the old code's behaviour would not be the plugin's behaviour.
    if (arguments.legacyCutoff.isNotEmpty())
    {
        config.legacyParameterCutoffVersion = arguments.legacyCutoff;

        for (auto& entry : arguments.legacyDefaults)
            config.legacyParameterDefaults.push_back ({ entry.upToFirstOccurrenceOf ("=", false, false),
                                                        entry.fromFirstOccurrenceOf ("=", false, false).getFloatValue() });
    }
#endif

    PresetManager manager (processor.apvts, config, {});

#if defined(LEGACY_HAS_SCHEMA_MIGRATION)
    if (arguments.naveMigration)
    {
        // Stand-in for Nave's IrState::migrateParametersIfNeeded()
        // (src/state/IrStateSerialization.cpp, v0.5.0): a preset declaring a
        // schema older than 2 pins alignMode to its first choice (Legacy).
        manager.setSchemaMigrationCallback ([&processor] (int declaredVersion)
        {
            if (declaredVersion >= 2)
                return;

            if (auto* parameter = processor.apvts.getParameter ("alignMode"))
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (0.0f));
        });
    }
#endif

#if defined(LEGACY_HAS_IR_REFERENCE) && defined(LEGACY_HAS_EXTRA_FIELD_HOOKS)
    if (arguments.irReference)
    {
        // The real IrReference.cpp of the tag writes the "ir" object; only the
        // reference it is asked to write is made up.
        manager.setExtraFieldCallbacks (
            [] (juce::DynamicObject& document)
            {
                basilica::presets::PresetIrReferences references;
                references.slotA.contentHash = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
                references.slotA.displayName = "Corpus Cabinet";
                basilica::presets::writeIrReferences (document, references);
            },
            [] (const juce::var&) {});
    }
#endif

    // ---- layout descriptor --------------------------------------------------
    auto* resultObject = new juce::DynamicObject();
    {
        juce::Array<juce::var> layout;

        for (auto* parameter : parameters)
            layout.add (describe (*parameter));

        resultObject->setProperty ("layout", layout);
    }

    // ---- user presets through the old writer --------------------------------
    struct Scenario
    {
        juce::String key;
        std::vector<float> normalised;
        juce::String category;
        bool withIrReference = false;
    };

    std::vector<Scenario> scenarios;
    const auto count = parameters.size();

    {
        std::vector<float> defaults;

        for (auto* parameter : parameters)
            defaults.push_back (parameter->getDefaultValue());

        scenarios.push_back ({ "defaults", defaults, "Init" });
    }

    scenarios.push_back ({ "minimum", filled (count, 0.0f), "Bass" });
    scenarios.push_back ({ "maximum", filled (count, 1.0f), "Master" });
    scenarios.push_back ({ "midpoint", filled (count, 0.5f), "Guitar" });

    for (juce::uint32 seed : { 11u, 2027u, 31337u })
    {
        Lcg random (seed);
        std::vector<float> normalised;

        for (size_t i = 0; i < count; ++i)
            normalised.push_back (random.next());

        scenarios.push_back ({ "seeded-" + juce::String (seed), normalised, "Init" });
    }

    if (arguments.irReference)
    {
        Lcg random (7u);
        std::vector<float> normalised;

        for (size_t i = 0; i < count; ++i)
            normalised.push_back (random.next());

        scenarios.push_back ({ "ir-reference", normalised, "Cabinet", true });
    }

    juce::Array<juce::var> userResults;

    for (const auto& scenario : scenarios)
    {
        const auto presetName = "Corpus " + scenario.key;

        setAllNormalised (processor, scenario.normalised);

        if (! manager.saveUserPreset (presetName, scenario.category))
        {
            std::fprintf (stderr, "saveUserPreset failed for %s\n", presetName.toRawUTF8());
            return 4;
        }

        const auto written = valuesObject (processor);

        // Move every parameter somewhere else, so a load that did not apply a
        // value cannot look correct by accident.
        std::vector<float> perturbed;

        for (auto* parameter : parameters)
            perturbed.push_back (parameter->getValue() < 0.5f ? 0.9f : 0.1f);

        setAllNormalised (processor, perturbed);

        if (! manager.loadPreset (presetName))
        {
            std::fprintf (stderr, "loadPreset failed for %s\n", presetName.toRawUTF8());
            return 5;
        }

        auto* entry = new juce::DynamicObject();
        entry->setProperty ("scenario", scenario.key);
        entry->setProperty ("name", presetName);
        entry->setProperty ("category", scenario.category);
        entry->setProperty ("file", "user/" + juce::File::createLegalFileName (presetName) + PresetManager::presetFileExtension);
        entry->setProperty ("written", written);
        entry->setProperty ("expected", valuesObject (processor));
        userResults.add (juce::var (entry));
    }

    resultObject->setProperty ("user", userResults);

    // ---- factory / foreign files through the old importer -------------------
    juce::Array<juce::var> importResults;

    if (arguments.importDirectory != juce::File())
    {
        auto files = arguments.importDirectory.findChildFiles (juce::File::findFiles, false, "*.json");
        files.sort();

        for (auto& file : files)
        {
            setAllNormalised (processor, filled (count, 0.37f));

            juce::String errorMessage;
            const auto ok = manager.importPresetFile (file, errorMessage);

            auto* entry = new juce::DynamicObject();
            entry->setProperty ("file", file.getFileName());
            entry->setProperty ("accepted", ok);

            if (ok)
                entry->setProperty ("expected", valuesObject (processor));

            importResults.add (juce::var (entry));
        }
    }

    resultObject->setProperty ("imports", importResults);

    const auto resultFile = arguments.outDirectory.getChildFile ("result.json");

    if (! resultFile.replaceWithText (juce::JSON::toString (juce::var (resultObject), false)))
    {
        std::fprintf (stderr, "cannot write %s\n", resultFile.getFullPathName().toRawUTF8());
        return 6;
    }

    return 0;
}
