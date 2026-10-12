#!/usr/bin/env bash
#
# Build the pinned OpenHome submodules (ohNet + ohNetGenerated) inside the
# container. Produces static libs + headers under each submodule's Build/ tree,
# which the meson build then links against. Idempotent: pass --force to rebuild.
#
# These are older upstream projects. We build only the native C++ libraries and skip
# the T4/Mono code generation (uset4=no) by compiling the committed generated
# sources. We deliberately avoid the `all`/`tt`/bundle targets (they require
# Mono) and call the specific library targets instead.
#
# Two-phase per project: prep targets first (serial), then the library targets
# in parallel. `copy_build_includes` populates Build/Include; ohNet's
# `patch_thirdparty_sources` copies and patches the bundled mDNSResponder/libnl
# sources. The object rules list those files as prerequisites without ordering
# against the prep targets, so they must exist before any parallel compile.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TP="$ROOT/third_party"
JOBS="$(nproc)"

# The submodules hardcode -Werror; modern GCC raises new warnings the older code
# trips. Re-derive the flag vars from cflags_base (keeps the real defines / ABI
# flags) and append -Wno-error so warnings stay warnings. uset4=no skips Mono/T4.
OHFLAGS=(
    uset4=no
    'cppflags=$(cflags_base) -std=c++11 -Wno-error'
    'cflags=$(cflags_base) -Wno-error'
)

force=0
[ "${1:-}" = "--force" ] && force=1

build_proj() {
    local name="$1"; shift
    local prep="$1"; shift          # space-separated serial prep targets
                                    # remaining args = library targets
    local dir="$TP/$name"
    if [ "$force" = "0" ] && [ -d "$dir/Build/Include" ] && \
       ls "$dir"/Build/Obj/*/*/*.a >/dev/null 2>&1; then
        echo "== $name already built; skipping (use --force to rebuild)"
        return 0
    fi
    echo "== $name: $prep"
    # shellcheck disable=SC2086
    make -C "$dir" "${OHFLAGS[@]}" $prep
    echo "== $name: building libs ($*)"
    make -C "$dir" -j"$JOBS" "${OHFLAGS[@]}" "$@"
    echo "== $name: done"
}

# ohNet first (core/proxies/devices libs + headers ohNetGenerated needs).
build_proj ohNet 'copy_build_includes patch_thirdparty_sources' ohNetCore proxies devices
# ohNetGenerated: generated UPnP/OpenHome service bindings (Receiver control
# proxy etc.) used by our control plane. It normally expects ohNet under an
# ohdevtools `dependencies/<platform>/...` layout; point it at our built ohNet
# instead. The Posix/Release paths are arch-independent (helps CI multi-arch).
build_proj ohNetGenerated copy_build_includes \
    'ohNetLibDir=../ohNet/Build/Obj/Posix/Release/' \
    'inc_build=../ohNet/Build/Include' \
    proxies devices

echo "== OpenHome build complete"
echo "ohNet libs:";          ls -1 "$TP/ohNet/Build/Obj"/*/*/*.a 2>/dev/null || true
echo "ohNetGenerated libs:"; ls -1 "$TP/ohNetGenerated/Build/Obj"/*/*/*.a 2>/dev/null || true
