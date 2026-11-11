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
trixie by default; `CODENAME=forky make image` targets Debian 14). Older
releases ship PipeWire < 1.0, which the daemon does not support. The host only
needs `docker` + `make`. The produced binary / `.deb`
is meant to be **run on the host** (a PipeWire client needs the host's PipeWire
socket and LAN multicast).

```sh
git clone --recurse-submodules <repo>
cd openhome-pipewire

make image      # build the toolchain image
make openhome   # build the pinned OpenHome submodules (once)
make build      # compile the daemon -> build/src/openhome-pipewire
make test       # run the unit tests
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

Logs go to the user journal: `journalctl --user -u openhome-pipewire -f`.

Or run directly from a build:

```sh
./build/src/openhome-pipewire
```

### Network adapter selection

On startup the daemon enumerates all network adapters and automatically picks
the first **physical, connected** one (Wi-Fi or wired Ethernet): an adapter
with a real bus device entry under `/sys/class/net/<iface>/device` and its
link up (`operstate` of `up`, or `unknown` with a carrier).  If there is none, it takes the first bridge, bond or
VLAN interface that sits on a physical adapter, which covers hosts whose LAN
address lives on `br0` or `bond0`.  Purely virtual adapters — loopback,
TUN/TAP, WireGuard, Tailscale, IPsec, container and VM bridges — are never
picked automatically.

While the daemon runs it stays on the subnet it chose for as long as that
adapter is usable; it only moves when that adapter loses its address or link.

If you have more than one physical adapter, or need to override the automatic
selection, set `OHP_SUBNET` to the dotted-quad subnet address (or adapter
address) before starting the daemon:

```sh
# Pin to a specific LAN subnet
OHP_SUBNET=192.168.1.0 ./build/src/openhome-pipewire

# Or export it for the systemd user unit (lasts until the session ends)
systemctl --user set-environment OHP_SUBNET=192.168.1.0
systemctl --user restart openhome-pipewire
```

To make it permanent, run `systemctl --user edit openhome-pipewire` and add:

```ini
[Service]
Environment=OHP_SUBNET=192.168.1.0
```

The daemon logs every discovered adapter with its `physical/up`,
`stacked/up` or `virtual/down` classification at startup, which is useful for finding the
right subnet value.

### Other environment variables

| Variable | Effect |
|---|---|
| `OHP_SUBNET=x.x.x.x` | Force a specific subnet/adapter (dotted-quad) |
| `OHP_TEST_SINK=1` | Create a dummy sink without a real device (for testing) |
| `OHP_DEBUG=1` | Enable verbose ohSongcast internal logging |

### Troubleshooting

- **Daemon exits at startup with "no usable network adapter found"**: no
  wired or Wi-Fi adapter (or bridge, bond or VLAN on top of one) is up yet. If the LAN address is on some other kind of interface, set
  `OHP_SUBNET`. The unit restarts every 5 seconds until an adapter is usable,
  and also keeps restarting if `OHP_SUBNET` matches no adapter.
- **No devices appear**: check the adapter the log says it is using is on the
  same subnet as the devices, and that a firewall is not blocking SSDP
  (UDP 1900), the Songcast zone multicast (UDP 239.255.255.250:51972) or the
  ephemeral TCP/UDP ports ohNet opens for eventing and audio.
- **Sink selected but silent**: streaming starts only once non-silent audio
  arrives, and takes a little over half a second to begin. If it stays
  silent, check the journal for `SetSender/Play failed`, `no Receiver source`
  or `send failed`.

### Known limitations

- Audio is sent as 16-bit / 48 kHz stereo; PipeWire converts other formats.
- Songcast is sent unicast with 100 ms latency. IPv4 only.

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

BSD-2-Clause. The OpenHome libraries it builds on carry their own licences:
ohNet and ohNetGenerated are MIT (OpenHome Ltd), ohSongcast is BSD-2-Clause
(Linn Products Ltd).
