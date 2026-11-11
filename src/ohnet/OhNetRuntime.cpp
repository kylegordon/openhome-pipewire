#include "ohnet/OhNetRuntime.h"

#include <cstdlib>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <vector>

#include <OpenHome/Net/Core/OhNet.h>
#include <OpenHome/Functor.h>
#include <OpenHome/Private/TIpAddressUtils.h>

// Local headers after ohNet to ensure our LOG_INFO macro wins over ohNet's Debug.h.
#include "Helpers.h"
#include "ohnet/OhNetHelpers.h"
#include "Log.h"

using namespace OpenHome;
using namespace OpenHome::Net;

// Returns true if the interface name corresponds to a physical (non-virtual)
// network adapter that has an active link.  Virtual devices (loopback, TUN/TAP,
// WireGuard, Tailscale, IPsec virtual, bridges, VLANs, etc.) are excluded.
//
// Detection strategy:
//   /sys/class/net/<name>/device   – symlink present only for adapters backed by
//                                    a real bus device (PCI, USB, SDIO).
//   /sys/class/net/<name>/operstate – must contain "up" (carrier up).
static bool IsPhysicalAndUp(const char* aName)
{
    std::string base("/sys/class/net/");
    base += aName;

    // Physical adapters have a "device" symlink to their bus device.
    struct stat st{};
    std::string devicePath = base + "/device";
    if (lstat(devicePath.c_str(), &st) != 0) {
        return false; // virtual / loopback / bridge
    }

    // Ignore adapters that are not operationally up (disconnected cable, etc.).
    std::ifstream opf(base + "/operstate");
    if (!opf.is_open()) {
        return false;
    }
    std::string state;
    opf >> state;
    return state == "up";
}

// Parse a dotted-quad string into ohNet's TIpAddress layout (first octet in
// the low byte, as NetworkAdapter::Subnet() returns it).
static bool ParseDottedQuad(const char* s, TIpAddress& out)
{
    unsigned a, b, c, d;
    if (sscanf(s, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) {
        return false;
    }
    if (a > 255 || b > 255 || c > 255 || d > 255) {
        return false;
    }
    out = {};
    out.iFamily = kFamilyV4;
    out.iV4 = static_cast<uint32_t>(a | (b << 8) | (c << 16) | (d << 24));
    return true;
}

OhNetRuntime::~OhNetRuntime()
{
    Stop();
}

TIpAddress OhNetRuntime::SelectBestAdapter()
{
    std::vector<NetworkAdapter*>* subnetList = iLib->CreateSubnetList();

    const char* wantSubnet = getenv("OHP_SUBNET");
    TIpAddress wantAddr = {};
    if (wantSubnet != nullptr) {
        if (!ParseDottedQuad(wantSubnet, wantAddr)) {
            LOG_ERR("ohnet: OHP_SUBNET '%s' is not a valid dotted-quad", wantSubnet);
            Library::DestroySubnetList(subnetList);
            return kIpAddressV4AllAdapters;
        }
    }

    NetworkAdapter* chosen = nullptr;
    for (size_t i = 0; i < subnetList->size(); ++i) {
        NetworkAdapter* a = (*subnetList)[i];
        if (wantSubnet != nullptr) {
            if (TIpAddressUtils::Equals(a->Subnet(), wantAddr) ||
                TIpAddressUtils::Equals(a->Address(), wantAddr)) {
                chosen = a;
                break;
            }
        } else {
            if (IsPhysicalAndUp(a->Name())) {
                chosen = a;
                break;
            }
        }
    }

    TIpAddress result = chosen ? chosen->Address() : kIpAddressV4AllAdapters;
    Library::DestroySubnetList(subnetList);
    return result;
}

void OhNetRuntime::SubnetListChanged()
{
    LOG_INFO("ohnet: subnet list changed, re-selecting adapter");
    TIpAddress newAdapter = SelectBestAdapter();
    if (TIpAddressUtils::IsZero(newAdapter)) {
        LOG_WARN("ohnet: no usable adapter after subnet change");
        return;
    }
    if (TIpAddressUtils::Equals(newAdapter, iAdapter)) {
        LOG_INFO("ohnet: adapter unchanged (%s)", DottedQuad(iAdapter).c_str());
        return;
    }

    // Look up the subnet for the new adapter.
    std::vector<NetworkAdapter*>* subnetList = iLib->CreateSubnetList();
    TIpAddress newSubnet = {};
    for (size_t i = 0; i < subnetList->size(); ++i) {
        NetworkAdapter* a = (*subnetList)[i];
        if (TIpAddressUtils::Equals(a->Address(), newAdapter)) {
            newSubnet = a->Subnet();
            break;
        }
    }
    Library::DestroySubnetList(subnetList);

    iAdapter = newAdapter;
    iSubnet = newSubnet;
    iLib->SetCurrentSubnet(iSubnet);
    LOG_INFO("ohnet: switched to adapter %s  subnet %s",
             DottedQuad(iAdapter).c_str(), DottedQuad(iSubnet).c_str());

    if (iSubnetChangedCb) {
        iSubnetChangedCb(iAdapter);
    }
}

void OhNetRuntime::SetSubnetChangedCallback(std::function<void(TIpAddress)> aCb)
{
    iSubnetChangedCb = std::move(aCb);
}

bool OhNetRuntime::Start()
{
    InitialisationParams* initParams = InitialisationParams::Create();
    initParams->SetSubnetListChangedListener(
        MakeFunctor(*this, &OhNetRuntime::SubnetListChanged));

    iLib = new Library(initParams);

    std::vector<NetworkAdapter*>* subnetList = iLib->CreateSubnetList();
    LOG_INFO("ohnet: %zu network adapter(s) found", subnetList->size());

    // Log all adapters for diagnostics.
    for (size_t i = 0; i < subnetList->size(); ++i) {
        NetworkAdapter* a = (*subnetList)[i];
        std::string addr = DottedQuad(a->Address());
        std::string snet = DottedQuad(a->Subnet());
        bool phys = IsPhysicalAndUp(a->Name());
        LOG_INFO("  [%zu] %-15s subnet %-15s  %-12s  %s",
                 i, addr.c_str(), snet.c_str(),
                 phys ? "physical/up" : "virtual/down",
                 a->Name());
    }

    // If OHP_SUBNET is set, match by subnet address; skip the physical filter
    // so the user can force any adapter.
    const char* wantSubnet = getenv("OHP_SUBNET");
    TIpAddress wantAddr = {};
    if (wantSubnet != nullptr) {
        if (!ParseDottedQuad(wantSubnet, wantAddr)) {
            LOG_ERR("ohnet: OHP_SUBNET '%s' is not a valid dotted-quad", wantSubnet);
            Library::DestroySubnetList(subnetList);
            return false;
        }
    }

    NetworkAdapter* chosen = nullptr;
    for (size_t i = 0; i < subnetList->size(); ++i) {
        NetworkAdapter* a = (*subnetList)[i];
        if (wantSubnet != nullptr) {
            // Manual selection: match subnet or adapter address.
            if (TIpAddressUtils::Equals(a->Subnet(), wantAddr) ||
                TIpAddressUtils::Equals(a->Address(), wantAddr)) {
                chosen = a;
                break;
            }
        } else {
            // Auto-select: first physical, connected adapter.
            if (IsPhysicalAndUp(a->Name())) {
                chosen = a;
                break;
            }
        }
    }

    if (chosen == nullptr) {
        if (wantSubnet != nullptr) {
            LOG_ERR("ohnet: no adapter matches OHP_SUBNET=%s", wantSubnet);
        } else {
            LOG_ERR("ohnet: no physical, connected network adapter found; "
                    "set OHP_SUBNET=<subnet> to override");
        }
        Library::DestroySubnetList(subnetList);
        return false;
    }

    iSubnet = chosen->Subnet();
    iAdapter = chosen->Address();
    Library::DestroySubnetList(subnetList);

    iLib->SetCurrentSubnet(iSubnet);
    LOG_INFO("ohnet: using adapter %s  subnet %s",
             DottedQuad(iAdapter).c_str(), DottedQuad(iSubnet).c_str());

    iDvStack = iLib->StartDv();
    iCpStack = iLib->StartCp(iSubnet);
    iStarted = true;
    LOG_INFO("ohnet: device + control-point stacks started");
    return true;
}

void OhNetRuntime::Stop()
{
    if (iStarted) {
        UpnpLibrary::Close(); // destroys lib + stacks
        iStarted = false;
        iLib = nullptr;
        iCpStack = nullptr;
        iDvStack = nullptr;
    }
}

Environment& OhNetRuntime::Env()
{
    return iLib->Env();
}
