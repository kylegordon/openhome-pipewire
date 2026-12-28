#!/bin/sh
# With no PipeWire to connect to, the daemon must exit 1, not crash on the way out.
# Usage: test_no_pipewire.sh <path to openhome-pipewire>
dir=$(mktemp -d) || exit 1
trap 'rm -rf "$dir"' EXIT

# An absolute path to a missing socket also stops the fallback to /run/pipewire.
PIPEWIRE_REMOTE="$dir/none" PIPEWIRE_RUNTIME_DIR="$dir" XDG_RUNTIME_DIR="$dir" \
    "$1" 2>"$dir/log"
status=$?
cat "$dir/log" >&2

if [ "$status" -ne 1 ]; then
    echo "expected exit status 1, got $status" >&2
    exit 1
fi
# Other start-up failures also exit 1. A build machine without PipeWire's
# client.conf fails at the context, which takes the same clean-up path.
if ! grep -qE 'could not connect to a PipeWire daemon|failed to create context' "$dir/log"; then
    echo "daemon did not fail at the PipeWire connection" >&2
    exit 1
fi
