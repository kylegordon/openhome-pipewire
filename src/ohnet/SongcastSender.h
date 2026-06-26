#pragma once
// Wraps an ohSongcast OhmSender (+ its driver + a UPnP Sender DvDevice) for one
// target device. Publishes a Songcast sender on the network; SenderUri() /
// SenderMetadata() are what we hand to the target's Receiver service via
// SetSender(). Audio is pushed in via SendAudio() (from the SenderPump thread).

#include <string>

#include <OpenHome/OhNetTypes.h>
#include <OpenHome/Buffer.h>

namespace OpenHome {
namespace Net { class DvDeviceStandard; }
namespace Av { class OhmSender; class OhmSenderDriver; }
}

class OhNetRuntime;

class SongcastSender {
public:
    // aUdnSuffix makes our Sender device UDN unique (derive from target UDN);
    // aName is the human-readable sender name; aChannel must be unique per
    // sender to avoid OHM channel collisions.
    SongcastSender(OhNetRuntime& aOhNet, const std::string& aUdnSuffix,
                   const std::string& aName, OpenHome::TUint aChannel);
    ~SongcastSender();

    SongcastSender(const SongcastSender&) = delete;
    SongcastSender& operator=(const SongcastSender&) = delete;

    // Sets the PCM format the OhmSender will announce. Call before audio flows.
    void SetAudioFormat(OpenHome::TUint aSampleRate, OpenHome::TUint aChannels,
                        OpenHome::TUint aBitDepth);

    // Sets the current "track" (sender stream identity) the receiver shows.
    void SetTrack(const std::string& aUri, const std::string& aMetadata);

    // Pushes one chunk of interleaved PCM (already big-endian) to the receivers.
    void SendAudio(const OpenHome::TByte* aData, OpenHome::TUint aBytes);

    // Rebinds the Songcast sender to a new network adapter address. Safe to
    // call from any thread while the sender is running.
    void SetInterface(TIpAddress aAdapter);

    // The ohz:// (or ohm/ohu) URI + DIDL metadata to pass to Receiver.SetSender.
    std::string SenderUri() const;
    std::string SenderMetadata() const;

private:
    OpenHome::Net::DvDeviceStandard* iDevice = nullptr;
    OpenHome::Av::OhmSenderDriver* iDriver = nullptr;
    OpenHome::Av::OhmSender* iSender = nullptr;
};
