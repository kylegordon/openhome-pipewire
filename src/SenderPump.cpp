#include "SenderPump.h"

#include "ByteSwap.h"
#include "Log.h"
#include "ohnet/SongcastSender.h"
#include "pipewire/AudioRing.h"

#include <OpenHome/Exception.h>

#include <chrono>
#include <cinttypes>

SenderPump::SenderPump(AudioRing& aRing, SongcastSender& aSender, uint32_t aSampleBytes)
    : iRing(aRing), iSender(aSender), iSampleBytes(aSampleBytes)
{
}

SenderPump::~SenderPump()
{
    Stop();
}

void SenderPump::Start()
{
    if (iRunning.exchange(true)) {
        return;
    }
    LOG_INFO("pump: starting");
    iThread = std::thread(&SenderPump::Run, this);
}

void SenderPump::Stop()
{
    if (!iRunning.exchange(false)) {
        return;
    }
    LOG_INFO("pump: stopping");
    if (iThread.joinable()) {
        iThread.join();
    }
}

void SenderPump::Run()
{
    uint8_t buf[4096];
    uint64_t totalBytes = 0;
    auto lastLog = std::chrono::steady_clock::now();

    while (iRunning.load(std::memory_order_relaxed)) {
        uint32_t n = iRing.Read(buf, sizeof(buf));
        if (n == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }
        SwapEndian(buf, n, iSampleBytes);
        try {
            iSender.SendAudio(buf, n);
        } catch (OpenHome::Exception& e) {
            LOG_WARN("pump: send failed (%s), dropping packet", e.Message());
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        totalBytes += n;

        auto now = std::chrono::steady_clock::now();
        if (now - lastLog >= std::chrono::seconds(2)) {
            LOG_INFO("pump: sent %" PRIu64 " KB total", totalBytes / 1024);
            lastLog = now;
        }
    }
}
