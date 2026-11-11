#include "TestFramework.h"
#include "VolumeMap.h"

#include <cmath>
#include <limits>

void test_clamp_bounds()
{
    ASSERT_EQ(Clamp01(-0.5f), 0.0f);
    ASSERT_EQ(Clamp01(0.0f), 0.0f);
    ASSERT_EQ(Clamp01(0.25f), 0.25f);
    ASSERT_EQ(Clamp01(1.0f), 1.0f);
    ASSERT_EQ(Clamp01(1.5f), 1.0f);
}

void test_clamp_non_finite()
{
    ASSERT_EQ(Clamp01(std::numeric_limits<float>::quiet_NaN()), 0.0f);
    ASSERT_EQ(Clamp01(std::numeric_limits<float>::infinity()), 1.0f);
    ASSERT_EQ(Clamp01(-std::numeric_limits<float>::infinity()), 0.0f);
}

void test_endpoints()
{
    ASSERT_EQ(LinearToPerceptual(0.0f), 0.0f);
    ASSERT_EQ(LinearToPerceptual(1.0f), 1.0f);
    ASSERT_EQ(PerceptualToLinear(0.0f), 0.0f);
    ASSERT_EQ(PerceptualToLinear(1.0f), 1.0f);
}

void test_out_of_range_inputs_are_clamped()
{
    ASSERT_EQ(LinearToPerceptual(2.0f), 1.0f);
    ASSERT_EQ(LinearToPerceptual(-1.0f), 0.0f);
    ASSERT_EQ(PerceptualToLinear(2.0f), 1.0f);
    ASSERT_EQ(PerceptualToLinear(-1.0f), 0.0f);
}

void test_half_slider_is_half_range()
{
    // 50% perceptual is 12.5% linear gain, and back.
    ASSERT_TRUE(std::fabs(PerceptualToLinear(0.5f) - 0.125f) < 1e-6f);
    ASSERT_TRUE(std::fabs(LinearToPerceptual(0.125f) - 0.5f) < 1e-6f);
}

void test_monotonic()
{
    float prev = -1.0f;
    for (int i = 0; i <= 1000; ++i) {
        const float p = LinearToPerceptual(static_cast<float>(i) / 1000.0f);
        ASSERT_TRUE(p >= prev);
        prev = p;
    }
}

// A device volume step written to PipeWire and read back must land on the
// same step, for every step of every plausible VolumeMax. This is the
// round trip Controller does (device -> slider -> device).
void test_device_step_round_trip()
{
    for (unsigned max = 1; max <= 100; ++max) {
        for (unsigned v = 0; v <= max; ++v) {
            const float linear = PerceptualToLinear(static_cast<float>(v) / static_cast<float>(max));
            const float p = LinearToPerceptual(linear);
            const unsigned back = static_cast<unsigned>(p * static_cast<float>(max) + 0.5f);
            ASSERT_EQ(back, v);
        }
    }
}

TEST_MAIN_BEGIN()
    RUN_TEST(test_clamp_bounds);
    RUN_TEST(test_clamp_non_finite);
    RUN_TEST(test_endpoints);
    RUN_TEST(test_out_of_range_inputs_are_clamped);
    RUN_TEST(test_half_slider_is_half_range);
    RUN_TEST(test_monotonic);
    RUN_TEST(test_device_step_round_trip);
TEST_MAIN_END()
