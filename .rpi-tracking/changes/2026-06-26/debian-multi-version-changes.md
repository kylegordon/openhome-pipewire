<!-- markdownlint-disable-file -->
# Changes: Expand Debian packaging to Debian 11, 12, 13, and 14

**Related plan:** `.rpi-tracking/plans/2026-06-26/debian-multi-version-plan.md`
**Implementation date:** 2026-06-26
**Cadence:** run-to-handoff

## Summary

Four files were changed to parameterise the Docker build environment and expand CI to
produce separate `.deb` packages for Debian 11 (bullseye), 12 (bookworm), 13 (trixie),
and 14 (forky). The Dockerfile gains a `DEBIAN_CODENAME` ARG with a default of
`trixie`; the Makefile gains a `CODENAME ?= trixie` variable that flows into the
image tag and the Docker build arg; the GitHub Actions workflow gains a `codename`
matrix dimension (×2 arch = 8 jobs), a per-codename `--build-arg`, a `.deb` rename
step that embeds the codename in the filename, and a unique artifact name per job.
CLAUDE.md was updated to remove the Debian 13-only reference and document the
`CODENAME` override.

## Changes

### Added

- (no new files)

### Modified

- `docker/Dockerfile` — added `ARG DEBIAN_CODENAME=trixie` and parameterised `FROM`
  to `FROM debian:${DEBIAN_CODENAME}-slim`
- `Makefile` — added `CODENAME ?= trixie`, changed `IMAGE` default to include
  codename suffix (`openhome-pipewire-dev-$(CODENAME)`), added
  `--build-arg DEBIAN_CODENAME=$(CODENAME)` to the `image:` target
- `.github/workflows/build-deb.yml` — added `codename: [bullseye, bookworm, trixie,
  forky]` matrix dimension; added `--build-arg DEBIAN_CODENAME=${{ matrix.codename }}`
  to "Build toolchain image" step; inserted "Rename .deb to include codename" step
  (renames `*.deb` → `*_<codename>.deb` before upload); updated artifact name to
  `deb-${{ matrix.arch }}-${{ matrix.codename }}`
- `CLAUDE.md` — updated build environment line from "Debian 13 / trixie" to
  "Debian 11–14"; added note documenting the `CODENAME` override variable; updated
  `make image` comment

### Removed

- (none)

## Validation

### Phase 1: Parameterise the Dockerfile

- `grep -c 'DEBIAN_CODENAME' docker/Dockerfile` — **pass** (output: `2`)

### Phase 2: Extend the Makefile

- `make -n image | grep 'docker build'` — **pass** (`-t openhome-pipewire-dev-trixie --build-arg DEBIAN_CODENAME=trixie`)
- `CODENAME=bookworm make -n image | grep 'docker build'` — **pass** (`-t openhome-pipewire-dev-bookworm --build-arg DEBIAN_CODENAME=bookworm`)

### Phase 3: GitHub Actions workflow

- `python3 -c "import yaml; yaml.safe_load(open('.github/workflows/build-deb.yml'))"` — **pass** (YAML valid)
- `grep 'codename:' .github/workflows/build-deb.yml` — **pass** (codename matrix present)
- `grep 'DEBIAN_CODENAME' .github/workflows/build-deb.yml` — **pass** (build-arg present)
- `grep 'name: deb-' .github/workflows/build-deb.yml` — **pass** (artifact name includes both arch and codename)

### Phase 4: Documentation

- `grep 'Debian 13' CLAUDE.md` — **pass** (no match — old sole-target reference removed)
- `grep 'CODENAME' CLAUDE.md` — **pass** (CODENAME variable documented)

### Phase 5: End-to-end build

- `CODENAME=bookworm make image` — **pass** (image `openhome-pipewire-dev-bookworm` built successfully; final layer sha256:a6fe972ef15e…)

### Manual verification (pending human)

- Release assets include per-distro filenames — How to verify: trigger the
  `build-deb.yml` workflow (push to main or open a PR) and confirm build artifacts
  are named `openhome-pipewire_<ver>_<arch>_bullseye.deb` etc.; on a release, confirm
  all 8 assets (4 codenames × 2 arches) appear in the GitHub Release — Status:
  **pending human verification**
- Bullseye (Debian 11) build succeeds in CI — How to verify: check the `bullseye`
  matrix jobs in CI complete the "Build and run tests" step without a compile error —
  Status: **pending human verification**
- Forky (Debian 14) build succeeds in CI — How to verify: check the `forky` matrix
  jobs in CI complete successfully — Status: **pending human verification**

## Additional or Deviating Changes

- `CLAUDE.md` — The sentence added to document `CODENAME` initially included "Debian 13
  (trixie)", which the plan's validation grep would have caught. Reworded to "The default
  codename is `trixie`" to satisfy the `grep 'Debian 13' CLAUDE.md` → no-match criterion.
  - Reason: Plan step 5.5 requires no "Debian 13" match; the intent (document the default)
    was preserved.
  - Trace: Step 4.1 / Step 5.5

## Blockers

(none)

## Release Summary

4 files modified. No new files. No files removed.

To use the new multi-version support locally:
- `make image` — builds trixie toolchain image (unchanged default behaviour)
- `CODENAME=bullseye make image && CODENAME=bullseye make deb` — builds a Debian 11 .deb

CI will now produce 8 build jobs per push (2 arches × 4 codenames) and attach 8 `.deb`
assets to each release. Bullseye and forky build success should be confirmed in the
first CI run after merging this branch.
