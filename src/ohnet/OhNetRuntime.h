#pragma once
// Owns the ohNet UPnP stack: the Library, the chosen network subnet/adapter,
// and the device (DvStack) + control-point (CpStack) stacks. Mirrors the init
// sequence used by ohSongcast's WavSender.

#include <functional>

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

    // Initialises the stack and auto-selects the first physical, connected
    // adapter (determined via /sys/class/net).  Virtual adapters (TUN/TAP,
    // WireGuard, Tailscale, IPsec, loopback, bridges, …) are skipped.
    //
    // Set the environment variable OHP_SUBNET=<dotted-quad> to pin a specific
    // subnet/adapter; when set the physical-adapter filter is bypassed so any
    // adapter that matches the subnet or adapter address is accepted.
    //
    // Returns false on failure.
    bool Start();
    void Stop();

    OpenHome::Environment& Env();
    OpenHome::Net::CpStack* Cp() const { return iCpStack; }
    OpenHome::Net::DvStack* Dv() const { return iDvStack; }

    TIpAddress Subnet() const { return iSubnet; }
    TIpAddress Adapter() const { return iAdapter; }

    // Register a callback invoked (on an ohNet thread) whenever the selected
    // network adapter changes — e.g. the active interface is removed and a
    // different one is chosen.  The argument is the new adapter IP address.
    void SetSubnetChangedCallback(std::function<void(TIpAddress)> aCb);

private:
    // Re-evaluate the subnet list and pick the best adapter.  Returns the
    // chosen adapter address, or 0 if none is suitable.
    TIpAddress SelectBestAdapter();

    // ohNet subnet-list-changed trampoline.
    void SubnetListChanged();

    OpenHome::Net::Library* iLib = nullptr;
    OpenHome::Net::CpStack* iCpStack = nullptr;
    OpenHome::Net::DvStack* iDvStack = nullptr;
    TIpAddress iSubnet = {};
    TIpAddress iAdapter = {};
    bool iStarted = false;
    std::function<void(TIpAddress)> iSubnetChangedCb;
};
