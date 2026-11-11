#include "pipewire/SinkNode.h"

#include "Log.h"
#include "pipewire/PipeWireRuntime.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/param/props.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>
#include <spa/utils/result.h>
#include <spa/utils/type.h>

#include <algorithm>
#include <chrono>
#include <cmath>

#include <utility>

namespace {
void TrampolineProcess(void* aData)
{
    static_cast<SinkNode*>(aData)->Process();
}

void TrampolineStateChanged(void* aData, pw_stream_state /*aOld*/,
                            pw_stream_state aState, const char* aError)
{
    static_cast<SinkNode*>(aData)->StateChanged(static_cast<int>(aState), aError);
}

// Loop thread: the data thread saw the first audio.
void TrampolineActiveEvent(void* aData, uint64_t /*aCount*/)
{
    static_cast<SinkNode*>(aData)->ActiveEvent();
}

void TrampolineParamChanged(void* aData, uint32_t aId, const struct spa_pod* aParam)
{
    static_cast<SinkNode*>(aData)->ParamChanged(aId, aParam);
}

const pw_stream_events kStreamEvents = {
    .version = PW_VERSION_STREAM_EVENTS,
    .state_changed = TrampolineStateChanged,
    .param_changed = TrampolineParamChanged,
    .process = TrampolineProcess,
};
} // namespace

SinkNode::SinkNode(PipeWireRuntime& aRt, std::string aName, std::string aDescription)
    : iRt(aRt), iName(std::move(aName)), iDescription(std::move(aDescription))
{
}

SinkNode::~SinkNode()
{
    Destroy();
}

bool SinkNode::Create()
{
    PipeWireRuntime::Locked locked(iRt);

    pw_properties* props = pw_properties_new(
        PW_KEY_MEDIA_CLASS, "Audio/Sink",
        PW_KEY_NODE_NAME, iName.c_str(),
        PW_KEY_NODE_DESCRIPTION, iDescription.c_str(),
        PW_KEY_NODE_VIRTUAL, "true",
        PW_KEY_MEDIA_ROLE, "Music",
        PW_KEY_PRIORITY_SESSION, "0",
        PW_KEY_PRIORITY_DRIVER, "0",
        // The device owns the volume. Without this WirePlumber restores its
        // stored volume and mute onto the new sink a few milliseconds after
        // it appears, and that would be relayed to the device as a user change.
        "state.restore-props", "false",
        nullptr);

    iStream = pw_stream_new(iRt.Core(), iName.c_str(), props);
    if (iStream == nullptr) {
        LOG_ERR("sink %s: pw_stream_new failed", iName.c_str());
        return false;
    }
    iActiveEvent = pw_loop_add_event(iRt.Loop(), TrampolineActiveEvent, this);
    if (iActiveEvent == nullptr) {
        LOG_ERR("sink %s: pw_loop_add_event failed", iName.c_str());
        pw_stream_destroy(iStream);
        iStream = nullptr;
        return false;
    }

    iListener = new spa_hook{};
    pw_stream_add_listener(iStream, iListener, &kStreamEvents, this);

    // Advertise a single fixed format (S16 / 48 kHz / stereo); it must match
    // kRate/kChannels/kBitDepth in Controller.cpp.
    uint8_t buffer[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof(buffer));
    spa_audio_info_raw info = {};
    info.format = SPA_AUDIO_FORMAT_S16;
    info.rate = 48000;
    info.channels = 2;
    info.position[0] = SPA_AUDIO_CHANNEL_FL;
    info.position[1] = SPA_AUDIO_CHANNEL_FR;

    const spa_pod* params[1];
    params[0] = spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info);

    int res = pw_stream_connect(
        iStream, PW_DIRECTION_INPUT, PW_ID_ANY,
        static_cast<pw_stream_flags>(PW_STREAM_FLAG_MAP_BUFFERS |
                                     PW_STREAM_FLAG_RT_PROCESS),
        params, 1);
    if (res < 0) {
        LOG_ERR("sink %s: pw_stream_connect failed: %s", iName.c_str(), spa_strerror(res));
        pw_stream_destroy(iStream);
        iStream = nullptr;
        pw_loop_destroy_source(iRt.Loop(), iActiveEvent);
        iActiveEvent = nullptr;
        delete iListener;
        iListener = nullptr;
        return false;
    }

    LOG_INFO("sink %s: created (\"%s\")", iName.c_str(), iDescription.c_str());
    return true;
}

void SinkNode::Destroy()
{
    if (iStream == nullptr) {
        return;
    }
    {
        PipeWireRuntime::Locked locked(iRt);
        // The stream first: that stops Process, which signals the event.
        pw_stream_destroy(iStream);
        iStream = nullptr;
        pw_loop_destroy_source(iRt.Loop(), iActiveEvent);
        iActiveEvent = nullptr;
    }
    delete iListener;
    iListener = nullptr;
    LOG_INFO("sink %s: destroyed", iName.c_str());
}

void SinkNode::StateChanged(int aState, const char* aError)
{
    LOG_INFO("sink %s: state %s%s%s", iName.c_str(),
             pw_stream_state_as_string(static_cast<pw_stream_state>(aState)),
             aError ? " - " : "", aError ? aError : "");

    iStreaming = (aState == PW_STREAM_STATE_STREAMING);
    if (!iStreaming && iActive) {
        iActive = false;
        if (iActiveCb) {
            iActiveCb(false);
        }
    }
}

void SinkNode::ActiveEvent()
{
    if (!iStreaming) {
        // The stream stopped before this ran. If Process set iActive after
        // StateChanged had looked at it, nothing else would clear it, and
        // what Process buffered meanwhile has to be discarded.
        if (iActive.exchange(false) && iActiveCb) {
            iActiveCb(false);
        }
        return;
    }
    if (iActive && iActiveCb) {
        iActiveCb(true);
    }
}

void SinkNode::Process()
{
    pw_buffer* b = pw_stream_dequeue_buffer(iStream);
    if (b == nullptr) {
        return;
    }
    spa_data& d = b->buffer->datas[0];
    if (d.data != nullptr && d.chunk != nullptr) {
        const uint32_t size = d.chunk->size;
        const uint32_t offset = d.chunk->offset;
        if (size > 0) {
            const uint8_t* ptr = static_cast<const uint8_t*>(d.data) + offset;
            iFrames.fetch_add(size, std::memory_order_relaxed);
            if (!iActive && iStreaming) {
                // Only activate on non-silent audio — pavucontrol monitors
                // cause streaming with all-zero buffers.
                // The whole buffer is checked: one that starts silent and
                // carries the first note later would otherwise be thrown away.
                bool silent = true;
                for (uint32_t i = 0; i < size; ++i) {
                    if (ptr[i] != 0) { silent = false; break; }
                }
                if (!silent) {
                    iActive = true;
                    // The callback locks, allocates and logs, so it runs on
                    // the loop thread; this only writes to an eventfd.
                    if (pw_loop_signal_event(iRt.Loop(), iActiveEvent) < 0) {
                        iActive = false; // try again on the next buffer
                    }
                }
            }
            // Only audio from the activating buffer onwards is kept. What
            // came before would be sent late, when the pump next starts.
            if (iActive) {
                iRing.Write(ptr, size);
            }
        }
    }
    pw_stream_queue_buffer(iStream, b);
}

static int64_t NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// channelVolumes is what the desktop slider shows. softVolumes is the gain
// PipeWire applies to the PCM when it is present, and stays at unity: the
// device does the attenuating. softMute keeps a muted sink silent.
static const spa_pod* BuildVolumeProps(spa_pod_builder* aBuilder, float aVolume, bool aMute)
{
    const float vols[2] = {aVolume, aVolume};
    const float unity[2] = {1.0f, 1.0f};
    return static_cast<const spa_pod*>(
        spa_pod_builder_add_object(aBuilder,
            SPA_TYPE_OBJECT_Props, SPA_PARAM_Props,
            SPA_PROP_channelVolumes, SPA_POD_Array(sizeof(float), SPA_TYPE_Float, 2, vols),
            SPA_PROP_softVolumes,    SPA_POD_Array(sizeof(float), SPA_TYPE_Float, 2, unity),
            SPA_PROP_mute,           SPA_POD_Bool(aMute),
            SPA_PROP_softMute,       SPA_POD_Bool(aMute)));
}

void SinkNode::ParamChanged(uint32_t aId, const spa_pod* aParam)
{
    if (aParam == nullptr || aId != SPA_PARAM_Props) {
        return;
    }
    if (SPA_POD_TYPE(aParam) != SPA_TYPE_Object) {
        return;
    }

    float vol = 1.0f;
    bool mute = false;
    bool gotVol = false;
    bool gotMute = false;
    bool ownWrite = false;

    const struct spa_pod_prop* prop;
    SPA_POD_OBJECT_FOREACH(reinterpret_cast<const struct spa_pod_object*>(aParam), prop) {
        if (prop->key == SPA_PROP_channelVolumes) {
            float vols[8] = {};
            const uint32_t n = spa_pod_copy_array(
                &prop->value, SPA_TYPE_Float, vols,
                static_cast<uint32_t>(sizeof(vols) / sizeof(vols[0])));
            if (n > 0) {
                float maxVol = 0.0f;
                bool finite = true;
                for (uint32_t i = 0; i < n; ++i) {
                    finite = finite && std::isfinite(vols[i]);
                    maxVol = std::max(maxVol, vols[i]);
                }
                vol = maxVol;
                gotVol = finite;
            }
        } else if (prop->key == SPA_PROP_softVolumes) {
            ownWrite = true; // only this sink writes softVolumes
        } else if (prop->key == SPA_PROP_mute) {
            bool m = false;
            if (spa_pod_get_bool(&prop->value, &m) == 0) {
                mute = m;
                gotMute = true;
            }
        }
    }

    if (!gotVol && !gotMute) {
        return;
    }

    if (!iVolumeState.Known()) {
        if (iVolumeCb && !iLoggedEarlyReport) {
            iLoggedEarlyReport = true;
            LOG_INFO("sink %s: ignoring volume reports until the device level is known",
                     iName.c_str());
        }
        return;
    }

    const SinkVolumeState::Action action = iVolumeState.Reported(gotVol, vol, gotMute, mute, ownWrite, NowMs());
    if (action.rewrite && !action.relayVolume && !action.relayMute) {
        LOG_INFO("sink %s: restoring the device level after an outside volume write", iName.c_str());
    }
    if ((action.relayVolume || action.relayMute) && iVolumeCb) {
        iVolumeCb(action.relayVolume, vol, action.relayMute, mute);
    }
    if (action.rewrite) {
        WriteVolumeProps();
    }
}

void SinkNode::SetVolumeProps(float aVolume, bool aMute)
{
    // Caller already holds the PipeWire thread-loop lock.
    if (iStream == nullptr) {
        return;
    }
    iVolumeState.Written(aVolume, aMute, NowMs());
    WriteVolumeProps();
}

void SinkNode::WriteVolumeProps()
{
    if (iStream == nullptr) {
        return;
    }
    uint8_t buf[256];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
    const spa_pod* p = BuildVolumeProps(&b, iVolumeState.Volume(), iVolumeState.Mute());
    const int res = pw_stream_set_param(iStream, SPA_PARAM_Props, p);
    if (res < 0) {
        // PipeWire may now be scaling the PCM; the next report retries.
        LOG_WARN("sink %s: setting volume props failed: %s", iName.c_str(), spa_strerror(res));
        iVolumeState.WriteFailed();
    }
}
