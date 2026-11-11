#pragma once

#include <cstdint>
#include <condition_variable>
#include <atomic>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <OpenHome/OhNetTypes.h>

namespace OpenHome {
namespace Net {
class CpDevice;
class CpDeviceList;
class CpProxyAvOpenhomeOrgProduct1;
class CpProxyAvOpenhomeOrgReceiver1;
class CpProxyAvOpenhomeOrgVolume1;
}
}

class OhNetRuntime;
class PipeWireRuntime;
class SinkNode;
class SongcastSender;
class SenderPump;

class Controller {
public:
    Controller(OhNetRuntime& aOhNet, PipeWireRuntime& aPipeWire);
    ~Controller();

    Controller(const Controller&) = delete;
    Controller& operator=(const Controller&) = delete;

    void Start();
    void Stop();

    void CreateTestSink();

private:
    struct Device {
        ~Device();
        // Stops the pump and releases the sink, proxies, sender and CpDevice
        // ref, in that order. Takes iControl; idempotent.
        void Shutdown();
        OpenHome::Net::CpDevice* iDevice = nullptr;
        std::unique_ptr<SinkNode> iSink;
        std::unique_ptr<SongcastSender> iSender;
        std::unique_ptr<SenderPump> iPump;
        std::unique_ptr<OpenHome::Net::CpProxyAvOpenhomeOrgProduct1> iProduct;
        std::unique_ptr<OpenHome::Net::CpProxyAvOpenhomeOrgReceiver1> iReceiver;
        std::unique_ptr<OpenHome::Net::CpProxyAvOpenhomeOrgVolume1> iVolume;
        OpenHome::TUint iVolumeHardMax = 80;
        OpenHome::TUint iVolumeLimit = 80;
        OpenHome::TUint iVolumeMax = 80;
        // True from an applied activation until the matching deactivation.
        bool iStreamingToDevice = false;
        // False while streaming if SetSender/Play failed, so the next
        // activation tries again.
        bool iReceiverPlaying = false;
        // Guards every member above once the device is in iDevices. Shutdown()
        // nulls the pointers under it, so holders must re-check them.
        std::mutex iControl;
        // Set once Added has pushed the device volume to the sink. Read under
        // Controller::iMutex by the PipeWire volume callback.
        std::atomic<bool> iRelayVolume{false};
    };

    struct WorkItem {
        enum class Kind {
            kActivate,
            kDeactivate,
            kSetVolume,
            kSetMute,
            kSyncAllDeviceVolumeState,
            kRebindAllSenders,
        };
        std::string udn;
        Kind kind = Kind::kActivate;
        float volume = 1.0f;
        bool mute = false;
        TIpAddress adapter = {};
    };

    void Added(OpenHome::Net::CpDevice& aDevice);
    void Removed(OpenHome::Net::CpDevice& aDevice);

    void OnActive(const std::string& aUdn, bool aActive);
    void OnVolumeChanged(const std::string& aUdn, bool aHasVolume, float aVolume,
                         bool aHasMute, bool aMute);
    void OnVolumePropertyChanged();
    void OnSubnetChanged(TIpAddress aNewAdapter);
    void SyncDeviceVolumeState(Device& aDev, const std::string& aUdn);
    void ApplyActive(Device& aDev, const std::string& aUdn, bool aActive);
    void DropUnsentAudio(Device& aDev, const std::string& aUdn);
    void WorkerLoop();

    OhNetRuntime& iOhNet;
    PipeWireRuntime& iPipeWire;

    std::mutex iMutex;
    std::map<std::string, std::shared_ptr<Device>> iDevices;
    uint32_t iNextChannel = 0;
    OpenHome::Net::CpDeviceList* iList = nullptr;

    std::deque<WorkItem> iWorkQueue;
    std::condition_variable iWorkCv;
    bool iWorkerStop = false;
    std::thread iWorker;
};
