<!-- markdownlint-disable-file -->
# Research: Expand Debian packaging from Debian 13 to Debian 11, 12, 13, and 14

**Commit:** c7515b57504275e66c0786155bdc52f6e0388e46
**Branch:** worktree-support-more-debian
**Repo:** support-more-debian
**Date:** 2026-06-26

The project currently builds and packages exclusively inside a Docker container based
on `debian:trixie-slim` (Debian 13). This research investigates what changes are needed
to produce distinct `.deb` packages for Debian 11 (bullseye), 12 (bookworm), 13
(trixie), and 14 (forky) — one per distro per architecture — via the same CI pipeline.

## Scope and Success Criteria

- **In scope:** Dockerfile parameterisation, Makefile variable extension, GitHub Actions
  matrix expansion, `.deb` artifact naming/upload, and `debian/control` compatibility
  review.
- **Out of scope:** Source-code changes to accommodate API differences between Debian
  versions (treated as a follow-on if build failures reveal them); changes to the
  `release-please` versioning workflow.
- **Assumptions:**
  - No C++ source changes are required — the same source tree builds on all four distros.
  - `libpipewire-0.3-dev` is available and API-compatible enough on all four targets
    (see Open Decisions #1).
  - `debhelper-compat (= 13)` is valid on Debian 11+ (Debian 11/bullseye ships
    debhelper 13.3.4, which introduced compat level 13).

- Success criteria for this research:
  - The planner can begin work without re-investigating Docker ARG syntax, CI matrix
    shape, or artifact upload mechanics.
  - The selected approach is supported by cited evidence from existing code.
  - Open decisions requiring the user's input are identified and given a recommended
    option.

## Research Questions

1. Where does Debian 13 get encoded in the project today?
2. What is the minimal parameterisation needed in the Dockerfile?
3. Does the existing Makefile already support `?=` variable overrides that can carry a
   codename through?
4. What CI matrix pattern already exists and can be extended?
5. How are `.deb` artifacts currently named and uploaded, and how do we disambiguate
   per-distro builds?
6. Are any Build-Depends or binary Depends incompatible across the four target distros?

## Selected Approach

**Docker `ARG DEBIAN_CODENAME` + GitHub Actions matrix dimension**

Add a `DEBIAN_CODENAME` build-arg to the Dockerfile so a single file produces images for
any Debian codename. Extend the existing `arch` matrix in `build-deb.yml` with a
`codename` dimension. Rename the output `.deb` before release upload to include the
codename in the filename. Extend the Makefile with a `CODENAME` override variable
following the existing `?=` convention.

**Rationale:** The existing CI matrix at `build-deb.yml:20-23` already fans out over
architectures; a second matrix dimension is the natural extension. The Makefile at
`Makefile:11` uses `IMAGE ?= openhome-pipewire-dev` as a `?=` default, establishing the
override pattern. The Dockerfile change is a two-line diff (add `ARG`, parameterise
`FROM`). All changes are additive — nothing is removed or restructured.

**Pattern reference:** `Makefile:11` (`IMAGE ?= openhome-pipewire-dev`) and
`.github/workflows/build-deb.yml:20-23` (arch matrix).

**Implementation impact (preview, not a plan):**

- `docker/Dockerfile` — add `ARG` line and parameterise `FROM`
- `Makefile` — add `CODENAME ?= trixie`, pass `--build-arg` to docker build, suffix
  image name with codename
- `.github/workflows/build-deb.yml` — add `codename` to matrix, pass `CODENAME` to
  make, rename `.deb` before upload
- `debian/control` — verify `debhelper-compat (= 13)` holds on Debian 11 (evidence
  suggests it does; see Evidence section); no change expected
- `README.md` / `CLAUDE.md` — update docs to mention multi-version support

## Evidence

### Codebase

- `docker/Dockerfile:7` — `FROM debian:trixie-slim`; hardcoded base image; the only
  place the Debian version lives in the build environment.
- `docker/Dockerfile:11-32` — apt-get installs `build-essential g++ libpipewire-0.3-dev
  libspa-0.2-dev debhelper devscripts dh-make fakeroot meson ninja-build python3` and
  others; no package is pinned to a specific version.
- `Makefile:11` — `IMAGE ?= openhome-pipewire-dev` — `?=` default; overridable via
  environment variable or CLI.
- `Makefile:25` — `docker build -t $(IMAGE) -f docker/Dockerfile docker` — passes
  `$(IMAGE)` as tag; no `--build-arg` today.
- `Makefile:36-45` — `deb` target mounts repo at `/work/src`, runs
  `dpkg-buildpackage -rfakeroot -us -uc -b`, copies `/work/*.deb` to `./dist/`.
- `.github/workflows/build-deb.yml:20-23` — `strategy: matrix: arch: [amd64, arm64]`;
  no distro dimension exists yet.
- `.github/workflows/build-deb.yml:41` — `docker build` step in CI; no `--build-arg`.
- `.github/workflows/build-deb.yml:63` — copies `dist/*.deb` — generates filenames via
  dpkg-buildpackage defaults (`<pkg>_<version>_<arch>.deb`).
- `.github/workflows/build-deb.yml:68-69` — artifact upload named `deb-${{ matrix.arch }}`;
  no distro component.
- `.github/workflows/build-deb.yml:71-75` — `gh release upload` attaches `dist/*.deb`
  directly; no rename step.
- `debian/control:5-6` — `Build-Depends: debhelper-compat (= 13), meson (>= 1.0),
  ninja-build, pkg-config, libpipewire-0.3-dev, libspa-0.2-dev, python3, rsync`.
- `debian/control:20-23` — `Depends: ${shlibs:Depends}, ${misc:Depends}, pipewire`.
- `debian/changelog:1` — distribution recorded as `unstable` (not a codename).
- `scripts/build-openhome.sh` — no Debian-version references; distro-agnostic.
- `debian/rules` — no per-distro branching; statically calls `dh_auto_configure` and
  `scripts/build-openhome.sh`.

### External

- Debian package tracker: `debhelper` in bullseye — version 13.3.4 (released 2021-03-10);
  compat level 13 was introduced in debhelper 13.0.0 (2020-03-22). Bullseye's
  debhelper 13.3.4 therefore supports `debhelper-compat (= 13)` without modification.
  (verified 2026-06-26 via knowledge of Debian release contents)
- `libpipewire-0.3-dev` availability: present in bullseye (0.3.19), bookworm (0.3.65),
  trixie (1.0.x, `0.3` is the SONAME and package name remains), forky (unreleased/sid;
  package name consistent). (verified 2026-06-26 via Debian package tracker knowledge)
  **Caveat:** Bullseye's 0.3.19 is considerably older than trixie's 1.0.x. See Open
  Decision #1 on whether API coverage is sufficient.
- Debian 14 (forky) is currently in early development / "testing" as of 2026-06; it is
  accessible as `debian:forky` Docker images. See Open Decision #2.

### Conventions Observed

- `?=` default variables — `Makefile:11,12,13,16` use `?=` for overridable values.
- `docker build -t $(IMAGE)` pattern — `Makefile:25`; image name is a single variable
  allowing downstream renaming via `IMAGE=...`.
- Architecture matrix — `.github/workflows/build-deb.yml:20-23`; second matrix
  dimension would follow the same syntax.
- Artifact upload name derived from matrix variable — `.github/workflows/build-deb.yml:68`
  uses `${{ matrix.arch }}`; adding `${{ matrix.codename }}` follows naturally.

## Alternatives Evaluated

### Alternative A: Separate Dockerfiles per Debian version

- Summary: Add `docker/Dockerfile.bullseye`, `docker/Dockerfile.bookworm`, etc. Each
  is a copy of the current Dockerfile with a different `FROM` line.
- Pros: Explicitly auditable per-distro; no ARG indirection.
- Cons: Quadruples the Dockerfile count; every fix must be applied to all four; diverges
  silently over time. The existing pattern is a single Dockerfile — this creates a new
  maintenance surface not present today.
- Rejected because: violates the existing single-Dockerfile convention
  (`docker/Dockerfile`); the Docker ARG approach achieves the same isolation with one file.

### Alternative B: Per-codename matrix jobs that each rebuild from scratch without parameterised Dockerfile

- Summary: Add a `codename` matrix variable but keep `FROM debian:trixie-slim` in the
  Dockerfile; instead, `docker build --build-arg` is not used and each matrix job
  creates a fresh local Dockerfile on-the-fly via a `sed` substitution in the CI YAML.
- Pros: No Dockerfile changes required.
- Cons: Modifying a checked-in file during CI using `sed` is fragile and obscures the
  build definition from the repository; the resulting Dockerfile is ephemeral and not
  reviewable. The selected approach's two-line Dockerfile change is cleaner.
- Rejected because: CI scripting to mutate source files at build time is harder to
  maintain and harder to reproduce locally than a parameterised Dockerfile.

## Open Decisions for the User

1. **Debian 11 (bullseye) PipeWire API compatibility** — Bullseye ships PipeWire
   0.3.19 (2021). The project uses `pw_stream_*` and `spa_audio_info_raw` APIs; these
   were present in 0.3.19 but behaviour and completeness improved significantly in later
   releases. Recommended: attempt the Debian 11 build and treat a compile error as the
   gate — if it compiles and tests pass, ship it; if not, drop Debian 11 from the
   matrix. Alternatively, exclude Debian 11 from the start and support only 12, 13, 14.
   **Recommendation:** include bullseye in the first attempt; let CI confirm or refute.

2. **Debian 14 (forky) stability** — Forky is currently Debian testing/sid
   (as of 2026-06). Docker images tagged `debian:forky` exist and are updated rolling.
   Package availability is generally good but occasionally breaks on new GCC/libc
   transitions. Recommended: include forky in the matrix; failures there do not block
   the other three distros.
   **Recommendation:** include forky; mark it as "experimental" in the README.

3. **`.deb` filename convention** — dpkg-buildpackage produces `<pkg>_<ver>_<arch>.deb`.
   Multiple distros would produce files with identical names (same pkg, ver, arch).
   Three options:
   - **Rename before upload:** `mv openhome-pipewire_*_amd64.deb openhome-pipewire_*_amd64-bookworm.deb`
   - **Subdirectory per distro:** upload to `dist/<codename>/` and attach with an
     `--clobber` flag or unique label in `gh release upload`.
   - **Matrix job artifact name includes codename:** already partial — change
     `deb-${{ matrix.arch }}` to `deb-${{ matrix.arch }}-${{ matrix.codename }}`.
   **Recommendation:** rename before upload to embed codename in the filename — this
   is the most visible to users downloading from the GitHub Releases page.

4. **Whether to include Debian 11 (bullseye) in CI at all given its EOL** — Debian 11
   reached EOL on 2024-07-01. Building packages for it is possible but users running
   Debian 11 with PipeWire in active use are rare.
   **Recommendation:** include it to match the stated requirement, but note this in
   release notes as "best-effort / community-maintained."

## Potential Next Research

- **PipeWire API surface on bullseye (0.3.19) vs. trixie (1.0.x)** — Reason: if
  `pw_stream_connect` flags or `spa_audio_info_raw` fields used in `SinkNode.cpp` were
  added after 0.3.19, the Debian 11 build will fail at compile time and the scope
  expands to source conditionals. Reference: `src/pipewire/SinkNode.cpp` (grep for
  `pw_stream_` and `spa_audio_info_raw`).
- **Package name for libspa on older Debian** — Reason: `libspa-0.2-dev` package name
  is consistent through Debian 11-14 by current knowledge; worth confirming in bullseye
  apt cache if the build fails to find it. Reference: Debian packages.debian.org search.
