#include "pipewire/PipeWireRuntime.h"

#include "Log.h"

#include <pipewire/pipewire.h>
#include <spa/utils/result.h>

#include <cerrno>

namespace {
void TrampolineCoreError(void* aData, uint32_t aId, int /*aSeq*/, int aRes, const char* aMessage)
{
    static_cast<PipeWireRuntime*>(aData)->CoreError(aId, aRes, aMessage);
}

const pw_core_events kCoreEvents = {
    .version = PW_VERSION_CORE_EVENTS,
    .error = TrampolineCoreError,
};
} // namespace

PipeWireRuntime::~PipeWireRuntime()
{
    Stop();
}

bool PipeWireRuntime::Start()
{
    iLoop = pw_thread_loop_new("openhome-pw", nullptr);
    if (iLoop == nullptr) {
        LOG_ERR("pipewire: failed to create thread loop");
        return false;
    }

    iContext = pw_context_new(pw_thread_loop_get_loop(iLoop), nullptr, 0);
    if (iContext == nullptr) {
        LOG_ERR("pipewire: failed to create context");
        return false;
    }

    if (pw_thread_loop_start(iLoop) < 0) {
        LOG_ERR("pipewire: failed to start thread loop");
        return false;
    }
    iStarted = true;

    pw_thread_loop_lock(iLoop);
    iCore = pw_context_connect(iContext, nullptr, 0);
    if (iCore != nullptr) {
        iCoreListener = new spa_hook{};
        pw_core_add_listener(iCore, iCoreListener, &kCoreEvents, this);
    }
    pw_thread_loop_unlock(iLoop);

    if (iCore == nullptr) {
        LOG_ERR("pipewire: could not connect to a PipeWire daemon");
        return false;
    }

    LOG_INFO("pipewire: connected (library %s)", pw_get_library_version());
    return true;
}

void PipeWireRuntime::Stop()
{
    if (iLoop != nullptr && iCore != nullptr) {
        pw_thread_loop_lock(iLoop);
        if (iCoreListener != nullptr) {
            spa_hook_remove(iCoreListener);
        }
        pw_core_disconnect(iCore);
        iCore = nullptr;
        pw_thread_loop_unlock(iLoop);
    }
    delete iCoreListener;
    iCoreListener = nullptr;
    if (iStarted) {
        pw_thread_loop_stop(iLoop);
        iStarted = false;
    }
    if (iContext != nullptr) {
        pw_context_destroy(iContext);
        iContext = nullptr;
    }
    if (iLoop != nullptr) {
        pw_thread_loop_destroy(iLoop);
        iLoop = nullptr;
    }
}

void PipeWireRuntime::CoreError(uint32_t aId, int aRes, const char* aMessage)
{
    const char* msg = aMessage != nullptr ? aMessage : "";
    if (aId != PW_ID_CORE) {
        LOG_WARN("pipewire: error on id %u: %s (%d: %s)", aId, msg, aRes, spa_strerror(aRes));
        return;
    }
    LOG_ERR("pipewire: core error: %s (%d: %s)", msg, aRes, spa_strerror(aRes));
    // The socket to the daemon is gone; nothing on this core works again.
    if (aRes == -EPIPE || aRes == -ECONNRESET || aRes == -EPROTO) {
        iDisconnected.store(true);
    }
}

pw_loop* PipeWireRuntime::Loop() const
{
    return iLoop != nullptr ? pw_thread_loop_get_loop(iLoop) : nullptr;
}

PipeWireRuntime::Locked::Locked(PipeWireRuntime& aRt) : iRt(aRt)
{
    pw_thread_loop_lock(iRt.iLoop);
}

PipeWireRuntime::Locked::~Locked()
{
    pw_thread_loop_unlock(iRt.iLoop);
}
