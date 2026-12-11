#include "presets/PresetManager.h"

#include "support/TestSupport.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <vector>

// Tests for the optional PresetManagerConfig hooks that Nave and Crypta added to
// the preset system: schema migration, extra document fields, the legacy
// parameter back-fill and whole-document rename. The contract these tests pin
// is that every hook is OFF by default, so a plugin that configures none of them
// gets the behaviour of the plain preset system (apotheosis and nine other
// plugins), and that each hook behaves as it did in the plugin it came from.
namespace
{
    using basilica::presets::PresetManager;
    using basilica::presets::PresetManagerConfig;
    using basilica::testing::ScopedTestDirectory;
    using basilica::testing::TestProcessor;

    constexpr const char* pluginId = "com.basilica.commontest";

    PresetManagerConfig makeConfig (const juce::File& userDir)
    {
        PresetManagerConfig config;
        config.pluginId = pluginId;
        config.pluginName = "CommonTest";
        config.manufacturerName = "Basilica Audio";
        config.pluginVersion = "0.5.0";
        config.userPresetsDirectoryOverrideForTests = userDir;
        return config;
    }

    juce::String presetJson (const juce::String& name, const juce::String& version,
                             const juce::String& parametersJson, const juce::String& extraMembers = {})
    {
        juce::String json = R"({ "format": "basilica-preset-1", "plugin": ")" + juce::String (pluginId) + R"(", "name": ")" + name
                            + R"(", "category": "Init", "parameters": )" + parametersJson;

        if (version.isNotEmpty())
            json += R"(, "pluginVersion": ")" + version + "\"";

        if (extraMembers.isNotEmpty())
            json += ", " + extraMembers;

        return json + " }";
    }

    bool importJson (PresetManager& manager, const juce::String& json)
    {
        const auto file = juce::File::createTempFile (".basilicapreset");
        REQUIRE (file.replaceWithText (json));

        juce::String errorMessage;
        const auto ok = manager.importPresetFile (file, errorMessage);
        file.deleteFile();
        return ok;
    }

    juce::var readPresetFile (const juce::File& directory, const juce::String& name)
    {
        const auto file = directory.getChildFile (juce::File::createLegalFileName (name)
                                                   + PresetManager::presetFileExtension);
        REQUIRE (file.existsAsFile());
        return juce::JSON::parse (file.loadFileAsString());
    }

    float param (TestProcessor& processor, const char* id) { return basilica::testing::getParam (processor.apvts, id); }
    void setParam (TestProcessor& processor, const char* id, float v) { basilica::testing::setParam (processor.apvts, id, v); }
}

//==============================================================================
TEST_CASE ("PresetManagerConfig: a default config has no hooks and no back-fill", "[presets][config]")
{
    const PresetManagerConfig config;

    CHECK (config.migrateFromSchemaVersion == nullptr);
    CHECK (config.captureExtraFields == nullptr);
    CHECK (config.applyExtraFields == nullptr);
    CHECK (config.legacyParameterCutoffVersion.isEmpty());
    CHECK (config.legacyParameterDefaults.empty());
    CHECK_FALSE (config.renameKeepsWholeDocument);
    CHECK (config.legacyManufacturerName.isEmpty());
}

TEST_CASE ("PresetManagerConfig: a saved preset carries exactly the seven standard keys by default", "[presets][config]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;
    PresetManager manager (processor.apvts, makeConfig (scratch.dir), {});

    REQUIRE (manager.saveUserPreset ("Plain", "Init"));

    const auto saved = readPresetFile (scratch.dir, "Plain");
    auto* obj = saved.getDynamicObject();
    REQUIRE (obj != nullptr);

    juce::StringArray keys;

    for (auto& property : obj->getProperties())
        keys.add (property.name.toString());

    keys.sort (false);

    CHECK (keys == juce::StringArray { "category", "format", "name", "parameters", "plugin", "pluginVersion", "stateVersion" });
    CHECK (static_cast<int> (obj->getProperty ("stateVersion")) == 1);
    CHECK (obj->getProperty ("format").toString() == "basilica-preset-1");
    CHECK (obj->getProperty ("plugin").toString() == pluginId);
    CHECK (obj->getProperty ("pluginVersion").toString() == "0.5.0");
}

TEST_CASE ("PresetManagerConfig: a capture hook that adds nothing leaves the file byte-identical", "[presets][config]")
{
    TestProcessor processor;
    ScopedTestDirectory plainScratch;
    ScopedTestDirectory hookedScratch;

    PresetManager plain (processor.apvts, makeConfig (plainScratch.dir), {});

    auto hookedConfig = makeConfig (hookedScratch.dir);
    hookedConfig.captureExtraFields = [] (juce::DynamicObject&) {};
    PresetManager hooked (processor.apvts, hookedConfig, {});

    setParam (processor, "gain", 3.0f);
    REQUIRE (plain.saveUserPreset ("Same", "Init"));
    REQUIRE (hooked.saveUserPreset ("Same", "Init"));

    const auto fileName = juce::String ("Same") + PresetManager::presetFileExtension;
    CHECK (plainScratch.dir.getChildFile (fileName).loadFileAsString()
           == hookedScratch.dir.getChildFile (fileName).loadFileAsString());
}

//==============================================================================
TEST_CASE ("PresetManagerConfig: extra fields are written on save and handed back on every load", "[presets][config][hooks]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;

    std::vector<juce::String> seenNames;
    std::vector<bool> seenHadExtra;
    std::vector<float> gainSeenByHook;

    auto config = makeConfig (scratch.dir);
    config.captureExtraFields = [] (juce::DynamicObject& document)
    {
        auto* ir = new juce::DynamicObject();
        ir->setProperty ("sha256", "abc");
        document.setProperty ("ir", juce::var (ir));
    };
    PresetManager manager (processor.apvts, config, {});

    // Installed through the setter, as a plugin does once its processor exists.
    manager.setExtraFieldCallbacks (config.captureExtraFields,
                                    [&] (const juce::var& document)
                                    {
                                        seenNames.push_back (document.getProperty ("name", {}).toString());
                                        seenHadExtra.push_back (document.hasProperty ("ir"));
                                        gainSeenByHook.push_back (param (processor, "gain"));
                                    });

    setParam (processor, "gain", 7.0f);
    REQUIRE (manager.saveUserPreset ("With Ir", "Init"));

    const auto saved = readPresetFile (scratch.dir, "With Ir");
    CHECK (saved.getProperty ("ir", {}).getProperty ("sha256", {}).toString() == "abc");

    // A document with no extra fields still reaches the hook.
    REQUIRE (importJson (manager, presetJson ("No Extras", "0.5.0", R"({ "gain": 2.0 })")));
    REQUIRE (manager.loadPreset ("With Ir"));

    REQUIRE (seenNames.size() == 2);
    CHECK (seenNames[0] == "No Extras");
    CHECK_FALSE (seenHadExtra[0]);
    CHECK (seenNames[1] == "With Ir");
    CHECK (seenHadExtra[1]);

    // The hook runs after the parameter values were applied.
    CHECK (gainSeenByHook[0] == Catch::Approx (2.0f).margin (1.0e-3));
    CHECK (gainSeenByHook[1] == Catch::Approx (7.0f).margin (1.0e-3));
}

TEST_CASE ("PresetManagerConfig: the schema migration hook sees the declared version, or 1 when absent", "[presets][config][hooks]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;
    PresetManager manager (processor.apvts, makeConfig (scratch.dir), {});

    std::vector<int> versions;
    std::vector<float> modeSeenByHook;

    manager.setSchemaMigrationCallback (2, [&] (int declaredVersion)
                                        {
                                            versions.push_back (declaredVersion);
                                            modeSeenByHook.push_back (param (processor, "mode"));
                                        });

    REQUIRE (importJson (manager, presetJson ("Old", "0.1.0", R"({ "mode": 2 })")));
    REQUIRE (importJson (manager, presetJson ("New", "0.5.0", R"({ "mode": 0 })", R"("stateVersion": 3)")));

    REQUIRE (versions.size() == 2);
    CHECK (versions[0] == 1);
    CHECK (versions[1] == 3);

    // Called after the values were applied, so a migration can adjust them.
    CHECK (modeSeenByHook[0] == Catch::Approx (2.0f));
    CHECK (modeSeenByHook[1] == Catch::Approx (0.0f));
}

TEST_CASE ("PresetManagerConfig: hooks installed through the config struct behave like the setters", "[presets][config][hooks]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;

    int migrationCalls = 0;
    int applyCalls = 0;

    auto config = makeConfig (scratch.dir);
    config.stateVersion = 2;
    config.migrateFromSchemaVersion = [&] (int) { ++migrationCalls; };
    config.applyExtraFields = [&] (const juce::var&) { ++applyCalls; };
    PresetManager manager (processor.apvts, config, {});

    REQUIRE (importJson (manager, presetJson ("One", "0.5.0", "{}")));

    CHECK (migrationCalls == 1);
    CHECK (applyCalls == 1);
}

TEST_CASE ("PresetManagerConfig: a preset this build saved is not migrated as an old one", "[presets][config][hooks]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;
    PresetManager manager (processor.apvts, makeConfig (scratch.dir), {});

    // The shape of Nave's migration: old presets get "mode" reset.
    manager.setSchemaMigrationCallback (2, [&] (int declaredVersion)
                                           {
                                               if (declaredVersion < 2)
                                                   setParam (processor, "mode", 0.0f);
                                           });

    setParam (processor, "mode", 2.0f);
    REQUIRE (manager.saveUserPreset ("Mine", "Init"));
    CHECK (static_cast<int> (readPresetFile (scratch.dir, "Mine").getProperty ("stateVersion", {})) == 2);

    setParam (processor, "mode", 1.0f);
    REQUIRE (manager.loadPreset ("Mine"));
    CHECK (param (processor, "mode") == Catch::Approx (2.0f));
}

TEST_CASE ("PresetManagerConfig: renaming a preset without a stateVersion does not add one", "[presets][config][rename]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;
    auto config = makeConfig (scratch.dir);
    config.stateVersion = 2;
    PresetManager manager (processor.apvts, config, {});

    REQUIRE (scratch.dir.getChildFile ("Before" + juce::String (PresetManager::presetFileExtension))
                 .replaceWithText (presetJson ("Before", "0.1.0", R"({ "mode": 2 })")));
    REQUIRE (manager.renameUserPreset ("Before", "After"));

    CHECK_FALSE (readPresetFile (scratch.dir, "After").hasProperty ("stateVersion"));
}

//==============================================================================
// Crypta's T20 cases, generalised: parameter "mode" defaults to 1 ("Low") and
// stands in for an engine selector whose OLD behaviour is index 0.
TEST_CASE ("PresetManagerConfig: the legacy back-fill pins old behaviour for presets older than the cutoff", "[presets][config][legacy]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;

    auto config = makeConfig (scratch.dir);
    config.legacyParameterCutoffVersion = "0.3.0";
    config.legacyParameterDefaults = { { "mode", 0.0f } };
    PresetManager manager (processor.apvts, config, {});

    SECTION ("a v0.2.0 preset that cannot name the parameter gets the legacy value")
    {
        REQUIRE (importJson (manager, presetJson ("Tuned", "0.2.0", R"({ "gain": 4.5 })")));
        CHECK (param (processor, "mode") == Catch::Approx (0.0f));
        CHECK (param (processor, "gain") == Catch::Approx (4.5f).margin (1.0e-3));
    }

    SECTION ("a preset with no pluginVersion at all counts as older than anything")
    {
        REQUIRE (importJson (manager, presetJson ("Ancient", "", R"({ "gain": 1.0 })")));
        CHECK (param (processor, "mode") == Catch::Approx (0.0f));
    }

    SECTION ("a pre-release suffix compares as the release itself")
    {
        REQUIRE (importJson (manager, presetJson ("Rc", "0.3.0-rc1", "{}")));
        CHECK (param (processor, "mode") == Catch::Approx (1.0f)); // 0.3.0 is not older than 0.3.0
    }

    SECTION ("a shorter version string is padded with zeros")
    {
        REQUIRE (importJson (manager, presetJson ("Short", "0.3", "{}")));
        CHECK (param (processor, "mode") == Catch::Approx (1.0f));

        REQUIRE (importJson (manager, presetJson ("Shorter", "0.2", "{}")));
        CHECK (param (processor, "mode") == Catch::Approx (0.0f));
    }

    SECTION ("an explicit value in an old preset is taken at its word")
    {
        REQUIRE (importJson (manager, presetJson ("Explicit", "0.2.0", R"({ "mode": 2 })")));
        CHECK (param (processor, "mode") == Catch::Approx (2.0f));
    }

    SECTION ("a preset from the cutoff onwards that omits the key keeps the layout default")
    {
        REQUIRE (importJson (manager, presetJson ("Current", "0.3.0", R"({ "gain": 2.0 })")));
        CHECK (param (processor, "mode") == Catch::Approx (1.0f));

        REQUIRE (importJson (manager, presetJson ("Newer", "1.0.0", "{}")));
        CHECK (param (processor, "mode") == Catch::Approx (1.0f));
    }

    SECTION ("an unknown parameter id in the table is ignored")
    {
        auto bad = makeConfig (scratch.dir);
        bad.legacyParameterCutoffVersion = "0.3.0";
        bad.legacyParameterDefaults = { { "doesNotExist", 1.0f }, { "mode", 0.0f } };
        PresetManager other (processor.apvts, bad, {});

        REQUIRE (importJson (other, presetJson ("Old", "0.1.0", "{}")));
        CHECK (param (processor, "mode") == Catch::Approx (0.0f));
    }
}

TEST_CASE ("PresetManagerConfig: the legacy back-fill is off unless both cutoff and table are set", "[presets][config][legacy]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;

    SECTION ("table without cutoff")
    {
        auto config = makeConfig (scratch.dir);
        config.legacyParameterDefaults = { { "mode", 0.0f } };
        PresetManager manager (processor.apvts, config, {});

        REQUIRE (importJson (manager, presetJson ("Old", "0.1.0", "{}")));
        CHECK (param (processor, "mode") == Catch::Approx (1.0f));
    }

    SECTION ("cutoff without table")
    {
        auto config = makeConfig (scratch.dir);
        config.legacyParameterCutoffVersion = "0.3.0";
        PresetManager manager (processor.apvts, config, {});

        REQUIRE (importJson (manager, presetJson ("Old", "0.1.0", "{}")));
        CHECK (param (processor, "mode") == Catch::Approx (1.0f));
    }
}

//==============================================================================
namespace
{
    // Writes a user preset the way an older, newer or hand-edited build might
    // have left it: with a different pluginVersion and a key this build does not
    // know. Returns the document as stored on disk.
    void writeForeignUserPreset (const juce::File& directory, const juce::String& name)
    {
        directory.createDirectory();

        const auto json = presetJson (name, "0.1.0-old", R"({ "gain": 5.0, "release": 200.0 })",
                                      R"("future": { "nested": [1, 2, 3] }, "stateVersion": 2)");

        REQUIRE (directory.getChildFile (juce::File::createLegalFileName (name) + PresetManager::presetFileExtension)
                     .replaceWithText (json));
    }
}

TEST_CASE ("PresetManagerConfig: by default a rename rebuilds the document and drops unknown keys", "[presets][config][rename]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;
    PresetManager manager (processor.apvts, makeConfig (scratch.dir), {});

    writeForeignUserPreset (scratch.dir, "Before");
    setParam (processor, "gain", -6.0f); // live value must not leak into the renamed file

    REQUIRE (manager.renameUserPreset ("Before", "After"));

    const auto renamed = readPresetFile (scratch.dir, "After");
    CHECK (renamed.getProperty ("name", {}).toString() == "After");
    CHECK (renamed.getProperty ("pluginVersion", {}).toString() == "0.5.0"); // re-stamped by this build
    CHECK_FALSE (renamed.hasProperty ("future"));
    CHECK (static_cast<int> (renamed.getProperty ("stateVersion", {})) == 2); // describes the values
    CHECK (static_cast<double> (renamed.getProperty ("parameters", {}).getProperty ("gain", {})) == Catch::Approx (5.0));
    CHECK_FALSE (scratch.dir.getChildFile ("Before" + juce::String (PresetManager::presetFileExtension)).existsAsFile());
}

TEST_CASE ("PresetManagerConfig: with renameKeepsWholeDocument a rename changes only the name", "[presets][config][rename]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;

    auto config = makeConfig (scratch.dir);
    config.renameKeepsWholeDocument = true;
    PresetManager manager (processor.apvts, config, {});

    writeForeignUserPreset (scratch.dir, "Before");
    setParam (processor, "gain", -6.0f);

    REQUIRE (manager.renameUserPreset ("Before", "After"));

    const auto renamed = readPresetFile (scratch.dir, "After");
    CHECK (renamed.getProperty ("name", {}).toString() == "After");
    CHECK (renamed.getProperty ("pluginVersion", {}).toString() == "0.1.0-old"); // untouched
    CHECK (renamed.hasProperty ("future"));
    CHECK (static_cast<int> (renamed.getProperty ("stateVersion", {})) == 2);
    CHECK (static_cast<double> (renamed.getProperty ("parameters", {}).getProperty ("gain", {})) == Catch::Approx (5.0));
    CHECK (static_cast<double> (renamed.getProperty ("parameters", {}).getProperty ("release", {})) == Catch::Approx (200.0));
}

TEST_CASE ("PresetManagerConfig: rename updates the current preset name and refuses a missing source", "[presets][config][rename]")
{
    TestProcessor processor;
    ScopedTestDirectory scratch;

    for (const bool wholeDocument : { false, true })
    {
        auto config = makeConfig (scratch.dir);
        config.renameKeepsWholeDocument = wholeDocument;
        PresetManager manager (processor.apvts, config, {});

        CAPTURE (wholeDocument);
        REQUIRE (manager.saveUserPreset ("Current", "Init"));
        REQUIRE (manager.renameUserPreset ("Current", "Renamed"));
        CHECK (manager.getCurrentPresetName() == "Renamed");
        CHECK_FALSE (manager.renameUserPreset ("Does Not Exist", "Whatever"));
        REQUIRE (manager.deleteUserPreset ("Renamed"));
    }
}
