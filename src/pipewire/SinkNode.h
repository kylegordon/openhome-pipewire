#pragma once
// A single virtual PipeWire sink (media.class=Audio/Sink) that represents one
// discovered OpenHome device. Creating it makes the device appear in the
// desktop output-device dropdown. The process callback writes the PCM it
// receives into an AudioRing for the SenderPump to forward over Songcast.

#include <atomic>
#include <cmath>
#include <functional>
#include <string>

#include "pipewire/AudioRing.h"

struct pw_stream;
struct spa_hook;
struct spa_source;

class PipeWireRuntime;

class SinkNode {
public:
    // aName must be unique and stable (used as node.name); aDescription is the
    // human-readable label shown in the volume dropdown.
    SinkNode(PipeWireRuntime& aRt, std::string aName, std::string aDescription);
    ~SinkNode();

    SinkNode(const SinkNode&) = delete;
    SinkNode& operator=(const SinkNode&) = delete;

    // Create/destroy the underlying pw_stream. Both take the thread-loop lock
    // internally, so call them from any thread.
    bool Create();
    void Destroy();

    const std::string& Name() const { return iName; }
    bool IsActive() const { return iActive; }

    // PCM captured from the sink is written here for the SenderPump to drain.
    AudioRing& Ring() { return iRing; }

    // Invoked when the sink starts/stops being actively streamed, i.e. when
    // the user routes audio to it. Both fire on the PipeWire loop thread.
    void SetActiveCallback(std::function<void(bool)> aCb) { iActiveCb = std::move(aCb); }

    // Invoked (on the PipeWire loop thread) when PipeWire changes volume and/or
    // mute state for this sink. aVolume is linear gain in [0, 1].
    // aHasVolume/aHasMute indicate which fields were present in the update.
    // Only fired for user-driven changes; programmatic resets via
    // SetVolumeProps() are suppressed.
    void SetVolumeCallback(std::function<void(bool, float, bool, bool)> aCb) { iVolumeCb = std::move(aCb); }

    // Push a new volume/mute state from the device back into PipeWire so the
    // desktop slider reflects the device's current level.  Call from outside
    // the PipeWire loop thread using a PipeWireRuntime::Locked scope.
    // Suppresses the resulting param_changed callback to avoid a feedback loop.
    void SetVolumeProps(float aVolume, bool aMute);

    // Called from the file-local pw_stream_events trampolines.
    void Process();
    void StateChanged(int aState, const char* aError);
    void ActiveEvent();
    void ParamChanged(uint32_t aId, const struct spa_pod* aParam);

private:
    PipeWireRuntime& iRt;
    std::string iName;
    std::string iDescription;

    pw_stream* iStream = nullptr;
    spa_hook* iListener = nullptr;
    spa_source* iActiveEvent = nullptr; // signalled by Process, handled on the loop thread
    AudioRing iRing;
    std::function<void(bool)> iActiveCb;
    std::function<void(bool, float, bool, bool)> iVolumeCb;
    // Written on the loop thread (StateChanged) and the data thread (Process);
    // iActive is also read by the Controller worker.
    std::atomic<bool> iActive{false};
    std::atomic<bool> iStreaming{false};
    // Expected echo values for internal pw_stream_set_param() calls. These are
    // consumed field-by-field as matching param_changed notifications arrive.
    bool iSuppressVolumeEcho = false;
    float iExpectedVolumeEcho = 1.0f;
    bool iSuppressMuteEcho = false;
    bool iExpectedMuteEcho = false;
    std::atomic<uint64_t> iFrames{0};
};
