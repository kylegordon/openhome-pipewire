#include "Controller.h"

#include "Helpers.h"
#include "Log.h"
#include "SenderPump.h"
#include "VolumeMap.h"
#include "ohnet/OhNetHelpers.h"
#include "ohnet/OhNetRuntime.h"
#include "ohnet/SongcastSender.h"
#include "pipewire/AudioRing.h"
#include "pipewire/PipeWireRuntime.h"
#include "pipewire/SinkNode.h"

#include <chrono>
#include <cmath>
#include <thread>
#include <utility>
#include <vector>

#include <OpenHome/Buffer.h>
#include <OpenHome/Net/Core/CpDevice.h>
#include <OpenHome/Net/Core/CpDeviceUpnp.h>
#include <OpenHome/Net/Core/FunctorCpDevice.h>
#include <OpenHome/Net/Core/CpAvOpenhomeOrgProduct1.h>
#include <OpenHome/Net/Core/CpAvOpenhomeOrgReceiver1.h>
#include <OpenHome/Net/Core/CpAvOpenhomeOrgVolume1.h>

using namespace OpenHome;
using namespace OpenHome::Net;

namespace {
constexpr uint32_t kRate = 48000;
constexpr uint32_t kChannels = 2;
constexpr uint32_t kBitDepth = 16;
constexpr uint32_t kSampleBytes = kBitDepth / 8;
constexpr TUint kDefaultVolumeMax = 80;
constexpr TUint kDefaultVolume = 30;

int FindReceiverSourceIndex(CpProxyAvOpenhomeOrgProduct1& aProduct)
{
    TUint count = 0;
    aProduct.SyncSourceCount(count);
    std::vector<std::pair<std::string, std::string>> sources;
    for (TUint i = 0; i < count; i++) {
        Brh systemName, type, name;
        TBool visible = false; // out-param required by SyncSource; ignored
        aProduct.SyncSource(i, systemName, type, name, visible);
        sources.emplace_back(ToStd(type), ToStd(name));
    }
    const int index = SelectReceiverIndex(sources);
    if (index < 0) {
        std::string list;
        for (const auto& src : sources) {
            list += (list.empty() ? "" : ", ") + src.first + "/" + src.second;
        }
        LOG_WARN("controller: no Receiver source among %u sources: %s", count, list.c_str());
    }
    return index;
}
} // namespace

Controller::Device::~Device()
{
    Shutdown();
}

void Controller::Device::Shutdown()
{
    std::lock_guard<std::mutex> lock(iControl);
    // The pump reads the sink's ring and writes to the sender, so it goes
    // first; the sender's DvDevice goes last.
    iPump.reset();
    iSink.reset();
    iVolume.reset();
    iReceiver.reset();
    iProduct.reset();
    iSender.reset();
    if (iDevice != nullptr) {
        iDevice->RemoveRef();
        iDevice = nullptr;
    }
}

Controller::Controller(OhNetRuntime& aOhNet, PipeWireRuntime& aPipeWire)
    : iOhNet(aOhNet), iPipeWire(aPipeWire)
{
}

Controller::~Controller()
{
    Stop();
}

void Controller::Start()
{
    LOG_INFO("controller: discovering OpenHome Receiver devices");
    iOhNet.SetSubnetChangedCallback([this](TIpAddress a) { OnSubnetChanged(a); });
    iWorker = std::thread(&Controller::WorkerLoop, this);
    iList = new CpDeviceListUpnpServiceType(
        *iOhNet.Cp(), Brn("av.openhome.org"), Brn("Receiver"), 1,
        MakeFunctorCpDevice(*this, &Controller::Added),
        MakeFunctorCpDevice(*this, &Controller::Removed));
}

void Controller::Stop()
{
    delete iList;
    iList = nullptr;

    {
        std::lock_guard<std::mutex> lock(iMutex);
        iWorkerStop = true;
    }
    iWorkCv.notify_one();
    if (iWorker.joinable()) {
        iWorker.join();
    }

    std::vector<std::shared_ptr<Device>> devs;
    {
        std::lock_guard<std::mutex> lock(iMutex);
        for (auto& [udn, dev] : iDevices) {
            devs.push_back(dev);
        }
        iDevices.clear();
    }

    for (auto& dev : devs) {
        dev->Shutdown();
    }
}

void Controller::Added(CpDevice& aDevice)
{
    const std::string udn = ToStd(aDevice.Udn());
    std::string friendly;
    Brh value;
    if (aDevice.GetAttribute("Upnp.FriendlyName", value) && value.Bytes() > 0) {
        friendly = ToStd(value);
    } else {
        friendly = udn;
    }
    LOG_INFO("controller: + device %s (\"%s\")", udn.c_str(), friendly.c_str());

    {
        std::lock_guard<std::mutex> lock(iMutex);
        if (iDevices.count(udn) != 0) {
            LOG_WARN("controller: %s is already known; ignoring duplicate", udn.c_str());
            return;
        }
    }

    auto dev = std::make_shared<Device>();
    aDevice.AddRef();
    dev->iDevice = &aDevice; // ~Device releases the ref on every exit path

    uint32_t channel;
    {
        std::lock_guard<std::mutex> lock(iMutex);
        channel = ++iNextChannel;
    }

    // ohNet's device-list thread swallows exceptions without a daemon log.
    try {
        dev->iSender = std::make_unique<SongcastSender>(iOhNet, Sanitise(udn), friendly, channel);
        dev->iProduct = std::make_unique<CpProxyAvOpenhomeOrgProduct1>(aDevice);
        dev->iReceiver = std::make_unique<CpProxyAvOpenhomeOrgReceiver1>(aDevice);
        dev->iVolume = std::make_unique<CpProxyAvOpenhomeOrgVolume1>(aDevice);
    } catch (OpenHome::Exception& e) {
        LOG_ERR("controller: failed to set up %s: %s", udn.c_str(), e.Message());
        return;
    }
    dev->iSink = std::make_unique<SinkNode>(iPipeWire, NodeName(udn), friendly);
    dev->iPump = std::make_unique<SenderPump>(dev->iSink->Ring(), *dev->iSender, kSampleBytes);

    dev->iSink->SetActiveCallback([this, udn](bool a) { OnActive(udn, a); });
    dev->iSink->SetVolumeCallback(
        [this, udn](bool hasVol, float v, bool hasMute, bool m) {
            OnVolumeChanged(udn, hasVol, v, hasMute, m);
        });
    // Read the device volume before the sink exists: these calls block, and
    // the worker must not wait on them once the device is in the map. If
    // querying fails, default to a safe 30/80 instead of full scale.
    TUint currentVol = kDefaultVolume;
    TBool currentMute = false;
    try {
        TUint volMax = kDefaultVolumeMax;
        TUint volUnity = 0;
        TUint volSteps = 0;
        TUint milliDbPerStep = 0;
        TUint balMax = 0;
        TUint fadeMax = 0;
        dev->iVolume->SyncCharacteristics(
            volMax, volUnity, volSteps, milliDbPerStep, balMax, fadeMax);
        dev->iVolumeHardMax = (volMax > 0) ? volMax : kDefaultVolumeMax;

        TUint volLimit = dev->iVolumeHardMax;
        dev->iVolume->SyncVolumeLimit(volLimit);
        dev->iVolumeLimit = (volLimit > 0) ? volLimit : dev->iVolumeHardMax;

        dev->iVolumeMax = std::min(dev->iVolumeHardMax, dev->iVolumeLimit);
        if (dev->iVolumeMax == 0) {
            dev->iVolumeMax = kDefaultVolumeMax;
        }
        dev->iVolume->SyncVolume(currentVol);
        dev->iVolume->SyncMute(currentMute);
    } catch (OpenHome::Exception& e) {
        LOG_WARN("controller: initial volume query failed for %s: %s; using default %u/%u",
                 udn.c_str(), e.Message(), kDefaultVolume, kDefaultVolumeMax);
        dev->iVolumeMax = kDefaultVolumeMax;
        currentVol = kDefaultVolume;
        currentMute = false;
    }

    // PipeWire can route audio to the sink as soon as it exists, so the worker
    // has to be able to find the device first. iControl keeps the worker off
    // it until setup is finished.
    std::unique_lock<std::mutex> control(dev->iControl);
    {
        std::lock_guard<std::mutex> lock(iMutex);
        if (!iDevices.emplace(udn, dev).second) {
            LOG_WARN("controller: %s is already known; ignoring duplicate", udn.c_str());
            return;
        }
    }
    if (!dev->iSink->Create()) {
        LOG_ERR("controller: failed to create sink for %s", udn.c_str());
        std::lock_guard<std::mutex> lock(iMutex);
        iDevices.erase(udn);
        return;
    }

    {
        const float perceptual = static_cast<float>(currentVol) /
                                 static_cast<float>(dev->iVolumeMax);
        LOG_INFO("controller: volume caps for %s -> hard_max=%u soft_limit=%u effective_max=%u start_volume=%u mute=%d",
                 udn.c_str(), dev->iVolumeHardMax, dev->iVolumeLimit, dev->iVolumeMax,
                 currentVol, static_cast<int>(currentMute));
        PipeWireRuntime::Locked locked(iPipeWire);
        dev->iSink->SetVolumeProps(PerceptualToLinear(perceptual), static_cast<bool>(currentMute));
    }

    // Subscribe for live device-side updates so external Linn/OpenHome control
    // apps are reflected back into the desktop slider/mute state.
    try {
        Functor f = MakeFunctor(*this, &Controller::OnVolumePropertyChanged);
        dev->iVolume->SetPropertyVolumeChanged(f);
        dev->iVolume->SetPropertyMuteChanged(f);
        dev->iVolume->SetPropertyVolumeLimitChanged(f);
        dev->iVolume->Subscribe();
    } catch (OpenHome::Exception& e) {
        LOG_WARN("controller: volume subscription failed for %s: %s", udn.c_str(), e.Message());
    }
    dev->iRelayVolume = true;
}

void Controller::Removed(CpDevice& aDevice)
{
    const std::string udn = ToStd(aDevice.Udn());
    LOG_INFO("controller: - device %s", udn.c_str());

    std::shared_ptr<Device> dev;
    {
        std::lock_guard<std::mutex> lock(iMutex);
        auto it = iDevices.find(udn);
        if (it == iDevices.end()) {
            return;
        }
        dev = it->second;
        iDevices.erase(it);
    }
    // Waits for any control call the worker has in flight on this device, so
    // the sink and sender are gone before ohNet can re-add the same UDN.
    dev->Shutdown();
}

void Controller::OnActive(const std::string& aUdn, bool aActive)
{
    LOG_INFO("controller: OnActive udn=%s active=%d", aUdn.c_str(), aActive);
    {
        std::lock_guard<std::mutex> lock(iMutex);
        // Replace any pending activation item for the same device. This avoids
        // queue growth and stale debounce work when PipeWire rapidly flips
        // streaming/paused during volume-key events.
        for (auto it = iWorkQueue.begin(); it != iWorkQueue.end(); ) {
            const bool isActivation =
                (it->kind == WorkItem::Kind::kActivate || it->kind == WorkItem::Kind::kDeactivate);
            if (isActivation && it->udn == aUdn) {
                it = iWorkQueue.erase(it);
            } else {
                ++it;
            }
        }
        WorkItem item;
        item.udn = aUdn;
        item.kind = aActive ? WorkItem::Kind::kActivate : WorkItem::Kind::kDeactivate;
        iWorkQueue.push_back(std::move(item));
    }
    iWorkCv.notify_one();
}

void Controller::OnVolumeChanged(const std::string& aUdn, bool aHasVolume, float aVolume,
                                 bool aHasMute, bool aMute)
{
    {
        std::lock_guard<std::mutex> lock(iMutex);
        // Until Added has pushed the device level to the sink, what PipeWire
        // reports is the sink's own starting or restored volume. Relaying
        // that could set the device to full volume.
        auto it = iDevices.find(aUdn);
        if (it == iDevices.end()) {
            return;
        }
        if (!it->second->iRelayVolume.load()) {
            // The sink asks the session manager not to restore props, so
            // this is not expected; it usually means the request was ignored.
            LOG_WARN("controller: ignored PipeWire volume for %s before device sync", aUdn.c_str());
            return;
        }
        if (aHasVolume) {
            WorkItem volItem;
            volItem.udn = aUdn;
            volItem.kind = WorkItem::Kind::kSetVolume;
            volItem.volume = LinearToPerceptual(aVolume);
            iWorkQueue.push_back(std::move(volItem));
        }
        if (aHasMute) {
            WorkItem muteItem;
            muteItem.udn = aUdn;
            muteItem.kind = WorkItem::Kind::kSetMute;
            muteItem.mute = aMute;
            iWorkQueue.push_back(std::move(muteItem));
        }
    }
    iWorkCv.notify_one();
}

void Controller::OnVolumePropertyChanged()
{
    {
        std::lock_guard<std::mutex> lock(iMutex);
        for (const auto& q : iWorkQueue) {
            if (q.kind == WorkItem::Kind::kSyncAllDeviceVolumeState) {
                return; // coalesce repeated property notifications
            }
        }
        WorkItem item;
        item.kind = WorkItem::Kind::kSyncAllDeviceVolumeState;
        iWorkQueue.push_back(std::move(item));
    }
    iWorkCv.notify_one();
}

void Controller::SyncDeviceVolumeState(Device& aDev, const std::string& aUdn)
{
    std::lock_guard<std::mutex> lock(aDev.iControl);
    if (aDev.iVolume == nullptr || aDev.iSink == nullptr) {
        return;
    }
    try {
        TUint hardMax = 0;
        TUint volume = 0;
        TBool mute = false;

        // Prefer evented properties; fall back to sync actions if needed.
        try {
            aDev.iVolume->PropertyVolumeMax(hardMax);
            aDev.iVolume->PropertyVolume(volume);
            aDev.iVolume->PropertyMute(mute);
            aDev.iVolume->PropertyVolumeLimit(aDev.iVolumeLimit);
        } catch (OpenHome::Exception&) {
            TUint volUnity = 0;
            TUint volSteps = 0;
            TUint milliDbPerStep = 0;
            TUint balMax = 0;
            TUint fadeMax = 0;
            aDev.iVolume->SyncCharacteristics(
                hardMax, volUnity, volSteps, milliDbPerStep, balMax, fadeMax);
            aDev.iVolume->SyncVolume(volume);
            aDev.iVolume->SyncMute(mute);
            aDev.iVolume->SyncVolumeLimit(aDev.iVolumeLimit);
        }

        aDev.iVolumeHardMax = (hardMax > 0) ? hardMax : aDev.iVolumeHardMax;
        if (aDev.iVolumeLimit == 0) {
            aDev.iVolumeLimit = aDev.iVolumeHardMax;
        }
        aDev.iVolumeMax = std::min(aDev.iVolumeHardMax, aDev.iVolumeLimit);
        if (aDev.iVolumeMax == 0) {
            aDev.iVolumeMax = kDefaultVolumeMax;
        }

        const TUint clampedVolume = std::min(volume, aDev.iVolumeMax);
        const float perceptual = static_cast<float>(clampedVolume) /
                                 static_cast<float>(aDev.iVolumeMax);

        PipeWireRuntime::Locked locked(iPipeWire);
        aDev.iSink->SetVolumeProps(PerceptualToLinear(perceptual), static_cast<bool>(mute));
        LOG_INFO("controller: synced device volume for %s -> vol=%u limit=%u max=%u mute=%d",
                 aUdn.c_str(), clampedVolume, aDev.iVolumeLimit, aDev.iVolumeMax,
                 static_cast<int>(mute));
    } catch (OpenHome::Exception& e) {
        LOG_WARN("controller: sync device volume failed for %s: %s", aUdn.c_str(), e.Message());
    }
}

void Controller::OnSubnetChanged(TIpAddress aNewAdapter)
{
    LOG_INFO("controller: network adapter changed to %s, scheduling sender rebind",
             DottedQuad(aNewAdapter).c_str());
    {
        std::lock_guard<std::mutex> lock(iMutex);
        for (auto it = iWorkQueue.begin(); it != iWorkQueue.end(); ) {
            if (it->kind == WorkItem::Kind::kRebindAllSenders) {
                it = iWorkQueue.erase(it);
            } else {
                ++it;
            }
        }
        WorkItem item;
        item.kind = WorkItem::Kind::kRebindAllSenders;
        item.adapter = aNewAdapter;
        iWorkQueue.push_back(std::move(item));
    }
    iWorkCv.notify_one();
}

// Audio the sink buffered for a stream that is not being sent would otherwise
// be the first thing the device hears next time. Caller holds iControl; the
// pump is the ring's only other reader and is stopped whenever the device is
// not streaming. If the sink is active again already, what is in the ring is
// the start of the next stream and is kept.
void Controller::DropUnsentAudio(Device& aDev, const std::string& aUdn)
{
    if (!aDev.iStreamingToDevice && aDev.iSink != nullptr && !aDev.iSink->IsActive()) {
        const uint32_t dropped = aDev.iSink->Ring().Drop();
        if (dropped > 0) {
            LOG_INFO("controller: %s discarded %u bytes of unsent audio", aUdn.c_str(), dropped);
        }
    }
}

void Controller::ApplyActive(Device& aDev, const std::string& aUdn, bool aActive)
{
    std::lock_guard<std::mutex> lock(aDev.iControl);
    if (aDev.iSink == nullptr || aDev.iSender == nullptr || aDev.iPump == nullptr) {
        return; // removed while the item was queued
    }
    if (aActive && !aDev.iSink->IsActive()) {
        LOG_INFO("controller: debounce: sink no longer active, skipping activation");
        DropUnsentAudio(aDev, aUdn);
        return;
    }
    // Queued items for a device replace each other, so the one that arrives
    // can ask for the state the device is already in. Re-sending
    // Stop/SetSender/Play would interrupt playback, and a Stop for a stream
    // that never started would stop whatever else the device is playing.
    // An activation whose SetSender/Play failed is retried.
    const bool alreadyThere = aActive ? (aDev.iStreamingToDevice && aDev.iReceiverPlaying)
                                      : !aDev.iStreamingToDevice;
    if (alreadyThere) {
        LOG_INFO("controller: %s already %s, nothing to do", aUdn.c_str(),
                 aActive ? "streaming" : "stopped");
        DropUnsentAudio(aDev, aUdn);
        return;
    }
    aDev.iStreamingToDevice = aActive;
    aDev.iReceiverPlaying = false;
    if (aActive) {
        LOG_INFO("controller: sink active -> start streaming");
        aDev.iSender->SetAudioFormat(kRate, kChannels, kBitDepth);
        aDev.iSender->SetTrack("openhome-pipewire", "");
        aDev.iPump->Start();

        if (aDev.iReceiver != nullptr && aDev.iProduct != nullptr) {
            const std::string uri = aDev.iSender->SenderUri();
            const std::string meta = aDev.iSender->SenderMetadata();
            LOG_INFO("controller: SetSender uri=\"%s\"", uri.c_str());
            // A failed source switch doesn't block Play: some firmware
            // switches to the Receiver source on Play by itself.
            int srcIdx = -1;
            try {
                srcIdx = FindReceiverSourceIndex(*aDev.iProduct);
            } catch (Exception& e) {
                LOG_WARN("controller: source lookup failed: %s", e.Message());
            }
            if (srcIdx >= 0) {
                try {
                    LOG_INFO("controller: switching Product to Receiver source (index %d)", srcIdx);
                    aDev.iProduct->SyncSetSourceIndex(static_cast<TUint>(srcIdx));
                } catch (Exception& e) {
                    LOG_WARN("controller: SetSourceIndex(%d) failed: %s", srcIdx, e.Message());
                }
            }
            bool playing = false;
            try {
                aDev.iReceiver->SyncStop();
                aDev.iReceiver->SyncSetSender(Brn(uri.c_str()), Brn(meta.c_str()));
                aDev.iReceiver->SyncPlay();
                LOG_INFO("controller: SetSender + Play succeeded");
                playing = true;
            } catch (Exception& e) {
                LOG_ERR("controller: SetSender/Play failed: %s", e.Message());
            }
            aDev.iReceiverPlaying = playing;
            // Receiver TransportState alone doesn't prove the device is on
            // the Receiver source, so read the Product source back too.
            if (playing) {
                try {
                    std::this_thread::sleep_for(std::chrono::seconds(1));
                    Brh transportState;
                    aDev.iReceiver->SyncTransportState(transportState);
                    const std::string state = ToStd(transportState);
                    if (state == "Playing") {
                        LOG_INFO("controller: Receiver TransportState = \"%s\"", state.c_str());
                    } else {
                        LOG_WARN("controller: Receiver TransportState = \"%s\"", state.c_str());
                    }
                    TUint current = 0;
                    aDev.iProduct->SyncSourceIndex(current);
                    if (srcIdx < 0 || current != static_cast<TUint>(srcIdx)) {
                        LOG_WARN("controller: Product source is %u, expected Receiver %d",
                                 current, srcIdx);
                    }
                } catch (Exception& e) {
                    LOG_WARN("controller: post-Play status check failed: %s", e.Message());
                }
            }
        } else {
            aDev.iReceiverPlaying = true; // nothing to tell
            if (aDev.iReceiver == nullptr) {
                LOG_INFO("controller: no receiver proxy (test sink?)");
            }
        }
    } else {
        LOG_INFO("controller: sink idle -> stop streaming");
        if (aDev.iReceiver != nullptr) {
            try {
                aDev.iReceiver->SyncStop();
            } catch (Exception& e) {
                LOG_ERR("controller: Stop failed: %s", e.Message());
            }
        }
        aDev.iPump->Stop();
        DropUnsentAudio(aDev, aUdn);
    }
}

void Controller::WorkerLoop()
{
    while (true) {
        WorkItem item;
        {
            std::unique_lock<std::mutex> lock(iMutex);
            iWorkCv.wait(lock, [this]() { return iWorkerStop || !iWorkQueue.empty(); });
            if (iWorkerStop) {
                return;
            }
            item = std::move(iWorkQueue.front());
            iWorkQueue.pop_front();
        }

        if (item.kind == WorkItem::Kind::kSyncAllDeviceVolumeState) {
            std::vector<std::pair<std::string, std::shared_ptr<Device>>> devices;
            {
                std::lock_guard<std::mutex> lock(iMutex);
                devices.reserve(iDevices.size());
                for (auto& [udn, dev] : iDevices) {
                    devices.emplace_back(udn, dev);
                }
            }
            for (auto& [udn, dev] : devices) {
                SyncDeviceVolumeState(*dev, udn);
            }
            continue;
        }

        if (item.kind == WorkItem::Kind::kRebindAllSenders) {
            std::vector<std::pair<std::string, std::shared_ptr<Device>>> devices;
            {
                std::lock_guard<std::mutex> lock(iMutex);
                devices.reserve(iDevices.size());
                for (auto& [udn, dev] : iDevices) {
                    devices.emplace_back(udn, dev);
                }
            }
            for (auto& [udn, dev] : devices) {
                std::lock_guard<std::mutex> lock(dev->iControl);
                if (!dev->iSender) {
                    continue;
                }
                // The sender URI can change with the adapter, so the next
                // activation has to send it again.
                dev->iReceiverPlaying = false;
                try {
                    dev->iSender->SetInterface(item.adapter);
                } catch (OpenHome::Exception& e) {
                    LOG_WARN("controller: SetInterface failed for %s: %s", udn.c_str(), e.Message());
                }
            }
            continue;
        }

        // Volume / mute work items: relay directly to the device.
        if (item.kind == WorkItem::Kind::kSetVolume || item.kind == WorkItem::Kind::kSetMute) {
            std::shared_ptr<Device> dev;
            {
                std::lock_guard<std::mutex> lock(iMutex);
                auto it = iDevices.find(item.udn);
                if (it == iDevices.end()) continue;
                dev = it->second;
            }
            std::lock_guard<std::mutex> lock(dev->iControl);
            if (dev->iVolume == nullptr) continue;
            try {
                if (item.kind == WorkItem::Kind::kSetVolume) {
                    const float p = Clamp01(item.volume);
                    const TUint devVol = static_cast<TUint>(
                        p * static_cast<float>(dev->iVolumeMax) + 0.5f);
                    LOG_INFO("controller: SetVolume %u (perceptual=%.2f max=%u)",
                             devVol, p, dev->iVolumeMax);
                    dev->iVolume->SyncSetVolume(devVol);
                } else {
                    LOG_INFO("controller: SetMute %d", static_cast<int>(item.mute));
                    dev->iVolume->SyncSetMute(static_cast<TBool>(item.mute));
                }
            } catch (OpenHome::Exception& e) {
                LOG_WARN("controller: volume command failed: %s", e.Message());
            }
            continue;
        }

        // Activation / deactivation work items.
        const bool activating = (item.kind == WorkItem::Kind::kActivate);
        if (activating) {
            {
                std::unique_lock<std::mutex> lock(iMutex);
                const bool wokeEarly = iWorkCv.wait_for(
                    lock, std::chrono::milliseconds(600),
                    [this]() {
                        if (iWorkerStop) {
                            return true;
                        }
                        for (const auto& q : iWorkQueue) {
                            if (q.kind == WorkItem::Kind::kSetVolume ||
                                q.kind == WorkItem::Kind::kSetMute ||
                                q.kind == WorkItem::Kind::kSyncAllDeviceVolumeState) {
                                return true;
                            }
                        }
                        return false;
                    });
                if (iWorkerStop) {
                    return;
                }
                if (wokeEarly) {
                    // Let urgent volume/property work run first; retry this
                    // activation later if still relevant.
                    iWorkQueue.push_back(std::move(item));
                    continue;
                }
            }
        }

        std::shared_ptr<Device> dev;
        {
            std::lock_guard<std::mutex> lock(iMutex);
            auto it = iDevices.find(item.udn);
            if (it == iDevices.end()) {
                continue;
            }
            dev = it->second;
        }
        ApplyActive(*dev, item.udn, activating);
    }
}

void Controller::CreateTestSink()
{
    LOG_INFO("controller: creating test sink (OHP_TEST_SINK)");
    auto dev = std::make_shared<Device>();
    dev->iSender = std::make_unique<SongcastSender>(iOhNet, "test", "Songcast Test Sink", 0);
    dev->iSink = std::make_unique<SinkNode>(iPipeWire, "openhome.test", "Songcast Test Sink");
    dev->iPump = std::make_unique<SenderPump>(dev->iSink->Ring(), *dev->iSender, kSampleBytes);

    const std::string udn = "__test__";
    dev->iSink->SetActiveCallback([this, udn](bool a) { OnActive(udn, a); });

    // In the map before Create, as in Added.
    std::unique_lock<std::mutex> control(dev->iControl);
    {
        std::lock_guard<std::mutex> lock(iMutex);
        if (!iDevices.emplace(udn, dev).second) {
            LOG_WARN("controller: test sink already exists");
            return;
        }
    }
    if (!dev->iSink->Create()) {
        LOG_ERR("controller: failed to create test sink");
        std::lock_guard<std::mutex> lock(iMutex);
        iDevices.erase(udn);
    }
}
