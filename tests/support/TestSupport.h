#pragma once

#include "TestProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <juce_core/juce_core.h>

#include <string>

namespace basilica::testing
{
    // A fresh, isolated scratch directory per test case, so no test reads or
    // writes the real per-user preset folder of whoever runs the suite - see
    // PresetManagerConfig::userPresetsDirectoryOverrideForTests. Deleted on
    // destruction.
    struct ScopedTestDirectory
    {
        ScopedTestDirectory()
            : dir (juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("BasilicaCommonTests")
                       .getChildFile (juce::String (juce::Time::getHighResolutionTicks())
                                       + "_" + juce::String (juce::Random::getSystemRandom().nextInt (1000000))))
        {
            dir.createDirectory();
        }

        ~ScopedTestDirectory()
        {
            dir.deleteRecursively();
        }

        JUCE_DECLARE_NON_COPYABLE (ScopedTestDirectory)

        juce::File dir;
    };

    inline void setParam (juce::AudioProcessorValueTreeState& apvts, const char* id, float realValue)
    {
        auto* param = apvts.getParameter (id);
        REQUIRE (param != nullptr);
        param->setValueNotifyingHost (param->convertTo0to1 (realValue));
    }

    inline float getParam (juce::AudioProcessorValueTreeState& apvts, const char* id)
    {
        auto* param = apvts.getParameter (id);
        REQUIRE (param != nullptr);
        return param->convertFrom0to1 (param->getValue());
    }

    inline float getDefaultParam (juce::AudioProcessorValueTreeState& apvts, const char* id)
    {
        auto* param = apvts.getParameter (id);
        REQUIRE (param != nullptr);
        return param->convertFrom0to1 (param->getDefaultValue());
    }

    inline juce::File testDataDirectory()
    {
        return juce::File (juce::String::fromUTF8 (BASILICA_COMMON_TESTS_DIR)).getChildFile ("data");
    }
}
