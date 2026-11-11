#include "TestFramework.h"
#include "pipewire/SinkVolumeState.h"

// Cubic slider mapping, as WirePlumber and VolumeMap.h use.
static float Slider(float aPercent)
{
    const float p = aPercent / 100.0f;
    return p * p * p;
}

static bool Nothing(const SinkVolumeState::Action& aAction)
{
    return !aAction.relayVolume && !aAction.relayMute && !aAction.rewrite;
}

static const int64_t kWindow = SinkVolumeState::kSettleMs;
// A time comfortably after the first write's settling window.
static const int64_t kLater = 10 * kWindow;

// A state whose device level was written at t=0.
static SinkVolumeState At(float aPercent, bool aMute)
{
    SinkVolumeState s;
    s.Written(Slider(aPercent), aMute, 0);
    return s;
}

// A report from outside (the user, wpctl, the session manager).
static SinkVolumeState::Action Outside(SinkVolumeState& aState, bool aHasVolume, float aPercent,
                                       bool aHasMute, bool aMute, int64_t aNowMs)
{
    return aState.Reported(aHasVolume, Slider(aPercent), aHasMute, aMute, false, aNowMs);
}

// Before the device level is known, PipeWire's reports are the sink's own
// starting state. Relaying one could set the device to full volume.
void test_nothing_relayed_before_first_write()
{
    SinkVolumeState s;
    ASSERT_TRUE(Nothing(Outside(s, true, 100, true, false, kLater)));
    ASSERT_TRUE(!s.Known());
}

// The session manager can set a default or restored level just after the
// sink appears. It must not reach the device; the device level is put back.
void test_volume_report_just_after_first_write_is_not_relayed()
{
    SinkVolumeState s = At(30, false);
    const auto a = Outside(s, true, 100, true, false, 10);
    ASSERT_TRUE(!a.relayVolume && !a.relayMute);
    ASSERT_TRUE(a.rewrite);
    ASSERT_EQ(s.Volume(), Slider(30));
}

void test_mute_report_just_after_first_write_is_not_relayed()
{
    SinkVolumeState s = At(30, false);
    const auto a = Outside(s, false, 0, true, true, 10);
    ASSERT_TRUE(!a.relayVolume && !a.relayMute);
    ASSERT_TRUE(a.rewrite);
    ASSERT_EQ(s.Mute(), false);
}

void test_user_volume_change_is_relayed_and_rewritten()
{
    SinkVolumeState s = At(30, false);
    const auto a = Outside(s, true, 50, false, false, kLater);
    ASSERT_TRUE(a.relayVolume);
    ASSERT_TRUE(!a.relayMute);
    ASSERT_TRUE(a.rewrite);
    ASSERT_EQ(s.Volume(), Slider(50));
    ASSERT_EQ(s.Mute(), false);
}

void test_user_mute_change_is_relayed_and_rewritten()
{
    SinkVolumeState s = At(30, false);
    const auto a = Outside(s, false, 0, true, true, kLater);
    ASSERT_TRUE(!a.relayVolume);
    ASSERT_TRUE(a.relayMute);
    ASSERT_TRUE(a.rewrite);
    ASSERT_EQ(s.Volume(), Slider(30));
    ASSERT_EQ(s.Mute(), true);
}

// A report carrying both fields where only one changed relays only that one.
void test_only_the_changed_field_is_relayed()
{
    SinkVolumeState s = At(30, true);
    const auto a = Outside(s, true, 40, true, true, kLater);
    ASSERT_TRUE(a.relayVolume);
    ASSERT_TRUE(!a.relayMute);
}

// An echo of the sink's own write carries softVolumes. It is never a user
// change, whatever level it carries and however late it arrives: relaying
// the echo of a superseded write would push the device back to that level.
void test_own_writes_are_never_relayed_or_rewritten()
{
    SinkVolumeState s = At(30, false);
    s.Written(Slider(40), false, kLater);
    s.Written(Slider(45), true, kLater + 20);
    ASSERT_TRUE(Nothing(s.Reported(true, Slider(40), true, false, true, kLater + 30)));
    ASSERT_TRUE(Nothing(s.Reported(true, Slider(45), true, true, true, kLater + 40)));
    ASSERT_TRUE(Nothing(s.Reported(true, Slider(40), true, false, true, 5 * kLater)));
    ASSERT_EQ(s.Volume(), Slider(45));
    ASSERT_EQ(s.Mute(), true);
}

// Volume up then straight back down must reach the device both times.
void test_quick_up_and_down_is_relayed()
{
    SinkVolumeState s = At(40, false);
    ASSERT_TRUE(Outside(s, true, 45, false, false, kLater).relayVolume);
    const auto a = Outside(s, true, 40, false, false, kLater + 100);
    ASSERT_TRUE(a.relayVolume && a.rewrite);
    ASSERT_EQ(s.Volume(), Slider(40));
}

// An outside write of the level the sink already has turns the unity gain
// off without changing anything the device needs to hear about. The props
// are written again.
void test_same_level_from_outside_restores_unity_gain()
{
    SinkVolumeState s = At(30, false);
    const auto a = Outside(s, true, 30, false, false, kLater);
    ASSERT_TRUE(!a.relayVolume && !a.relayMute);
    ASSERT_TRUE(a.rewrite);
}

// A slider that resends its value on release does this straight after the
// user's change has been answered. The unity gain has to come back then too.
void test_same_level_straight_after_a_change_restores_unity_gain()
{
    SinkVolumeState s = At(30, false);
    ASSERT_TRUE(Outside(s, true, 50, false, false, kLater).rewrite);
    const auto a = Outside(s, true, 50, false, false, kLater + 200);
    ASSERT_TRUE(!a.relayVolume && !a.relayMute);
    ASSERT_TRUE(a.rewrite);
}

// If an echo ever arrives without softVolumes it looks like that same-level
// outside write. Answering every one would echo again, forever, so only the
// first after a write is answered until things have been quiet for a while.
void test_repeated_same_level_reports_do_not_loop()
{
    SinkVolumeState s = At(30, false);
    ASSERT_TRUE(Outside(s, true, 50, false, false, kLater).rewrite);
    ASSERT_TRUE(Outside(s, true, 50, false, false, kLater + 5).rewrite);
    ASSERT_TRUE(Nothing(Outside(s, true, 50, false, false, kLater + 10)));
    ASSERT_TRUE(Nothing(Outside(s, true, 50, false, false, kLater + 15)));
    ASSERT_TRUE(Outside(s, true, 50, false, false, kLater + 5 + kWindow + 1).rewrite);
}

// The same applies while a new sink is settling.
void test_same_level_while_settling_restores_unity_gain_once()
{
    SinkVolumeState s = At(30, false);
    ASSERT_TRUE(Outside(s, true, 30, false, false, 10).rewrite);
    ASSERT_TRUE(Nothing(Outside(s, true, 30, false, false, 20)));
}

void test_same_mute_alone_does_nothing()
{
    SinkVolumeState s = At(30, true);
    ASSERT_TRUE(Nothing(Outside(s, false, 0, true, true, kLater)));
}

// A write that never reached PipeWire has no echo, so a same-level report
// straight after it gets the props written again.
void test_failed_write_is_retried_on_the_next_report()
{
    SinkVolumeState s = At(30, false);
    s.Written(Slider(40), false, kLater);
    s.WriteFailed();
    ASSERT_TRUE(Outside(s, true, 40, false, false, kLater + 5).rewrite);
}

// One slider percent at the bottom of the range is a tiny linear change and
// must still count as a change.
void test_small_steps_at_low_volume_are_seen()
{
    for (int pct = 0; pct < 100; ++pct) {
        SinkVolumeState s = At(static_cast<float>(pct), false);
        ASSERT_TRUE(Outside(s, true, static_cast<float>(pct + 1), false, false, kLater).relayVolume);
    }
}

void test_tolerance_is_a_hundredth_of_a_slider_percent()
{
    SinkVolumeState below = At(50, false);
    ASSERT_TRUE(!Outside(below, true, 50.005f, false, false, kLater).relayVolume);
    SinkVolumeState above = At(50, false);
    ASSERT_TRUE(Outside(above, true, 50.02f, false, false, kLater).relayVolume);
}

// A device-side change replaces the level; the user's next move is compared
// with it.
void test_device_write_replaces_level()
{
    SinkVolumeState s = At(30, false);
    Outside(s, true, 50, false, false, kLater);
    s.Written(Slider(20), true, 2 * kLater);
    const auto a = Outside(s, true, 60, true, false, 3 * kLater);
    ASSERT_TRUE(a.relayVolume && a.relayMute && a.rewrite);
    ASSERT_EQ(s.Volume(), Slider(60));
    ASSERT_EQ(s.Mute(), false);
}

TEST_MAIN_BEGIN()
    RUN_TEST(test_nothing_relayed_before_first_write);
    RUN_TEST(test_volume_report_just_after_first_write_is_not_relayed);
    RUN_TEST(test_mute_report_just_after_first_write_is_not_relayed);
    RUN_TEST(test_user_volume_change_is_relayed_and_rewritten);
    RUN_TEST(test_user_mute_change_is_relayed_and_rewritten);
    RUN_TEST(test_only_the_changed_field_is_relayed);
    RUN_TEST(test_own_writes_are_never_relayed_or_rewritten);
    RUN_TEST(test_quick_up_and_down_is_relayed);
    RUN_TEST(test_same_level_from_outside_restores_unity_gain);
    RUN_TEST(test_same_level_straight_after_a_change_restores_unity_gain);
    RUN_TEST(test_repeated_same_level_reports_do_not_loop);
    RUN_TEST(test_same_level_while_settling_restores_unity_gain_once);
    RUN_TEST(test_same_mute_alone_does_nothing);
    RUN_TEST(test_failed_write_is_retried_on_the_next_report);
    RUN_TEST(test_small_steps_at_low_volume_are_seen);
    RUN_TEST(test_tolerance_is_a_hundredth_of_a_slider_percent);
    RUN_TEST(test_device_write_replaces_level);
TEST_MAIN_END()
