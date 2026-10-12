# openhome-pipewire

Make Linn / OpenHome **Songcast** receivers appear as ordinary output devices on a
Linux desktop. The daemon scans the LAN for devices exposing the OpenHome
`Receiver` service, publishes one **PipeWire `Audio/Sink`** per device (so each shows
up in the volume-slider output dropdown), and — when you select one — streams the
audio routed to it over Songcast and tells the device to render it.

> **Status:** working end-to-end. The daemon discovers Linn/OpenHome Receiver
> devices, publishes PipeWire sinks, and streams audio over Songcast. Install the
> `.deb` or run directly; see below.

## How it works

- **C++ standalone daemon** that links `libpipewire` as a client (it is *not* an
  in-daemon PipeWire module, so a crash can't take down your audio server).
- Reuses OpenHome's C++ libraries for the protocol: `ohNet` + `ohNetGenerated`
  (UPnP discovery + the `Receiver` control proxy) and the `ohSongcast`
  `OhmSender` (the actual OHM/OHU Songcast audio sender).
- Discovery + control (`SetSender`/`Play`/`Stop`) run in-process via ohNet.

The OpenHome dependencies are pinned git submodules under `third_party/`
(ohNet 1.42, ohNetGenerated 1.1, and ohSongcast) and are built inside the container.

## Building

All building/packaging happens inside a portable Docker image (Debian 13 /
trixie). The host only needs `docker` + `make`. The produced binary / `.deb`
is meant to be **run on the host** (a PipeWire client needs the host's PipeWire
socket and LAN multicast).

```sh
git clone --recurse-submodules <repo>
cd openhome-pipewire

make image      # build the toolchain image
make openhome   # build the pinned OpenHome submodules (once)
make build      # compile the daemon -> build/src/openhome-pipewire
make deb        # build the Debian package -> dist/
make shell      # interactive shell in the build container
```

If you already cloned without submodules:

```sh
git submodule update --init --recursive
```

## Running

Install the `.deb` and enable the systemd user unit:

```sh
sudo dpkg -i dist/openhome-pipewire_*.deb
systemctl --user enable --now openhome-pipewire
```

Or run directly from a build:

```sh
./build/src/openhome-pipewire
```

### Network adapter selection

On startup the daemon enumerates all network adapters and automatically picks
the first **physical, connected** one (Wi-Fi or wired Ethernet).  Virtual
adapters — loopback, TUN/TAP, WireGuard, Tailscale, IPsec, bridges, and VLAN
interfaces — are filtered out by checking whether the adapter has a real bus
device entry under `/sys/class/net/<iface>/device` and an `operstate` of `up`.

If you have more than one physical adapter, or need to override the automatic
selection, set `OHP_SUBNET` to the dotted-quad subnet address (or adapter
address) before starting the daemon:

```sh
# Pin to a specific LAN subnet
OHP_SUBNET=192.168.1.0 ./build/src/openhome-pipewire

# Or export it for the systemd user unit
systemctl --user set-environment OHP_SUBNET=192.168.1.0
systemctl --user restart openhome-pipewire
```

The daemon logs every discovered adapter with its `physical/up` or
`virtual/down` classification at startup, which is useful for finding the
right subnet value.

### Other environment variables

| Variable | Effect |
|---|---|
| `OHP_SUBNET=x.x.x.x` | Force a specific subnet/adapter (dotted-quad) |
| `OHP_TEST_SINK=1` | Create a dummy sink without a real device (for testing) |
| `OHP_DEBUG=1` | Enable verbose ohSongcast internal logging |

## Layout

```
src/            daemon sources (C++)
third_party/    pinned OpenHome submodules (ohNet, ohNetGenerated, ohSongcast)
docker/         build/packaging toolchain image
scripts/        build-openhome.sh (builds the submodules in-container)
debian/         Debian packaging
.github/        CI/CD: release + .deb build
data/           systemd user unit
tests/          unit tests
```

## License

BSD-2-Clause (matching the OpenHome libraries it builds on).
