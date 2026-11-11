#include "ohnet/SongcastSender.h"

#include <cstdlib>

#include "Helpers.h"
#include "ohnet/OhNetHelpers.h"
#include "ohnet/OhNetRuntime.h"

#include <OpenHome/Net/Core/DvDevice.h>
#include <OpenHome/Private/Debug.h>

// Log.h after ohNet so our LOG_INFO macro overrides ohNet's Debug.h definition.
#include "Log.h"

#include "OhmSender.h" // ohSongcast (third_party include dir)
#include "Debug.h"     // ohSongcast kMedia = kApplication1

using namespace OpenHome;
using namespace OpenHome::Net;
using namespace OpenHome::Av;

SongcastSender::SongcastSender(OhNetRuntime& aOhNet, const std::string& aUdnSuffix,
                               const std::string& aName, TUint aChannel)
{
    // Enable ohSongcast internal logging only when OHP_DEBUG is set.
    if (getenv("OHP_DEBUG") != nullptr) {
        Debug::AddLevel(Debug::kMedia);
    }

    const std::string udn = "openhome-pipewire-" + aUdnSuffix;
    // Read once: the selection can change on an ohNet thread.
    const TIpAddress adapter = aOhNet.Adapter();
    const std::string adapterStr = DottedQuad(adapter);
    LOG_INFO("songcast: creating sender \"%s\" udn=%s adapter=%s channel=%u",
             aName.c_str(), udn.c_str(), adapterStr.c_str(), aChannel);

    iDevice = new DvDeviceStandard(*aOhNet.Dv(), Brn(udn.c_str()));
    iDevice->SetAttribute("Upnp.Domain", "av.openhome.org");
    iDevice->SetAttribute("Upnp.Type", "Sender");
    iDevice->SetAttribute("Upnp.Version", "1");
    iDevice->SetAttribute("Upnp.FriendlyName", aName.c_str());
    iDevice->SetAttribute("Upnp.Manufacturer", "openhome-pipewire");
    iDevice->SetAttribute("Upnp.ManufacturerUrl", "https://github.com/kylegordon/openhome-pipewire");
    iDevice->SetAttribute("Upnp.ModelName", "openhome-pipewire");
    iDevice->SetAttribute("Upnp.ModelNumber", "1");

    iDriver = new OhmSenderDriver(aOhNet.Env());

    // Unicast, ttl 4, 100ms latency, enabled (advertises immediately).
    iSender = new OhmSender(aOhNet.Env(), *iDevice, *iDriver,
                            Brn(aName.c_str()), aChannel, adapter,
                            /*ttl*/ 4, /*latency*/ 100, /*multicast*/ false,
                            /*enabled*/ true, Brx::Empty(), Brx::Empty(),
                            /*preset*/ 0);

    iDevice->SetEnabled();

    LOG_INFO("songcast: sender ready udn=%s senderUri=%s",
             udn.c_str(), SenderUri().c_str());
    LOG_INFO("songcast: metadata: %s", SenderMetadata().c_str());
}

SongcastSender::~SongcastSender()
{
    // OhmSender must be torn down before its device.
    delete iSender;
    delete iDriver;
    delete iDevice;
}

void SongcastSender::SetAudioFormat(TUint aSampleRate, TUint aChannels, TUint aBitDepth)
{
    const TUint bitRate = aSampleRate * aChannels * aBitDepth;
    iDriver->SetAudioFormat(aSampleRate, bitRate, aChannels, aBitDepth,
                            /*lossless*/ true, Brn("PCM"));
}

void SongcastSender::SetTrack(const std::string& aUri, const std::string& aMetadata)
{
    iSender->SetTrack(Brn(aUri.c_str()), Brn(aMetadata.c_str()), 0, 0);
}

void SongcastSender::SendAudio(const TByte* aData, TUint aBytes)
{
    iDriver->SendAudio(aData, aBytes);
}

void SongcastSender::SetInterface(TIpAddress aAdapter)
{
    iSender->SetInterface(aAdapter);
}

std::string SongcastSender::SenderUri() const
{
    return ToStd(iSender->SenderUri());
}

std::string SongcastSender::SenderMetadata() const
{
    return ToStd(iSender->SenderMetadata());
}
