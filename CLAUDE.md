# openhome-pipewire

Standalone C++ daemon that makes Linn/OpenHome Songcast receivers appear as PipeWire
output sinks on a Linux desktop. Selecting one in the volume dropdown streams audio to
the device over Songcast (OHM/OHU unicast) and tells its Receiver service to render it.

## Architecture

Three execution domains:

- **ohNet threads** — SSDP discovery, UPnP eventing, OhmSender packet transmission.
- **PipeWire thread loop** — one `pw_thread_loop`; all PW objects created/mutated under its
  lock. The RT `process` callback is driven by the graph clock.
- **Worker thread** — processes work items from a queue; serialises control-plane calls
  (SetSender/Play/Stop, SetVolume/SetMute) off the RT thread. Work items: `kActivate`,
  `kDeactivate`, `kSetVolume`, `kSetMute`, `kSyncAllDeviceVolumeState`, `kRebindAllSenders`.

**Audio path:** PipeWire RT `process` → writes PCM into a per-sink SPSC ring
(`spa_ringbuffer`) → a per-sink **SenderPump** thread drains the ring, byte-swaps LE→BE,
and calls `OhmSenderDriver::SendAudio` (packetises + UDP sends).

**Per-device composition:**
- `SinkNode` — PipeWire `Audio/Sink` stream (appears in desktop dropdown); also owns
  `SetVolumeProps()` to push device volume/mute state back into PipeWire
- `SongcastSender` — DvDevice + OhmSender + OhmSenderDriver (Songcast sender)
- `SenderPump` — ring consumer thread; catches `OpenHome::Exception` on send failures
  (logs + 10 ms backoff) so network errors don't crash the daemon
- `CpProxyAvOpenhomeOrgReceiver1` — control proxy (SetSender/Play/Stop)
- `CpProxyAvOpenhomeOrgProduct1` — source switching proxy
- `CpProxyAvOpenhomeOrgVolume1` — volume/mute control proxy; volume changes use a
  perceptual mapping (cube-root `LinearToPerceptual` / cubic `PerceptualToLinear`)

## Building

All building runs inside a Docker container (Debian 13–14; older releases ship
PipeWire < 1.0, which the daemon does not support). Host needs only
`docker` + `make`.

The default codename is `trixie`; use `CODENAME=<codename> make image` to target a
different distro (e.g. `CODENAME=forky make image` for Debian 14/forky).

```sh
make image      # build the toolchain image for the default codename (trixie)
make openhome   # build pinned OpenHome submodules (once)
make build      # compile the daemon
make test       # run unit tests
make deb        # build .deb → dist/
make shell      # interactive shell in container
make clean      # remove build/ and dist/
make distclean  # also remove third_party/ build outputs
```

The binary runs on the **host** (PipeWire client needs the host session + LAN multicast).

## Running

```sh
./build/src/openhome-pipewire
```

Environment variables:
- `OHP_SUBNET=x.x.x.x` — force a specific subnet/adapter address (skips the physical-adapter filter)
- `OHP_TEST_SINK=1` — create a dummy sink (no real device needed)
- `OHP_DEBUG=1` — enable verbose ohSongcast internal logging (kMedia)

## Code conventions

- C++17, `-std=c++17`
- ohNet-style member naming: `iMemberName` (instance), `aMemberName` (argument)
- Inline utilities in headers (`Helpers.h`, `ByteSwap.h`, `AudioRing.h`)
- Logging: `LOG_INFO(...)`, `LOG_WARN(...)`, `LOG_ERR(...)` — single atomic write per call
- No exceptions in new code; catch `OpenHome::Exception` at boundaries with ohNet
- Header-only where practical (utilities, AudioRing); `.cpp` for anything with dependencies

## Testing

```sh
make test   # or: meson test -C build --print-errorlogs
```

Tests use the minimal `tests/TestFramework.h` (no external framework). Each test is a
standalone executable registered with `meson test()`. To add a test:

1. Create `tests/test_foo.cpp` using the `TEST_MAIN_BEGIN()`/`TEST_MAIN_END()` macros
2. Register in `tests/meson.build`

`tests/test_no_pipewire.sh` runs the built daemon itself, with no PipeWire to connect to, and
expects a clean exit 1.

## Directory layout

```
src/
  main.cpp              entry point, signal handling, init order
  Controller.{h,cpp}    device map, discovery callbacks, activation state machine
  SenderPump.{h,cpp}    ring→sender thread (LE→BE swap + SendAudio)
  Helpers.h             NodeName, Sanitise, SelectReceiverIndex, DottedQuad
  VolumeMap.h           Clamp01, LinearToPerceptual, PerceptualToLinear
  ByteSwap.h            endian swap for PCM samples
  Log.h                 LOG_INFO/WARN/ERR macros
  ohnet/
    OhNetRuntime.{h,cpp}      ohNet Library + Cp/Dv stacks
    SongcastSender.{h,cpp}    DvDevice + OhmSender wrapper
    OhNetHelpers.h            ToStd(Brx→string), DottedQuad(TIpAddress)
    AdapterSelect.h           adapter choice (physical, then bridge/bond/VLAN), no ohNet types
  pipewire/
    PipeWireRuntime.{h,cpp}   pw_thread_loop + context + core
    SinkNode.{h,cpp}          per-device Audio/Sink stream
    AudioRing.h               SPSC ring (spa_ringbuffer)
    SinkVolumeState.h         slider/mute state: user change vs echo, when to rewrite
tests/                  unit tests (TestFramework.h)
third_party/            git submodules: ohNet, ohNetGenerated, ohSongcast
docker/Dockerfile       build toolchain image
scripts/                build-openhome.sh
data/                   systemd unit file
debian/                 Debian packaging (dh + meson)
.github/workflows/      release + build-deb CI
```

## Key gotchas

- ohNet callbacks arrive on ohNet-owned threads, not the PipeWire thread or main thread.
  Always dispatch work through the worker queue — never call PipeWire or do blocking I/O
  directly from a callback.
- The PipeWire RT `process` callback must not block or allocate. Only write to the
  lock-free ring from there.
- OpenHome static libs have circular references — link with `--start-group`/`--end-group`.
- `third_party/` submodules must be built first (`make openhome`); meson checks for the
  `.a` files and fails with a clear message if missing.
- OHM wire format is big-endian PCM. PipeWire delivers little-endian. The byte swap
  happens in SenderPump before SendAudio.
- OHZ zone discovery uses multicast (239.255.255.250:51972). TTL must be ≥4 for WiFi
  bridges; TTL=1 gets dropped by many access points.
- WirePlumber briefly routes audio to new sinks on creation — activation is debounced
  (600 ms, in `Controller::WorkerLoop`) and gated on non-silent audio to prevent false
  triggers.
- Known gap against the rules above (not yet fixed): `Controller::Added`/`Removed` run
  on the ohNet device-list thread and do blocking UPnP calls and PipeWire work there.
  A stuck callback also blocks `Controller::Stop` (`delete iList` waits for them; the
  worker join then waits for any in-flight UPnP call), so the systemd unit sets
  `TimeoutStopSec=10`: a systemd-initiated stop is SIGKILLed after 10 s, not 90 s.
- `SinkNode::Process` reports the first audio by signalling a loop event
  (`pw_loop_signal_event`); the active callback then runs on the PipeWire loop thread.
- The device owns the volume. `SinkNode` writes the device level to PipeWire as
  `channelVolumes` (what the slider shows) with `softVolumes` at unity, so PipeWire
  never scales the PCM; an outside `channelVolumes` write turns that off, so
  `ParamChanged` writes the props back after every user change. `SinkVolumeState`
  (unit-tested) decides what is a user change, what is an echo and when to rewrite.
  PipeWire 1.4 does not echo the stream's own `pw_stream_set_param`. Reports in the
  first 500 ms after the device level is first written are never relayed.
- Sinks set `state.restore-props=false`. Otherwise WirePlumber re-applies a stored
  volume to a new sink and the daemon would relay it to the device.
- Receiver source lookup (`SelectReceiverIndex`) ignores the Product `Visible` flag.
  Hiding Songcast in Konfig sets Visible=false, but the source still exists and must
  still be selected. Type `Receiver` wins over a name containing "songcast". A failed
  source switch is logged and doesn't block SetSender/Play. After Play, `ApplyActive`
  reads `Product.SourceIndex` back and warns on a mismatch: Receiver `TransportState`
  "Playing" alone doesn't prove the device is on the Receiver source.
- `OhNetRuntime` registers a subnet-change callback; when the active adapter changes,
  `Controller::OnSubnetChanged()` rebinds all live `SongcastSender` instances to the
  new adapter via `SetInterface()`. Callbacks arrive on an ohNet thread — dispatch
  through the worker queue.
- Adapter choice lives in `AdapterSelect.h` (unit tested): `OHP_SUBNET` pin, else stay on
  the current subnet while it is usable, else first physical adapter, else first
  bridge/bond/VLAN on a physical one. `OhNetRuntime::Adapter()`/`Subnet()` take a lock
  because the selection changes on the ohNet notifier thread.
- `OhNetRuntime` sets ohNet's invocation timeout to 10 s (default 60 s) so one
  unresponsive receiver cannot hold the single worker thread for a minute.

## Common tasks

**Add support for a new OpenHome service** (e.g., Info, Time):
1. Add the proxy header include (`CpAvOpenhomeOrg<Service><Version>.h`)
2. Add a `unique_ptr<CpProxy...>` to `Controller::Device`
3. Construct it in `Controller::Added()`
4. Call sync methods from the worker thread (inside `ApplyActive` or similar)

**Adjust the volume mapping**: Edit `LinearToPerceptual()` and `PerceptualToLinear()` in
`src/VolumeMap.h`. Currently cube-root (perceptual) ↔ cubic (linear). Keep them strict
inverses of each other.

**Change audio format**: Modify the `spa_audio_info_raw` in `SinkNode::Create()` and
update `kRate`/`kChannels`/`kBitDepth`/`kSampleBytes` in `Controller.cpp`.

**Release**: Push commits to `main`. The release workflow opens a version-bump PR; merging it
creates a GitHub Release (tagged `v{version}` from `meson.build`), and the release workflow
then calls `build-deb.yml` (`workflow_call`) to build and attach the `.deb` assets. Merge the
release PR using **Squash and merge** (not a regular merge commit) — the publish job gates on
the commit message starting with `release v`, which a regular merge commit won't produce.
