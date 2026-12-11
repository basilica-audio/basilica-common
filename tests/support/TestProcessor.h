#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <utility>

namespace basilica::testing
{
    // The smallest AudioProcessor that owns an AudioProcessorValueTreeState.
    // PresetManager only talks to the APVTS and to the processor's parameter
    // list, so nothing else is needed.
    //
    // The default layout covers every parameter kind a plugin layout uses: a
    // linear float, a logarithmic float, a choice, a bool and an int.
    class TestProcessor : public juce::AudioProcessor
    {
    public:
        using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

        TestProcessor() : TestProcessor (makeDefaultLayout()) {}

        explicit TestProcessor (Layout layout)
            : juce::AudioProcessor (BusesProperties()
                                        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
              apvts (*this, nullptr, "Parameters", std::move (layout))
        {
        }

        static Layout makeDefaultLayout()
        {
            Layout layout;

            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { "gain", 1 }, "Gain",
                juce::NormalisableRange<float> (-12.0f, 24.0f, 0.01f), 0.0f));

            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { "ceiling", 1 }, "Ceiling",
                juce::NormalisableRange<float> (-12.0f, 0.0f, 0.01f), -1.0f));

            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { "release", 1 }, "Release",
                juce::NormalisableRange<float> (
                    5.0f, 1000.0f,
                    [] (float start, float end, float normalised) { return juce::mapToLog10 (normalised, start, end); },
                    [] (float start, float end, float value) { return juce::mapFromLog10 (value, start, end); }),
                50.0f));

            layout.add (std::make_unique<juce::AudioParameterChoice> (
                juce::ParameterID { "mode", 1 }, "Mode",
                juce::StringArray { "Off", "Low", "High" }, 1));

            layout.add (std::make_unique<juce::AudioParameterBool> (
                juce::ParameterID { "link", 1 }, "Link", true));

            layout.add (std::make_unique<juce::AudioParameterInt> (
                juce::ParameterID { "steps", 1 }, "Steps", 1, 16, 4));

            return layout;
        }

        //======================================================================
        const juce::String getName() const override { return "PresetManagerTestProcessor"; }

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
}
