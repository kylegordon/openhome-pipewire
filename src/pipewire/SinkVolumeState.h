#pragma once

#include <cmath>
#include <cstdint>

// What the sink knows about its own volume and mute, and what to do with a
// Props report from PipeWire. No PipeWire dependency, so it is unit-tested.
//
// The device owns the level. The sink shows it on the desktop slider
// (channelVolumes) while keeping the gain PipeWire applies to the PCM at unity
// (softVolumes), so the audio is only attenuated once, by the device. Any
// outside channelVolumes write turns that unity gain off, so the props are
// written again after one.
//
// The sink's own writes carry softVolumes and outside writes do not, which is
// how an echo of a write is told from a user change. PipeWire 1.4 sends no
// echo at all.
class SinkVolumeState {
public:
    // After the first write: how long reports are taken to be the session
    // manager settling the new sink. After any write: how long repeated
    // reports of the level just written are left alone, in case they are
    // echoes that lost their softVolumes.
    static constexpr int64_t kSettleMs = 500;

    struct Action {
        bool relayVolume = false; // tell the device about the new volume
        bool relayMute = false;   // tell the device about the new mute state
        bool rewrite = false;     // write Volume()/Mute() back to PipeWire
    };

    // The sink wrote this level to PipeWire. Times are monotonic milliseconds.
    void Written(float aVolume, bool aMute, int64_t aNowMs)
    {
        if (!iKnown) {
            iFirstWriteMs = aNowMs;
        }
        iKnown = true;
        iVolume = aVolume;
        iMute = aMute;
        iLastWriteMs = aNowMs;
        iLastWriteFailed = false;
        iRestoredSinceWrite = false;
    }

    // The last write did not reach PipeWire, so no echo of it can arrive.
    void WriteFailed() { iLastWriteFailed = true; }

    // PipeWire reported a level. aVolume is linear gain; aOwnWrite says the
    // report carries softVolumes. When the result says rewrite, the caller
    // writes Volume()/Mute(); that write is already recorded here.
    Action Reported(bool aHasVolume, float aVolume, bool aHasMute, bool aMute, bool aOwnWrite,
                    int64_t aNowMs)
    {
        Action action;
        if (!iKnown) {
            // Nothing pushed from the device yet: this is the sink's own
            // starting state, not a user change.
            return action;
        }
        if (aOwnWrite) {
            return action;
        }
        const bool volumeChanged = aHasVolume && Differs(aVolume, iVolume);
        const bool muteChanged = aHasMute && aMute != iMute;
        if (aNowMs - iFirstWriteMs <= kSettleMs) {
            // Just created: this is the session manager settling the new
            // sink (its default or a restored level), not the user. Put the
            // device level back rather than send, say, 100% to the device.
            if (volumeChanged || muteChanged) {
                action.rewrite = true;
                Written(iVolume, iMute, aNowMs);
                return action;
            }
        }
        if (!volumeChanged && !muteChanged) {
            // Someone set the level the sink already has (a slider resending
            // its value on release, say). That still turns the unity gain
            // off, so write the props again. If it is really an echo of a
            // write just made, rewriting every one would loop, so only the
            // first such report after a write is answered.
            const bool maybeEcho = !iLastWriteFailed && aNowMs - iLastWriteMs <= kSettleMs;
            if (aHasVolume && !(maybeEcho && iRestoredSinceWrite)) {
                action.rewrite = true;
                Written(iVolume, iMute, aNowMs);
                iRestoredSinceWrite = true;
            }
            return action;
        }
        action.relayVolume = volumeChanged;
        action.relayMute = muteChanged;
        action.rewrite = true;
        Written(volumeChanged ? aVolume : iVolume, muteChanged ? aMute : iMute, aNowMs);
        return action;
    }

    bool Known() const { return iKnown; }
    float Volume() const { return iVolume; }
    bool Mute() const { return iMute; }

private:
    // Compared on the slider (cube-root) scale: one slider percent near the
    // bottom is a linear change of about 1e-6.
    static bool Differs(float aA, float aB)
    {
        return std::fabs(std::cbrt(aA) - std::cbrt(aB)) > 1e-4f;
    }

    bool iKnown = false;
    float iVolume = 1.0f;
    bool iMute = false;
    int64_t iFirstWriteMs = 0;
    int64_t iLastWriteMs = 0;
    bool iLastWriteFailed = false;
    bool iRestoredSinceWrite = false;
};
