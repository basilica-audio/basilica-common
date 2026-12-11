#include "gui/Flicker.h"
#include "gui/KeyboardSteps.h"
#include "gui/PlateTypography.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <cmath>

// The three GUI headers are plain functions and small classes, so they are
// tested without an editor: a bare juce::Slider for the keyboard stepping, the
// maths of the flicker table, and the typeface fallback of PlateTypography.
// The plugin repos exercise the same headers through their editors; these cases
// pin the header contracts themselves.

namespace
{
    juce::KeyPress key (int code, int modifiers = 0) { return juce::KeyPress (code, juce::ModifierKeys (modifiers), 0); }
}

//==============================================================================
TEST_CASE ("KeyboardSteps: arrow keys step by 1% of the range, Shift+Arrow by 0.1%", "[gui][keyboard]")
{
    // Same range the plugins' Input Gain knob uses: linear -12..+24 dB with a
    // 0.01 dB quantisation interval (a plain arrow press would otherwise need
    // thousands of repeats to sweep the range).
    juce::Slider slider;
    slider.setRange (-12.0, 24.0, 0.01);
    slider.setValue (0.0, juce::dontSendNotification);

    // Plain Right = 1% of the 36 dB range = 0.36 dB.
    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey)));
    CHECK (slider.getValue() == Catch::Approx (0.36).margin (1.0e-4));

    // Shift+Right = 0.1% = 0.036 dB, snapped to the 0.01 grid -> 0.40.
    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier)));
    CHECK (slider.getValue() == Catch::Approx (0.40).margin (1.0e-4));

    // Plain Left steps back down symmetrically.
    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::leftKey)));
    CHECK (slider.getValue() == Catch::Approx (0.04).margin (1.0e-4));

    // Up/Down are the same as Right/Left.
    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::upKey)));
    CHECK (slider.getValue() == Catch::Approx (0.40).margin (1.0e-4));
    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::downKey)));
    CHECK (slider.getValue() == Catch::Approx (0.04).margin (1.0e-4));
}

TEST_CASE ("KeyboardSteps: PageUp/PageDown step by 10%, Home/End jump to the extremes", "[gui][keyboard]")
{
    juce::Slider slider;
    slider.setRange (-12.0, 24.0, 0.01);
    slider.setValue (0.04, juce::dontSendNotification);

    // PageDown = 10% = 3.6 dB.
    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::pageDownKey)));
    CHECK (slider.getValue() == Catch::Approx (-3.56).margin (1.0e-4));

    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::pageUpKey)));
    CHECK (slider.getValue() == Catch::Approx (0.04).margin (1.0e-4));

    // Home/End jump to the range extremes (WAI-ARIA slider pattern).
    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::homeKey)));
    CHECK (slider.getValue() == Catch::Approx (-12.0).margin (1.0e-4));
    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::endKey)));
    CHECK (slider.getValue() == Catch::Approx (24.0).margin (1.0e-4));

    // Stepping past an extreme stays on it.
    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey)));
    CHECK (slider.getValue() == Catch::Approx (24.0).margin (1.0e-4));
}

TEST_CASE ("KeyboardSteps: host shortcuts and unrelated keys are never consumed", "[gui][keyboard]")
{
    juce::Slider slider;
    slider.setRange (0.0, 100.0, 1.0);
    slider.setValue (50.0, juce::dontSendNotification);

    // Ctrl/Alt/Cmd combinations are host shortcuts.
    CHECK_FALSE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey, juce::ModifierKeys::ctrlModifier)));
    CHECK_FALSE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey, juce::ModifierKeys::altModifier)));
    CHECK_FALSE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey, juce::ModifierKeys::commandModifier)));
    CHECK_FALSE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey,
                                                                   juce::ModifierKeys::shiftModifier | juce::ModifierKeys::ctrlModifier)));

    // A key that is not a stepping key.
    CHECK_FALSE (basilica::gui::handleSliderKeyPress (slider, key ('a')));
    CHECK_FALSE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::returnKey)));

    CHECK (slider.getValue() == Catch::Approx (50.0));
}

TEST_CASE ("KeyboardSteps: a fine step finer than the interval still moves by one interval", "[gui][keyboard]")
{
    // 0.1% of a 0..100 range is 0.1, but the parameter only accepts integers:
    // the snap would collapse the step to zero and swallow the key press.
    juce::Slider slider;
    slider.setRange (0.0, 100.0, 1.0);
    slider.setValue (50.0, juce::dontSendNotification);

    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier)));
    CHECK (slider.getValue() == Catch::Approx (51.0));

    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier)));
    CHECK (slider.getValue() == Catch::Approx (50.0));
}

TEST_CASE ("KeyboardSteps: steps follow the proportional domain of a skewed range", "[gui][keyboard]")
{
    juce::Slider slider;
    slider.setRange (20.0, 20000.0, 0.0);
    slider.setSkewFactorFromMidPoint (632.0); // roughly the geometric mid-point
    slider.setValue (632.0, juce::dontSendNotification);

    const auto before = slider.valueToProportionOfLength (slider.getValue());

    REQUIRE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey)));

    const auto after = slider.valueToProportionOfLength (slider.getValue());
    CHECK (after - before == Catch::Approx (0.01).margin (1.0e-6));
}

TEST_CASE ("KeyboardSteps: a degenerate range is not stepped", "[gui][keyboard]")
{
    juce::Slider slider;
    slider.setRange (5.0, 5.0, 0.0);

    CHECK_FALSE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::rightKey)));
    CHECK_FALSE (basilica::gui::handleSliderKeyPress (slider, key (juce::KeyPress::homeKey)));
}

//==============================================================================
TEST_CASE ("Flicker: both layer tables carry weights that sum to one and non-harmonic frequencies", "[gui][flicker]")
{
    for (const auto* table : { &basilica::gui::standardFlickerLayers, &basilica::gui::slowDriftLayers })
    {
        float weightSum = 0.0f;

        for (const auto& layer : *table)
            weightSum += layer.weight;

        CHECK (weightSum == Catch::Approx (1.0f).margin (1.0e-6));

        // No two layers share an integer frequency ratio.
        for (size_t a = 0; a < table->size(); ++a)
        {
            for (size_t b = a + 1; b < table->size(); ++b)
            {
                const auto ratio = (*table)[a].frequencyHz / (*table)[b].frequencyHz;
                const auto nearestInteger = std::round (ratio);
                const auto inverse = (*table)[b].frequencyHz / (*table)[a].frequencyHz;
                const auto nearestInverse = std::round (inverse);

                CHECK (std::abs (ratio - nearestInteger) > 0.02f);
                CHECK (std::abs (inverse - nearestInverse) > 0.02f);
            }
        }
    }

    // The slow table is roughly an order of magnitude slower than the fast one.
    const auto fastest = [] (const auto& table)
    {
        return std::max_element (table.begin(), table.end(),
                                 [] (const auto& a, const auto& b) { return a.frequencyHz < b.frequencyHz; })->frequencyHz;
    };
    CHECK (fastest (basilica::gui::slowDriftLayers) < fastest (basilica::gui::standardFlickerLayers) / 5.0f);
}

TEST_CASE ("Flicker: the multiplier matches the documented sum of sines and stays inside its amplitude band", "[gui][flicker]")
{
    const float amplitude = 0.2f;

    // Reference value, written out from the documented formula: each layer is
    // offset by phaseSeed * 3.7 + layerIndex * 2.1 radians.
    const auto reference = [amplitude] (double t, float phaseSeed, const std::array<basilica::gui::FlickerLayer, 3>& layers)
    {
        float sum = 0.0f;

        for (size_t i = 0; i < layers.size(); ++i)
            sum += layers[i].weight * std::sin (juce::MathConstants<float>::twoPi * layers[i].frequencyHz * static_cast<float> (t)
                                                + phaseSeed * 3.7f + static_cast<float> (i) * 2.1f);

        return 1.0f + amplitude * sum;
    };

    for (const float seed : { 0.0f, 1.0f, 2.5f })
    {
        for (double t = 0.0; t < 120.0; t += 0.37)
        {
            const auto value = basilica::gui::flickerMultiplier (t, 0.0, seed, amplitude);

            CHECK (value == Catch::Approx (reference (t, seed, basilica::gui::standardFlickerLayers)).margin (1.0e-5));
            CHECK (value >= 1.0f - amplitude - 1.0e-5f);
            CHECK (value <= 1.0f + amplitude + 1.0e-5f);

            const auto slow = basilica::gui::flickerMultiplier (t, 0.0, seed, amplitude, basilica::gui::slowDriftLayers);
            CHECK (slow == Catch::Approx (reference (t, seed, basilica::gui::slowDriftLayers)).margin (1.0e-5));
        }
    }
}

TEST_CASE ("Flicker: the start time only shifts the clock and zero amplitude is a constant one", "[gui][flicker]")
{
    CHECK (basilica::gui::flickerMultiplier (110.0, 100.0, 1.0f, 0.3f)
           == Catch::Approx (basilica::gui::flickerMultiplier (10.0, 0.0, 1.0f, 0.3f)).margin (1.0e-6));

    for (double t = 0.0; t < 20.0; t += 1.3)
        CHECK (basilica::gui::flickerMultiplier (t, 0.0, 0.0f, 0.0f) == Catch::Approx (1.0f).margin (0.0));

    // Different seeds do not flicker in lockstep.
    CHECK (basilica::gui::flickerMultiplier (3.0, 0.0, 0.0f, 0.3f)
           != Catch::Approx (basilica::gui::flickerMultiplier (3.0, 0.0, 1.0f, 0.3f)).margin (1.0e-4));
}

//==============================================================================
TEST_CASE ("PlateTypography: an unparseable typeface degrades to a platform serif of the requested height", "[gui][typography]")
{
    // Four bytes are not a TrueType font. The header promises that a parse
    // failure of the embedded face "must degrade to legible text, never to
    // silence": font() must hand back a usable Font either way.
    static const char garbage[] = { 'n', 'o', 'p', 'e' };

    basilica::gui::PlateTypography typography (garbage, (int) sizeof (garbage), garbage, (int) sizeof (garbage));

    for (const bool semiBold : { false, true })
    {
        const auto font = typography.font (13.0f, semiBold, 0.14f);

        CHECK (font.getHeight() == Catch::Approx (13.0f).margin (1.0e-3));
        CHECK (font.getExtraKerningFactor() == Catch::Approx (0.14f).margin (1.0e-3));
    }
}
