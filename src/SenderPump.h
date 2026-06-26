#pragma once
// Drains the per-sink AudioRing on its own thread, byte-swaps the PCM from
// little-endian (what PipeWire delivers) to big-endian (what the OHM wire
// format wants), and pushes it to the SongcastSender. Kept off the PipeWire RT
// thread because SendAudio packetises + does blocking socket I/O.

#include <atomic>
#include <cstdint>
#include <thread>

class AudioRing;
class SongcastSender;

class SenderPump {
public:
    // aSampleBytes is the byte width of one sample (e.g. 2 for S16) used for the
    // endianness swap.
    SenderPump(AudioRing& aRing, SongcastSender& aSender, uint32_t aSampleBytes);
    ~SenderPump();

    SenderPump(const SenderPump&) = delete;
    SenderPump& operator=(const SenderPump&) = delete;

    void Start();
    void Stop();

private:
    void Run();

    AudioRing& iRing;
    SongcastSender& iSender;
    uint32_t iSampleBytes;
    std::thread iThread;
    std::atomic<bool> iRunning{false};
};
