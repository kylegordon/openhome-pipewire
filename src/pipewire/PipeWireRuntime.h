#pragma once
// Owns the process-wide PipeWire client connection: a single threaded loop, a
// context and a core. All PipeWire objects (e.g. sink streams) must be created
// and destroyed while holding this loop's lock; use Lock()/Unlock() for that.

#include <atomic>
#include <cstdint>

struct pw_thread_loop;
struct pw_context;
struct pw_core;
struct pw_loop;
struct spa_hook;

class PipeWireRuntime {
public:
    PipeWireRuntime() = default;
    ~PipeWireRuntime();

    PipeWireRuntime(const PipeWireRuntime&) = delete;
    PipeWireRuntime& operator=(const PipeWireRuntime&) = delete;

    // Starts the loop and connects to the PipeWire daemon. Returns false if no
    // daemon could be reached.
    bool Start();
    void Stop();

    // True once the connection to the PipeWire daemon is lost (it exited or
    // restarted). The sinks are dead from then on; the caller should exit.
    bool Disconnected() const { return iDisconnected.load(); }
    void CoreError(uint32_t aId, int aRes, const char* aMessage);

    pw_core* Core() const { return iCore; }
    pw_loop* Loop() const;

    // RAII helper for the thread-loop lock.
    class Locked {
    public:
        explicit Locked(PipeWireRuntime& aRt);
        ~Locked();
        Locked(const Locked&) = delete;
        Locked& operator=(const Locked&) = delete;
    private:
        PipeWireRuntime& iRt;
    };

private:
    pw_thread_loop* iLoop = nullptr;
    pw_context* iContext = nullptr;
    pw_core* iCore = nullptr;
    spa_hook* iCoreListener = nullptr;
    std::atomic<bool> iDisconnected{false};
    bool iStarted = false;
};
