#include "pipewire/PipeWireRuntime.h"

#include "Log.h"

#include <pipewire/pipewire.h>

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
        pw_core_disconnect(iCore);
        iCore = nullptr;
        pw_thread_loop_unlock(iLoop);
    }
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
