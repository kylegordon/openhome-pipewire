<!-- markdownlint-disable-file -->
# Implementation Plan: Expand Debian packaging to Debian 11, 12, 13, and 14

**Research:** `.rpi-tracking/research/2026-06-26/debian-multi-version-research.md`
**Date:** 2026-06-26

## Overview

Parameterise the Docker build environment via a `DEBIAN_CODENAME` ARG, extend the
Makefile with a `CODENAME` override variable, and expand the GitHub Actions matrix
to produce separate `.deb` packages for bullseye, bookworm, trixie, and forky.

## Objectives

### User Requirements

- Produce installable `.deb` packages for Debian 11 (bullseye), 12 (bookworm), 13
  (trixie), and 14 (forky) — Source: user request "expand to include Debian 11, 12,
  13, and 14"

### Derived Objectives

- Keep a single `docker/Dockerfile` rather than per-distro files — Derived from:
  research §Selected Approach (Docker ARG approach) and §Alternatives Evaluated
  (Alternative A rejected for maintenance cost).
- Embed the Debian codename in released `.deb` filenames so users downloading from
  the GitHub Releases page can identify the correct package — Derived from: research
  §Open Decisions #3 (rename recommendation).
- Preserve `make deb` usability locally for a single codename at a time — Derived
  from: research §Conventions Observed (`?=` override pattern at `Makefile:11`).

## Context

### Files this plan touches

- `docker/Dockerfile` — modify (add `ARG DEBIAN_CODENAME`, parameterise `FROM`)
- `Makefile` — modify (add `CODENAME ?= trixie`, suffix `IMAGE`, pass `--build-arg`)
- `.github/workflows/build-deb.yml` — modify (add `codename` matrix dimension, pass
  `--build-arg`, add rename step, update artifact name)
- `CLAUDE.md` — modify (update "Debian 13 / trixie" build environment reference)

### Standards to follow

- `CLAUDE.md` — `?=` Makefile convention for overridable variables; no package
  pinning in Dockerfile; C++17 standard (not affected by this change)
- `.github/workflows/` — existing `fail-fast: false` pattern must be preserved;
  QEMU setup conditional on `matrix.arch == 'arm64'` must continue to function with
  the new `codename` dimension

### External dependencies

- Docker `ARG` instruction: single-stage build-arg that overrides `FROM` base image;
  documented behaviour, no new dependency.
- GitHub Actions `strategy.matrix` with two dimensions: cartesian product; standard
  GHA feature. `fail-fast: false` already set at `build-deb.yml:21`.

## Implementation Checklist

### [x] Phase 1: Parameterise the Dockerfile

<!-- parallelizable: true -->

- [x] Step 1.1: Add `ARG DEBIAN_CODENAME=trixie` at `docker/Dockerfile:7` (before
  the `FROM` line) and change the `FROM` line to
  `FROM debian:${DEBIAN_CODENAME}-slim`
  - Why: `docker/Dockerfile:7` is the sole place the Debian version is encoded
    (research §Evidence); Docker ARG is the selected approach (research §Selected
    Approach).
  - Success: `docker build --build-arg DEBIAN_CODENAME=bookworm -f docker/Dockerfile docker`
    exits 0 and the resulting image is based on `debian:bookworm-slim`.
  - Validation: `docker build --build-arg DEBIAN_CODENAME=bookworm -f docker/Dockerfile docker`

### [x] Phase 2: Extend the Makefile

<!-- parallelizable: true -->

- [x] Step 2.1: Add `CODENAME    ?= trixie` on a new line after `IMAGE ?= openhome-pipewire-dev`
  at `Makefile:11`, and change `IMAGE ?= openhome-pipewire-dev` to
  `IMAGE       ?= openhome-pipewire-dev-$(CODENAME)` so the local image tag
  includes the codename.
  - Why: Mirrors the existing `?=` override pattern at `Makefile:11,12,13`
    (research §Conventions Observed); allows `CODENAME=bookworm make image` to build
    and tag a distinct local image.
  - Success: `make -n image` shows `docker build -t openhome-pipewire-dev-trixie …`
    (default); `CODENAME=bookworm make -n image` shows
    `docker build -t openhome-pipewire-dev-bookworm …`.
  - Validation: `make -n image` and `CODENAME=bookworm make -n image` (dry-run, no
    Docker daemon needed).

- [x] Step 2.2: Add `--build-arg DEBIAN_CODENAME=$(CODENAME)` to the `docker build`
  command at `Makefile:25` (the `image:` target).
  - Why: Passes the codename into the Dockerfile ARG; without this the ARG default
    `trixie` would always be used regardless of `$(CODENAME)` (research §Selected
    Approach).
  - Success: `CODENAME=bookworm make image` builds a `debian:bookworm-slim`-based
    image tagged `openhome-pipewire-dev-bookworm`.
  - Validation: After Phase 1 is done — `CODENAME=bookworm make image` exits 0.

### [x] Phase 3: Update the GitHub Actions workflow

<!-- parallelizable: false (depends on phases 1 and 2 being written; file changes are sequential in this single file) -->

- [x] Step 3.1: Add `codename: [bullseye, bookworm, trixie, forky]` as a second
  matrix dimension in `.github/workflows/build-deb.yml` after `arch: [amd64, arm64]`
  (currently lines 22-23). The `fail-fast: false` at line 21 must be preserved.
  - Why: Research §Selected Approach selects a matrix dimension; pattern mirrors
    the existing `arch` matrix at `build-deb.yml:20-23`.
  - Success: The workflow YAML is valid and `strategy.matrix` contains both `arch`
    and `codename` keys.
  - Validation: `python3 -c "import yaml, sys; yaml.safe_load(open('.github/workflows/build-deb.yml'))"` — exits 0 (YAML valid).

- [x] Step 3.2: Add `--build-arg DEBIAN_CODENAME=${{ matrix.codename }}` to the
  `docker build` command at `build-deb.yml:41` ("Build toolchain image" step).
  Keep the image tag as `openhome-pipewire-dev` (no codename suffix in CI — each
  job runs on a fresh runner so there is no tag collision risk).
  - Why: Passes the codename into the Dockerfile ARG for each matrix job (research
    §Selected Approach); per-job runners make a static image tag safe in CI.
  - Success: The `docker build` line in the workflow contains
    `--build-arg DEBIAN_CODENAME=${{ matrix.codename }}`.
  - Validation: grep check — `grep 'DEBIAN_CODENAME' .github/workflows/build-deb.yml`
    returns a match.

- [x] Step 3.3: Add a "Rename .deb to include codename" step between the "Build .deb"
  step (currently line 57) and the "Upload build artifact" step (currently line 65).
  The rename command:
  ```
  for f in dist/*.deb; do
    mv "$f" "${f%.deb}_${{ matrix.codename }}.deb"
  done
  ```
  This turns `openhome-pipewire_<ver>_<arch>.deb` into
  `openhome-pipewire_<ver>_<arch>_bullseye.deb` (or whichever codename).
  - Why: Without a rename, all four codename × two arch jobs produce identically-named
    `.deb` files; they would overwrite each other when attached to the GitHub Release
    (research §Open Decisions #3; recommendation: rename before upload).
  - Success: After the rename step runs, `dist/*.deb` contains a file whose name
    includes the matrix codename string (e.g. `_bullseye`).
  - Validation: `(manual verification)` — confirm release assets include codename in
    their filenames after a release run.

- [x] Step 3.4: Update the "Upload build artifact" step name to
  `deb-${{ matrix.arch }}-${{ matrix.codename }}` (currently `deb-${{ matrix.arch }}`
  at `build-deb.yml:68`).
  - Why: GitHub Actions artifact names must be unique across matrix jobs; the codename
    dimension makes them unique (research §Evidence, `build-deb.yml:68-69`).
  - Success: The `name:` field under `actions/upload-artifact@v4` contains both
    `${{ matrix.arch }}` and `${{ matrix.codename }}`.
  - Validation: `grep 'name: deb-' .github/workflows/build-deb.yml` shows the updated
    pattern.

### [x] Phase 4: Update documentation

<!-- parallelizable: true -->

- [x] Step 4.1: Update `CLAUDE.md` line that reads "All building runs inside a Docker
  container (Debian 13 / trixie). Host needs only `docker` + `make`." to
  "All building runs inside a Docker container (Debian 11–14). Host needs only
  `docker` + `make`."
  - Why: Research §Implementation Impact listed docs as a touch point; the current
    phrasing would be misleading after the change.
  - Success: `CLAUDE.md` no longer mentions "Debian 13 / trixie" as the sole build
    target.
  - Validation: `grep 'Debian 13' CLAUDE.md` returns no match.

- [x] Step 4.2: In `CLAUDE.md` under "Building", update the comment in the code block
  from "build the toolchain image (once)" to "build the toolchain image for the default
  codename (trixie); use `CODENAME=bookworm make image` for other distros" or add a
  note that `CODENAME=<codename>` overrides the target distro.
  - Why: Documents the new `CODENAME` variable so developers know how to build for a
    non-default distro.
  - Success: `CLAUDE.md` mentions `CODENAME` as an override variable.
  - Validation: `grep 'CODENAME' CLAUDE.md` returns a match.

### [x] Phase 5: Validation

<!-- parallelizable: false -->

- [x] Step 5.1: Validate YAML syntax of the updated workflow
  - Commands: `python3 -c "import yaml, sys; yaml.safe_load(open('.github/workflows/build-deb.yml'))"`
  - Success: exits 0.

- [x] Step 5.2: Verify Makefile dry-run for default and non-default codenames
  - Commands: `make -n image` (expect `openhome-pipewire-dev-trixie`);
    `CODENAME=bookworm make -n image` (expect `openhome-pipewire-dev-bookworm`)
  - Success: both produce image-name output containing the correct codename.

- [x] Step 5.3: Build the toolchain image for one non-default codename (bookworm) to
  confirm the Dockerfile ARG + Makefile wire-up works end-to-end.
  - Commands: `CODENAME=bookworm make image`
  - Success: exits 0; `docker images | grep bookworm` shows the image.

- [x] Step 5.4: Verify Dockerfile ARG is in place
  - Commands: `grep -n 'DEBIAN_CODENAME' docker/Dockerfile`
  - Success: two lines returned (the `ARG` line and the `FROM` line).

- [x] Step 5.5: Verify docs updated
  - Commands: `grep 'Debian 13' CLAUDE.md` (must return no match);
    `grep 'CODENAME' CLAUDE.md` (must return a match)
  - Success: first grep exits non-zero, second exits 0.

- [x] Step 5.6: For anything beyond minor issues, stop and document in changes log.

## Success Criteria

### Automated (scriptable — Implement runs the command)

- Dockerfile accepts codename ARG — Command: `grep -c 'DEBIAN_CODENAME' docker/Dockerfile` — expected output `2` — Traces to: user requirement (multi-version support), research §Selected Approach
- Makefile codename override works — Command: `CODENAME=bookworm make -n image | grep 'openhome-pipewire-dev-bookworm'` — Traces to: research §Conventions Observed
- Workflow YAML valid — Command: `python3 -c "import yaml; yaml.safe_load(open('.github/workflows/build-deb.yml'))"` — Traces to: Step 3.1
- Workflow matrix contains codename dimension — Command: `grep 'codename:' .github/workflows/build-deb.yml` — Traces to: research §Selected Approach
- Workflow rename step present — Command: `grep 'matrix.codename' .github/workflows/build-deb.yml | wc -l` — expected ≥ 3 (matrix def, build-arg, artifact name) — Traces to: research §Open Decisions #3

### Manual (requires human verification — Review surfaces, Implement does not fake-pass)

- Release assets include per-distro filenames — How to verify: trigger a release (or
  test run of `build-deb.yml`) and confirm release assets include `_bullseye`,
  `_bookworm`, `_trixie`, and `_forky` in their names — Traces to: research §Open
  Decisions #3 (rename recommendation)
- Bullseye build succeeds — How to verify: confirm the `bullseye` matrix job reaches
  the "Build and run tests" step without a compile error in CI — Traces to: research
  §Open Decisions #1 (PipeWire API compatibility)
- Forky build succeeds — How to verify: confirm the `forky` matrix job completes in
  CI — Traces to: research §Open Decisions #2 (forky stability)

## Open Decisions (resolve before implementing)

- **Bullseye (Debian 11) inclusion** — User explicitly requested Debian 11 support;
  research notes it reached EOL 2024-07-01 and PipeWire 0.3.19 may have API
  differences. Recommendation: include it; treat a CI build failure as the gate for
  whether it can be shipped. Impact if deferred: two of the user's four requested
  targets are unverified until first CI run.

- **Forky (Debian 14) inclusion** — User explicitly requested Debian 14; research
  notes forky is currently Debian testing/sid. Recommendation: include it; mark it as
  "experimental" in `CLAUDE.md`. Impact if deferred: one of the user's four requested
  targets is skipped.

- **`.deb` rename format** — **Resolved by user (2026-06-26):** use `_<codename>`
  suffix (e.g. `openhome-pipewire_1.0_amd64_bullseye.deb`). Implement must not deviate.

## Out of Scope

- C++ source changes to handle PipeWire API differences across versions — Reason:
  research §Scope excludes it; treated as a follow-on if Bullseye CI fails to compile.
- Changes to the `release-please` versioning workflow — Reason: research §Scope
  excludes it; version management is orthogonal to multi-distro packaging.
- Per-distro runtime testing on real Linn hardware — Reason: out of scope for this
  task; hardware access not available in CI (noted in memory: real-Linn-device test gap).
- `libspa-0.2-dev` package name verification across distros — Reason: research §Potential
  Next Research; treat as confirmed until a CI failure proves otherwise.
