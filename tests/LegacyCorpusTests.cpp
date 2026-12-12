#include "presets/PresetManager.h"

#include "support/TestSupport.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <string>

// Backward-compatibility test against the golden corpus in
// tests/data/legacy-presets (see its README.md and manifest.json).
//
// The corpus holds preset files that released Basilica Audio plugins wrote or
// shipped, and for each file the plain parameter values the RELEASING code
// applied when it loaded the file (recorded by compiling that release's own
// PresetManager, tools/legacy-preset-writer). This test loads every file with
// the shared PresetManager, configured the way the releasing plugin configured
// its own, into a processor that has the releasing plugin's parameter layout,
// and asserts it ends up with the same values.
//
// What this proves: the shared parser/validator accepts every file a released
// plugin produced, and the shared apply path (reset, back-fill, apply, migrate)
// yields the same parameter map as the code that was shipped. What it does not
// prove: that a plugin's CURRENT layout still maps those ids to the same
// ranges. That assertion needs the real layout and lives in each plugin's
// migration lane.
namespace
{
    using basilica::presets::PresetManager;
    using basilica::presets::PresetManagerConfig;
    using basilica::testing::ScopedTestDirectory;
    using basilica::testing::TestProcessor;

    juce::File corpusDirectory()
    {
        return basilica::testing::testDataDirectory().getChildFile ("legacy-presets");
    }

    juce::var loadManifest()
    {
        const auto manifestFile = corpusDirectory().getChildFile ("manifest.json");
        REQUIRE (manifestFile.existsAsFile());

        const auto manifest = juce::JSON::parse (manifestFile.loadFileAsString());
        REQUIRE (manifest.isObject());
        return manifest;
    }

    // Rebuilds a layout from the manifest's descriptor. Choice, bool and int
    // parameters come back as the same JUCE parameter type; floats are rebuilt
    // from their range, skew, base-10 logarithmic or power-taper mapping and interval.
    TestProcessor::Layout makeLayout (const juce::var& parameters)
    {
        TestProcessor::Layout layout;

        for (const auto& entry : *parameters.getArray())
        {
            const auto id = entry["id"].toString();
            const auto name = entry["name"].toString();
            const auto kind = entry["kind"].toString();

            if (kind == "choice")
            {
                juce::StringArray choices;

                for (const auto& choice : *entry["choices"].getArray())
                    choices.add (choice.toString());

                layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, choices,
                                                                          static_cast<int> (entry["default"])));
                continue;
            }

            if (kind == "bool")
            {
                layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name,
                                                                        static_cast<bool> (entry["default"])));
                continue;
            }

            if (kind == "int")
            {
                layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { id, 1 }, name,
                                                                       static_cast<int> (entry["min"]),
                                                                       static_cast<int> (entry["max"]),
                                                                       static_cast<int> (entry["default"])));
                continue;
            }

            REQUIRE (kind == "float");

            const auto start = static_cast<float> (static_cast<double> (entry["min"]));
            const auto end = static_cast<float> (static_cast<double> (entry["max"]));
            const auto interval = static_cast<float> (static_cast<double> (entry["interval"]));
            const auto defaultValue = static_cast<float> (static_cast<double> (entry["default"]));
            const auto mapping = entry["mapping"].toString();

            juce::NormalisableRange<float> range;

            if (mapping == "log10")
            {
                range = juce::NormalisableRange<float> (
                    start, end,
                    [] (float s, float e, float normalised) { return juce::mapToLog10 (normalised, s, e); },
                    [] (float s, float e, float value) { return juce::mapFromLog10 (value, s, e); });
                range.interval = interval;
            }
            else if (mapping == "power")
            {
                const auto exponent = static_cast<float> (static_cast<double> (entry["exponent"]));
                range = juce::NormalisableRange<float> (
                    start, end,
                    [exponent] (float s, float e, float normalised) { return s + (e - s) * std::pow (normalised, exponent); },
                    [exponent] (float s, float e, float value)
                    {
                        const auto span = e - s;
                        const auto proportion = span > 0.0f ? juce::jlimit (0.0f, 1.0f, (value - s) / span) : 0.0f;
                        return std::pow (proportion, 1.0f / exponent);
                    });
                range.interval = interval;
            }
            else
            {
                REQUIRE (mapping == "skew");
                range = juce::NormalisableRange<float> (start, end, interval,
                                                        static_cast<float> (static_cast<double> (entry["skew"])));
            }

            layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, defaultValue));
        }

        return layout;
    }

    juce::String sha256Of (const juce::File& file)
    {
        juce::MemoryBlock data;
        REQUIRE (file.loadFileAsData (data));
        return juce::SHA256 (data).toHexString();
    }

    // The values the shared code applied have to match the recorded ones to
    // within float rounding of the plain value (the log-mapped parameters go
    // through std::pow, which may differ in the last bit between platforms).
    bool nearlyEqual (double a, double b)
    {
        return std::abs (a - b) <= 1.0e-5 * std::max (1.0, std::max (std::abs (a), std::abs (b)));
    }
}

TEST_CASE ("legacy corpus: manifest and files on disk agree", "[presets][corpus]")
{
    const auto manifest = loadManifest();
    REQUIRE (static_cast<int> (manifest["schema"]) == 1);

    const auto* files = manifest["files"].getArray();
    REQUIRE (files != nullptr);
    REQUIRE (files->size() > 0);

    std::set<std::string> listed;
    std::set<std::string> factoryBlobs;

    for (const auto& entry : *files)
    {
        const auto path = entry["path"].toString();
        CAPTURE (path);

        REQUIRE (listed.insert (path.toStdString()).second); // no duplicate paths

        const auto file = corpusDirectory().getChildFile (path);
        REQUIRE (file.existsAsFile());

        CHECK (sha256Of (file) == entry["sha256"].toString());

        // Every entry must say where it came from.
        CHECK (entry["provenance"].toString().isNotEmpty());
        CHECK (entry["repo"].toString().isNotEmpty());
        CHECK (entry["blob"].toString().length() == 40);
        CHECK ((*entry["tags"].getArray()).size() > 0);

        const auto kind = entry["kind"].toString();
        REQUIRE ((kind == "factory" || kind == "user"));

        if (kind == "factory")
        {
            CHECK (entry["source"]["blob"].toString() == entry["blob"].toString());
            CHECK (entry["source"]["tag"].toString().isNotEmpty());

            // Factory files are deduplicated by content: one entry per blob.
            CHECK (factoryBlobs.insert ((entry["repo"].toString() + "/" + entry["blob"].toString()).toStdString()).second);
        }
        else
        {
            CHECK (entry["generator"]["writerBlob"].toString().length() == 40);
            CHECK (entry["generator"]["buildTag"].toString().isNotEmpty());
        }

        CHECK (manifest["layouts"].hasProperty (juce::Identifier (entry["layout"].toString())));
    }

    // Nothing in the corpus directory is unlisted.
    for (const auto& onDisk : corpusDirectory().findChildFiles (juce::File::findFiles, true, "*"))
    {
        const auto relative = onDisk.getRelativePathFrom (corpusDirectory()).replaceCharacter ('\\', '/');

        if (relative == "manifest.json" || relative == "README.md")
            continue;

        CAPTURE (relative);
        CHECK (listed.count (relative.toStdString()) == 1);
    }
}

TEST_CASE ("legacy corpus: every plugin is covered by factory and user files", "[presets][corpus]")
{
    const auto manifest = loadManifest();

    std::map<std::string, std::pair<int, int>> perRepo; // factory, user

    for (const auto& entry : *manifest["files"].getArray())
    {
        auto& counts = perRepo[entry["repo"].toString().toStdString()];
        (entry["kind"].toString() == "factory" ? counts.first : counts.second)++;
    }

    for (const auto* repo : { "apotheosis", "aureate", "crypta", "firmament", "lancet", "miserere", "nave",
                              "overture", "requiem", "seraph", "silentium", "tenebrae", "triptych" })
    {
        CAPTURE (repo);
        REQUIRE (perRepo.count (repo) == 1);
        CHECK (perRepo[repo].first > 0);
        CHECK (perRepo[repo].second > 0);
    }

    // Every historical writer variant is represented: the corpus has user
    // files written by each distinct PresetManager.cpp blob it was built from.
    std::set<std::string> writerBlobs;

    for (const auto& entry : *manifest["files"].getArray())
        if (entry["kind"].toString() == "user")
            writerBlobs.insert (entry["generator"]["writerBlob"].toString().toStdString());

    CHECK (writerBlobs.size() >= 6);
}

TEST_CASE ("legacy corpus: the shared PresetManager applies the values the releasing code applied", "[presets][corpus]")
{
    const auto manifest = loadManifest();
    const auto layouts = manifest["layouts"];

    int checkedFiles = 0;

    for (const auto& entry : *manifest["files"].getArray())
    {
        const auto path = entry["path"].toString();
        const auto layoutKey = entry["layout"].toString();
        const auto layoutInfo = layouts[juce::Identifier (layoutKey)];
        REQUIRE (layoutInfo.isObject());

        CAPTURE (path, layoutKey);

        TestProcessor processor (makeLayout (layoutInfo["parameters"]));
        ScopedTestDirectory scratch;

        PresetManagerConfig config;
        config.pluginId = layoutInfo["pluginId"].toString();
        config.pluginName = "CorpusTest";
        config.manufacturerName = "Basilica Audio";
        config.pluginVersion = "corpus";
        config.userPresetsDirectoryOverrideForTests = scratch.dir;

        // Configure the shared class the way the releasing plugin configured
        // its own copy (recorded as "oldCodeConfig" in the manifest).
        const auto oldCodeConfig = layoutInfo["oldCodeConfig"];

        if (oldCodeConfig.hasProperty ("legacyParameterCutoffVersion"))
        {
            config.legacyParameterCutoffVersion = oldCodeConfig["legacyParameterCutoffVersion"].toString();

            for (const auto& property : oldCodeConfig["legacyParameterDefaults"].getDynamicObject()->getProperties())
                config.legacyParameterDefaults.push_back ({ property.name.toString(),
                                                            static_cast<float> (static_cast<double> (property.value)) });
        }

        PresetManager manager (processor.apvts, config, {});

        if (oldCodeConfig.hasProperty ("schemaMigration"))
        {
            // Nave: a preset declaring a schema older than 2 pins alignMode to
            // its first choice.
            manager.setSchemaMigrationCallback (2, [&processor] (int declaredVersion)
            {
                if (declaredVersion >= 2)
                    return;

                if (auto* parameter = processor.apvts.getParameter ("alignMode"))
                    parameter->setValueNotifyingHost (parameter->convertTo0to1 (0.0f));
            });
        }

        // Start from a state no preset produces, so a value the load did not
        // touch cannot pass by coincidence.
        for (auto* parameter : processor.getParameters())
            parameter->setValueNotifyingHost (0.37f);

        // The file is imported with its original bytes, from the corpus.
        const auto file = corpusDirectory().getChildFile (path);
        juce::String errorMessage;
        const auto accepted = manager.importPresetFile (file, errorMessage);

        INFO ("error: " << errorMessage);
        REQUIRE (accepted == static_cast<bool> (entry["accepted"]));

        if (! accepted)
            continue;

        // Plugin id and format tag are what the validator keys on.
        const auto document = juce::JSON::parse (file.loadFileAsString());
        CHECK (document["format"].toString() == PresetManager::presetFormatTag);
        CHECK (document["plugin"].toString() == config.pluginId);

        const auto* expected = entry["expected"].getDynamicObject();
        REQUIRE (expected != nullptr);
        REQUIRE (static_cast<size_t> (expected->getProperties().size()) == static_cast<size_t> (processor.getParameters().size()));

        for (const auto& property : expected->getProperties())
        {
            const auto id = property.name.toString();
            CAPTURE (id);

            auto* parameter = processor.apvts.getParameter (id);
            REQUIRE (parameter != nullptr);

            const auto applied = static_cast<double> (parameter->convertFrom0to1 (parameter->getValue()));
            const auto recorded = static_cast<double> (property.value);

            INFO ("applied " << applied << ", releasing code applied " << recorded);
            CHECK (nearlyEqual (applied, recorded));
        }

        if (entry["kind"].toString() == "user")
        {
            // A file the old writer produced loads back to what it wrote, with
            // one exception the released code really has: Nave never writes
            // "stateVersion", so its schema migration treats Nave's own saved
            // presets as old ones and resets alignMode to the first choice.
            const auto* written = entry["writtenValues"].getDynamicObject();
            REQUIRE (written != nullptr);

            const auto migratesAlignMode = oldCodeConfig.hasProperty ("schemaMigration")
                                           && ! document.hasProperty ("stateVersion");

            for (const auto& property : written->getProperties())
            {
                CAPTURE (property.name.toString());
                const auto reset = migratesAlignMode && property.name.toString() == "alignMode";

                CHECK (nearlyEqual (static_cast<double> (expected->getProperty (property.name)),
                                    reset ? 0.0 : static_cast<double> (property.value)));
            }
        }

        ++checkedFiles;
    }

    CHECK (checkedFiles == manifest["files"].getArray()->size());
}

TEST_CASE ("legacy corpus: a user file also loads by name through the user preset folder", "[presets][corpus]")
{
    // The same files, but reached the way the plugin reaches its own: copied
    // into the user preset directory and loaded with loadPreset(name).
    const auto manifest = loadManifest();
    const auto layouts = manifest["layouts"];

    int loaded = 0;

    for (const auto& entry : *manifest["files"].getArray())
    {
        if (entry["kind"].toString() != "user" || entry["generator"]["scenario"].toString() != "seeded-2027")
            continue;

        const auto layoutInfo = layouts[juce::Identifier (entry["layout"].toString())];
        CAPTURE (entry["path"].toString());

        TestProcessor processor (makeLayout (layoutInfo["parameters"]));
        ScopedTestDirectory scratch;

        PresetManagerConfig config;
        config.pluginId = layoutInfo["pluginId"].toString();
        config.pluginName = "CorpusTest";
        config.manufacturerName = "Basilica Audio";
        config.userPresetsDirectoryOverrideForTests = scratch.dir;

        // No back-fill or migration here: this case is about discovery, so the
        // values are only checked for files whose releasing code had neither.
        if (layoutInfo["oldCodeConfig"].getDynamicObject()->getProperties().size() > 0)
            continue;

        PresetManager manager (processor.apvts, config, {});

        const auto source = corpusDirectory().getChildFile (entry["path"].toString());
        const auto presetName = entry["generator"]["presetName"].toString();
        REQUIRE (source.copyFileTo (scratch.dir.getChildFile (juce::File::createLegalFileName (presetName)
                                                              + PresetManager::presetFileExtension)));

        const auto all = manager.getAllPresets();
        REQUIRE (all.size() == 1);
        CHECK (all.front().name == presetName);
        CHECK_FALSE (all.front().isFactory);

        REQUIRE (manager.loadPreset (presetName));
        CHECK_FALSE (manager.isCurrentPresetFactory());

        for (const auto& property : entry["expected"].getDynamicObject()->getProperties())
        {
            auto* parameter = processor.apvts.getParameter (property.name.toString());
            REQUIRE (parameter != nullptr);
            CHECK (nearlyEqual (static_cast<double> (parameter->convertFrom0to1 (parameter->getValue())),
                                static_cast<double> (property.value)));
        }

        ++loaded;
    }

    CHECK (loaded > 0);
}
