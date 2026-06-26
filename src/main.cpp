// openhome-pipewire daemon entry point.
//
// Brings up the PipeWire client and the ohNet UPnP stack, then runs the
// Controller which discovers OpenHome Receiver devices and publishes one
// PipeWire Audio/Sink per device (visible in the desktop output dropdown).

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <ctime>
#include <unistd.h>

#include <pipewire/pipewire.h>

#include "Controller.h"
#include "Log.h"
#include "ohnet/OhNetRuntime.h"
#include "pipewire/PipeWireRuntime.h"

namespace {
std::atomic<int> g_signal_count{0};
void HandleSignal(int)
{
    if (g_signal_count.fetch_add(1) >= 1) {
        _exit(1);
    }
}
} // namespace

int main(int argc, char** argv)
{
    pw_init(&argc, &argv);
    LOG_INFO("openhome-pipewire %s starting", OHP_VERSION);

    PipeWireRuntime pipewire;
    if (!pipewire.Start()) {
        LOG_ERR("could not connect to PipeWire; is a session running?");
        pw_deinit();
        return 1;
    }

    OhNetRuntime ohnet;
    if (!ohnet.Start()) {
        LOG_ERR("could not start the ohNet stack");
        pipewire.Stop();
        pw_deinit();
        return 1;
    }

    Controller controller(ohnet, pipewire);
    controller.Start();
    if (getenv("OHP_TEST_SINK") != nullptr) {
        controller.CreateTestSink();
    }

    signal(SIGINT, HandleSignal);
    signal(SIGTERM, HandleSignal);
    LOG_INFO("running (Ctrl-C to stop, twice to force)");

    while (g_signal_count.load() == 0) {
        timespec ts{0, 200 * 1000 * 1000};
        nanosleep(&ts, nullptr);
    }

    LOG_INFO("shutting down");
    controller.Stop();
    ohnet.Stop();
    pipewire.Stop();
    pw_deinit();
    return 0;
}
