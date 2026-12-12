#include "presets/Localisation.h"

#include "support/TestSupport.h"

#include <catch2/catch_test_macros.hpp>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <regex>
#include <string>
#include <utility>
#include <vector>

// M2 i18n frame tests (.scaffold/specs/preset-system-m2.md's "I18N" section):
// "the de mapping parses; every TRANS key present in de.txt (script or test
// iterates keys); parameter names verifiably NOT in the mapping."
//
// Ported from the plugin repos' tests/LocalisationTests.cpp. The German
// mapping the plugins embed (resources/i18n/de.txt) is a per-plugin file; the
// copy under tests/data/i18n/de.txt is the frame-string base that eleven of the
// thirteen plugins ship byte-for-byte (Nave and Crypta append their IR-notice
// strings to it). Unlike the plugin copies of this file, which mirror the
// TRANS() calls of PresetBar.cpp by hand, this one also scans the shared
// sources for TRANS() calls, so a new frame string without a translation
// fails here.
namespace
{
    juce::String loadGermanMapping()
    {
        const auto file = basilica::testing::testDataDirectory().getChildFile ("i18n").getChildFile ("de.txt");
        REQUIRE (file.existsAsFile());
        return file.loadFileAsString();
    }

    // Every TRANS()'d frame string PresetBar.cpp and PresetManager.cpp call,
    // paired with the exact expected German translation. Asserting the exact
    // expected value (rather than merely "differs from the English key") is
    // deliberate: "Init" = "Init" is a legitimate, correctly-mapped entry (a
    // loanword, identical in both languages) that a weaker "must differ"
    // check would wrongly flag as missing.
    const std::vector<std::pair<juce::String, juce::String>>& expectedFrameTranslations()
    {
        // juce::CharPointer_UTF8 wraps each raw string literal explicitly so
        // the non-ASCII (umlaut) translations below are interpreted as UTF-8
        // regardless of platform-default char* assumptions, matching how de.txt
        // itself is decoded (juce::String::fromUTF8 in Localisation.cpp).
        static const std::vector<std::pair<juce::String, juce::String>> pairs {
            { "Init", "Init" },
            { "Factory", juce::String (juce::CharPointer_UTF8 ("Werksvoreinstellungen")) },
            { "User", "Eigene" },
            { "Set current as default", juce::String (juce::CharPointer_UTF8 ("Aktuelle als Standard festlegen")) },
            { "Save", "Speichern" },
            { "Save As...", juce::String (juce::CharPointer_UTF8 ("Speichern unter...")) },
            { "Delete", juce::String (juce::CharPointer_UTF8 ("L\xc3\xb6schen")) },
            { "Import...", juce::String (juce::CharPointer_UTF8 ("Importieren...")) },
            { "Export...", juce::String (juce::CharPointer_UTF8 ("Exportieren...")) },
            { "Enter a name for the new preset:",
              juce::String (juce::CharPointer_UTF8 ("Namen f\xc3\xbcr die neue Voreinstellung eingeben:")) },
            { "Preset name", juce::String (juce::CharPointer_UTF8 ("Name der Voreinstellung")) },
            { "Cancel", juce::String (juce::CharPointer_UTF8 ("Abbrechen")) },
            { "Import a preset or preset bank...",
              juce::String (juce::CharPointer_UTF8 ("Voreinstellung oder Voreinstellungs-Sammlung importieren...")) },
            { "Import failed", juce::String (juce::CharPointer_UTF8 ("Import fehlgeschlagen")) },
            { "Export preset...", juce::String (juce::CharPointer_UTF8 ("Voreinstellung exportieren...")) },
            { "This file is not a valid preset.",
              juce::String (juce::CharPointer_UTF8 ("Diese Datei ist keine g\xc3\xbcltige Voreinstellung.")) },
            { "This preset was saved by an incompatible version of the preset format.",
              juce::String (juce::CharPointer_UTF8 (
                  "Diese Voreinstellung wurde mit einer inkompatiblen Version des Voreinstellungsformats gespeichert.")) },
            { "This preset file belongs to a different plugin.",
              juce::String (juce::CharPointer_UTF8 ("Diese Voreinstellungsdatei geh\xc3\xb6rt zu einem anderen Plugin.")) },
        };
        return pairs;
    }

    // Core/DSP terminology - parameter names, units, technical terms - that
    // must NEVER appear as translated keys in the German mapping (the binding
    // spec: "NEVER translate core/DSP terminology... parameter names, units and
    // technical terms... stay English everywhere").
    const juce::StringArray& parameterNamesThatMustStayEnglish()
    {
        static const juce::StringArray names {
            "Input Gain", "Ceiling", "Release", "Lookahead", "Release Curve", "Dither", "Clip Mix",
            "Attack", "Auto Release", "Stereo Link", "Dither Shape", "Gain", "Mode", "Link", "Steps",
        };
        return names;
    }

    std::vector<std::string> transKeysIn (const juce::File& sourceFile)
    {
        REQUIRE (sourceFile.existsAsFile());

        const auto text = sourceFile.loadFileAsString().toStdString();
        const std::regex transCall (R"re(TRANS\s*\(\s*"([^"\\]*)"\s*\))re");

        std::vector<std::string> keys;

        for (std::sregex_iterator it (text.begin(), text.end(), transCall), end; it != end; ++it)
            keys.push_back ((*it)[1].str());

        return keys;
    }
}

TEST_CASE ("i18n: tests/data/i18n/de.txt parses as valid LocalisedStrings mapping data", "[i18n][localisation]")
{
    const auto text = loadGermanMapping();
    CHECK (text.isNotEmpty());

    // Constructing a LocalisedStrings from the file contents must not throw and
    // must yield a usable mapping (translate() on a known key returns a
    // different, non-empty string).
    juce::LocalisedStrings mapping (text, true);

    CHECK (mapping.translate ("Save").isNotEmpty());
    CHECK (mapping.translate ("Save") != juce::String ("Save"));
}

TEST_CASE ("i18n: every PresetBar frame string TRANS() calls resolves to its exact expected German translation",
           "[i18n][localisation]")
{
    juce::LocalisedStrings mapping (loadGermanMapping(), true);

    for (const auto& [key, expectedTranslation] : expectedFrameTranslations())
    {
        CAPTURE (key, expectedTranslation);
        CHECK (mapping.translate (key) == expectedTranslation);
    }
}

TEST_CASE ("i18n: every TRANS() call in the shared preset sources has a German translation", "[i18n][localisation]")
{
    juce::LocalisedStrings mapping (loadGermanMapping(), true);

    const auto sourceDirectory = juce::File (juce::String::fromUTF8 (BASILICA_COMMON_TESTS_DIR))
                                     .getParentDirectory().getChildFile ("src").getChildFile ("presets");

    std::vector<std::string> keys;

    for (const auto* fileName : { "PresetBar.cpp", "PresetManager.cpp" })
    {
        const auto found = transKeysIn (sourceDirectory.getChildFile (fileName));
        keys.insert (keys.end(), found.begin(), found.end());
    }

    // The scan must actually find the calls it is meant to guard.
    REQUIRE (keys.size() >= expectedFrameTranslations().size() - 1);

    for (const auto& key : keys)
    {
        const auto juceKey = juce::String::fromUTF8 (key.c_str());
        CAPTURE (juceKey);

        // "Init" maps to itself, so an exact-expected lookup is the only
        // reliable presence check - compare against the expectation table.
        const auto expected = std::find_if (expectedFrameTranslations().begin(), expectedFrameTranslations().end(),
                                            [&juceKey] (const auto& pair) { return pair.first == juceKey; });

        REQUIRE (expected != expectedFrameTranslations().end());
        CHECK (mapping.translate (juceKey) == expected->second);
    }
}

TEST_CASE ("i18n: parameter/DSP terminology is verifiably NOT present in the German mapping", "[i18n][localisation]")
{
    juce::LocalisedStrings mapping (loadGermanMapping(), true);

    for (const auto& name : parameterNamesThatMustStayEnglish())
    {
        CAPTURE (name);

        // Absent from the mapping => translate() returns the input unchanged
        // (JUCE's documented fallback behaviour for an unmapped key with no
        // further fallback language installed).
        CHECK (mapping.translate (name) == name);
    }
}

TEST_CASE ("i18n: installLocalisation() installs German only for a German system language and clears otherwise",
           "[i18n][localisation]")
{
    const auto file = basilica::testing::testDataDirectory().getChildFile ("i18n").getChildFile ("de.txt");
    juce::MemoryBlock data;
    REQUIRE (file.loadFileAsData (data));

    // No data: always clears, whatever the system language is.
    basilica::presets::installLocalisation (nullptr, 0);
    CHECK (juce::LocalisedStrings::getCurrentMappings() == nullptr);
    CHECK (juce::translate ("Save") == juce::String ("Save"));

    basilica::presets::installLocalisation (static_cast<const char*> (data.getData()), static_cast<int> (data.getSize()));

    if (juce::SystemStats::getUserLanguage().startsWithIgnoreCase ("de"))
    {
        CHECK (juce::LocalisedStrings::getCurrentMappings() != nullptr);
        CHECK (juce::translate ("Save") == juce::String ("Speichern"));
    }
    else
    {
        CHECK (juce::LocalisedStrings::getCurrentMappings() == nullptr);
        CHECK (juce::translate ("Save") == juce::String ("Save"));
    }

    // Idempotent: a second call reinstalls the same mappings.
    basilica::presets::installLocalisation (static_cast<const char*> (data.getData()), static_cast<int> (data.getSize()));
    basilica::presets::installLocalisation (nullptr, 0);
    CHECK (juce::LocalisedStrings::getCurrentMappings() == nullptr);
}
