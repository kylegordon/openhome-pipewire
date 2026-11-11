#include "ohnet/OhNetRuntime.h"

#include <cstdlib>
#include <exception>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <OpenHome/Net/Core/OhNet.h>
#include <OpenHome/Functor.h>
#include <OpenHome/Private/TIpAddressUtils.h>

// Local headers after ohNet to ensure our LOG_INFO macro wins over ohNet's Debug.h.
#include "Helpers.h"
#include "ohnet/AdapterSelect.h"
#include "ohnet/OhNetHelpers.h"
#include "Log.h"

using namespace OpenHome;
using namespace OpenHome::Net;

namespace {

const char* const kSysNet = "/sys/class/net";

// How long an action waits for the device to start responding. ohNet's
// default is 60 s, and the worker thread runs these calls one at a time, so
// one unresponsive receiver would hold up every other device for a minute.
const uint32_t kInvocationTimeoutMs = 10 * 1000;

const char* KindName(AdapterKind aKind)
{
    switch (aKind) {
    case AdapterKind::kPhysical: return "physical/up";
    case AdapterKind::kStacked:  return "stacked/up";
    case AdapterKind::kOther:    break;
    }
    return "virtual/down";
}

} // namespace

OhNetRuntime::~OhNetRuntime()
{
    Stop();
}

TIpAddress OhNetRuntime::Subnet() const
{
    std::lock_guard<std::mutex> lock(iLock);
    return iSubnet;
}

TIpAddress OhNetRuntime::Adapter() const
{
    std::lock_guard<std::mutex> lock(iLock);
    return iAdapter;
}

bool OhNetRuntime::ChooseAdapter(Library& aLib, TIpAddress& aAdapter, TIpAddress& aSubnet)
{
    std::vector<NetworkAdapter*>* subnetList = aLib.CreateSubnetList();
    // Logged on every selection: changes are rare, and the classification
    // is what explains the outcome.
    LOG_INFO("ohnet: %zu network adapter(s) found", subnetList->size());

    // The daemon is IPv4 only; anything else in the list is not a candidate.
    std::vector<NetworkAdapter*> adapters;
    std::vector<AdapterCandidate> candidates;
    for (size_t i = 0; i < subnetList->size(); ++i) {
        NetworkAdapter* a = (*subnetList)[i];
        const TIpAddress address = a->Address();
        const TIpAddress subnet = a->Subnet();
        AdapterCandidate c;
        c.iAddress = address.iV4;
        c.iSubnet = subnet.iV4;
        c.iKind = ClassifyAdapter(kSysNet, a->Name());
        LOG_INFO("  [%zu] %-15s subnet %-15s  %-12s  %s%s",
                 i, DottedQuad(address).c_str(), DottedQuad(subnet).c_str(),
                 KindName(c.iKind), a->Name(),
                 address.iFamily == kFamilyV4 ? "" : "  (not IPv4, ignored)");
        if (address.iFamily != kFamilyV4) {
            continue;
        }
        adapters.push_back(a);
        candidates.push_back(c);
    }

    uint32_t currentSubnet;
    {
        std::lock_guard<std::mutex> lock(iLock);
        currentSubnet = iSubnet.iV4;
    }
    const int chosen = SelectAdapter(candidates, iHavePinned ? &iPinned : nullptr, currentSubnet);
    if (chosen >= 0) {
        aAdapter = adapters[chosen]->Address();
        aSubnet = adapters[chosen]->Subnet();
    }
    Library::DestroySubnetList(subnetList);
    return chosen >= 0;
}

void OhNetRuntime::SubnetListChanged()
{
    // Stop() waits on this, so the Library outlives a call in progress.
    std::lock_guard<std::mutex> running(iCallbackLock);

    // ohNet can call this from inside the Library constructor, and until
    // Start() has finished there is no selection to revise. Start() runs the
    // selection again if anything changed in the meantime.
    Library* lib;
    TIpAddress oldAdapter;
    TIpAddress oldSubnet;
    {
        std::lock_guard<std::mutex> lock(iLock);
        if (!iStarted) {
            if (iStarting && !iPendingChange) {
                LOG_INFO("ohnet: subnet list changed during start-up, will re-select");
                iPendingChange = true;
            }
            return;
        }
        lib = iLib;
        oldAdapter = iAdapter;
        oldSubnet = iSubnet;
    }

    LOG_INFO("ohnet: subnet list changed, re-selecting adapter");
    TIpAddress newAdapter = {};
    TIpAddress newSubnet = {};
    if (!ChooseAdapter(*lib, newAdapter, newSubnet)) {
        LOG_WARN("ohnet: no usable adapter after subnet change%s; senders stay bound to %s "
                 "until one returns",
                 iHavePinned ? " (nothing matches OHP_SUBNET)" : "",
                 DottedQuad(oldAdapter).c_str());
        iAdapterLost = true;
        return;
    }
    // Only this function touches iAdapterLost, and iCallbackLock serialises it.
    const bool wasLost = iAdapterLost;
    iAdapterLost = false;
    const bool adapterChanged = !TIpAddressUtils::Equals(newAdapter, oldAdapter);
    if (!adapterChanged && TIpAddressUtils::Equals(newSubnet, oldSubnet)) {
        if (!wasLost) {
            LOG_INFO("ohnet: adapter unchanged (%s)", DottedQuad(oldAdapter).c_str());
            return;
        }
        // Back at the same address after an outage. Receivers may have
        // dropped the stream meanwhile, so tell the controller: it sends
        // SetSender/Play again on the next activation. The senders' sockets
        // are not reopened, since their address did not change.
        LOG_INFO("ohnet: adapter %s is back", DottedQuad(newAdapter).c_str());
        std::function<void(TIpAddress)> back;
        {
            std::lock_guard<std::mutex> lock(iLock);
            back = iSubnetChangedCb;
        }
        if (back) {
            back(newAdapter);
        }
        return;
    }

    lib->SetCurrentSubnet(newSubnet);
    std::function<void(TIpAddress)> cb;
    {
        std::lock_guard<std::mutex> lock(iLock);
        iAdapter = newAdapter;
        iSubnet = newSubnet;
        cb = iSubnetChangedCb;
    }
    LOG_INFO("ohnet: switched to adapter %s  subnet %s",
             DottedQuad(newAdapter).c_str(), DottedQuad(newSubnet).c_str());

    if ((adapterChanged || wasLost) && cb) {
        cb(newAdapter);
    }
}

void OhNetRuntime::SetSubnetChangedCallback(std::function<void(TIpAddress)> aCb)
{
    std::lock_guard<std::mutex> lock(iLock);
    iSubnetChangedCb = std::move(aCb);
}

bool OhNetRuntime::Start()
{
    // OHP_SUBNET pins the adapter by subnet or address and skips the
    // physical-adapter filter.
    const char* wantSubnet = getenv("OHP_SUBNET");
    iHavePinned = wantSubnet != nullptr;
    if (iHavePinned && !ParseDottedQuad(wantSubnet, iPinned)) {
        LOG_ERR("ohnet: OHP_SUBNET '%s' is not a valid dotted-quad", wantSubnet);
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(iLock);
        iStarting = true;
    }
    InitialisationParams* initParams = InitialisationParams::Create();
    initParams->SetSubnetListChangedListener(
        MakeFunctor(*this, &OhNetRuntime::SubnetListChanged));
    initParams->SetInvocationTimeout(kInvocationTimeoutMs);

    TIpAddress adapter = {};
    TIpAddress subnet = {};
    try {
        iLib = new Library(initParams);

        if (!ChooseAdapter(*iLib, adapter, subnet)) {
            if (iHavePinned) {
                LOG_ERR("ohnet: no adapter matches OHP_SUBNET=%s", wantSubnet);
            } else {
                LOG_ERR("ohnet: no usable network adapter found (need a connected "
                        "physical adapter, or a bridge/bond/VLAN on one); "
                        "set OHP_SUBNET=<subnet> to override");
            }
            Stop();
            return false;
        }
        {
            std::lock_guard<std::mutex> lock(iLock);
            iAdapter = adapter;
            iSubnet = subnet;
        }
        LOG_INFO("ohnet: using adapter %s  subnet %s",
                 DottedQuad(adapter).c_str(), DottedQuad(subnet).c_str());

        iLib->SetCurrentSubnet(subnet);
        iDvStack = iLib->StartDv();
        iCpStack = iLib->StartCp(subnet);
    } catch (OpenHome::Exception& e) {
        // Includes ohNet's AssertionFailed, where file and line are the detail.
        LOG_ERR("ohnet: could not start the stack: %s (%s:%u)",
                e.Message(), e.File(), static_cast<unsigned>(e.Line()));
        Stop();
        return false;
    } catch (std::exception& e) {
        LOG_ERR("ohnet: could not start the stack: %s", e.what());
        Stop();
        return false;
    }
    bool changedWhileStarting;
    {
        std::lock_guard<std::mutex> lock(iLock);
        iStarting = false;
        iStarted = true;
        changedWhileStarting = iPendingChange;
        iPendingChange = false;
    }
    LOG_INFO("ohnet: device + control-point stacks started");
    if (changedWhileStarting) {
        SubnetListChanged();
    }
    return true;
}

void OhNetRuntime::Stop()
{
    {
        std::lock_guard<std::mutex> lock(iLock);
        iStarting = false;
        iStarted = false;
    }
    // Wait out a subnet-change call that is already running; later ones see
    // iStarted == false and return. Only then is the state safe to reset.
    Library* lib;
    {
        std::lock_guard<std::mutex> running(iCallbackLock);
        std::lock_guard<std::mutex> lock(iLock);
        lib = iLib;
        iLib = nullptr;
        iCpStack = nullptr;
        iDvStack = nullptr;
        iAdapter = {};
        iSubnet = {};
        iPendingChange = false;
        iAdapterLost = false;
    }
    delete lib; // destroys the environment and both stacks
}

Environment& OhNetRuntime::Env()
{
    return iLib->Env();
}
