#pragma once
// Owns the ohNet UPnP stack: the Library, the chosen network subnet/adapter,
// and the device (DvStack) + control-point (CpStack) stacks. Mirrors the init
// sequence used by ohSongcast's WavSender.

#include <cstdint>
#include <functional>
#include <mutex>

#include <OpenHome/OhNetTypes.h>
#include <OpenHome/Functor.h>

namespace OpenHome {
class Environment;
namespace Net {
class Library;
class CpStack;
class DvStack;
}
}

class OhNetRuntime {
public:
    OhNetRuntime() = default;
    ~OhNetRuntime();

    OhNetRuntime(const OhNetRuntime&) = delete;
    OhNetRuntime& operator=(const OhNetRuntime&) = delete;

    // Initialises the stack and selects a network adapter (see SelectAdapter
    // in AdapterSelect.h): the first physical, connected adapter, or failing
    // that the first bridge/bond/VLAN that sits on one. Purely virtual
    // adapters (TUN/TAP, WireGuard, Tailscale, loopback, container bridges)
    // are skipped.
    //
    // Set the environment variable OHP_SUBNET=<dotted-quad> to pin a specific
    // subnet/adapter; when set the filter is bypassed so any adapter that
    // matches the subnet or adapter address is accepted.
    //
    // Returns false on failure, with the stack closed again.
    bool Start();
    void Stop();

    OpenHome::Environment& Env();
    OpenHome::Net::CpStack* Cp() const { return iCpStack; }
    OpenHome::Net::DvStack* Dv() const { return iDvStack; }

    // Safe from any thread: the selection changes on an ohNet thread.
    TIpAddress Subnet() const;
    TIpAddress Adapter() const;

    // Register a callback invoked (on an ohNet thread) whenever the selected
    // network adapter changes — e.g. the active interface is removed and a
    // different one is chosen — or comes back after an outage at the same
    // address.  The argument is the adapter IP address to use.
    void SetSubnetChangedCallback(std::function<void(TIpAddress)> aCb);

private:
    // Read the subnet list, log it, and pick an adapter. Returns false if
    // none is suitable.
    bool ChooseAdapter(OpenHome::Net::Library& aLib, TIpAddress& aAdapter,
                       TIpAddress& aSubnet);

    // ohNet subnet-list-changed trampoline.
    void SubnetListChanged();

    OpenHome::Net::Library* iLib = nullptr;
    OpenHome::Net::CpStack* iCpStack = nullptr;
    OpenHome::Net::DvStack* iDvStack = nullptr;
    bool iHavePinned = false; // OHP_SUBNET, read once in Start()
    uint32_t iPinned = 0;

    // Held for the whole of SubnetListChanged(); Stop() takes it to wait for
    // a call in progress before deleting the Library.
    std::mutex iCallbackLock;
    bool iAdapterLost = false; // last selection found nothing; guarded by iCallbackLock

    // Guards the fields below, which the ohNet notifier thread shares with
    // the threads that start, stop and query the runtime. Never held across
    // a call into ohNet or the callback.
    mutable std::mutex iLock;
    TIpAddress iSubnet = {};
    TIpAddress iAdapter = {};
    bool iStarting = false; // inside Start(), before the stacks are up
    bool iStarted = false;
    bool iPendingChange = false; // subnet list changed before Start() finished
    std::function<void(TIpAddress)> iSubnetChangedCb;
};
