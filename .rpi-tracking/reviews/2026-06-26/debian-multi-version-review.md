<!-- markdownlint-disable-file -->
# Review: Expand Debian packaging to Debian 11, 12, 13, and 14

**Related plan:** `.rpi-tracking/plans/2026-06-26/debian-multi-version-plan.md`
**Changes log:** `.rpi-tracking/changes/2026-06-26/debian-multi-version-changes.md`
**Research:** `.rpi-tracking/research/2026-06-26/debian-multi-version-research.md`
**Reviewed at commit:** c7515b57504275e66c0786155bdc52f6e0388e46
**Review date:** 2026-06-26

## Overall Status

✅ Complete

- Critical: 0
- Major: 0
- Minor: 0

## Findings

No findings at confidence ≥ 80.

## Lower-confidence notes (below report threshold)

- Makefile header comment (lines 3–9) lists `make` targets but does not mention the
  new `CODENAME` variable — `Makefile:4` — Confidence: 65/100 — CLAUDE.md documents
  it clearly; a developer reading only the Makefile would need to look at the variable
  block (line 11) or CLAUDE.md to discover the override. Not a convention violation;
  the existing comment style only lists targets, not variables.

## Documented Deviations (not findings)

- `CLAUDE.md` wording — Initial draft of the "default codename" sentence included
  "Debian 13 (trixie)", which would have failed the plan's Step 5.5 `grep 'Debian 13'`
  no-match check. Reworded to "The default codename is `trixie`". Intent preserved,
  criterion satisfied. — Rationale: plan Step 4.1/5.5 (from changes log
  §Additional or Deviating Changes)

## Outstanding (not findings)

Manual success criteria recorded as pending in the changes log — carry forward for
human verification after first CI run:

- **Release assets include per-distro filenames** — Trigger the `build-deb.yml`
  workflow (push to main or open a PR) and confirm build artifacts are named
  `openhome-pipewire_<ver>_<arch>_bullseye.deb`, `_bookworm.deb`, `_trixie.deb`,
  `_forky.deb`; on a release confirm all 8 assets appear in the GitHub Release.
- **Bullseye (Debian 11) build succeeds in CI** — Confirm the `bullseye` matrix jobs
  complete the "Build and run tests" step without a compile error. Bullseye ships
  PipeWire 0.3.19; if API coverage is insufficient the build will fail at compile time
  and scope expands to source conditionals (research §Potential Next Research).
- **Forky (Debian 14) build succeeds in CI** — Confirm the `forky` matrix jobs
  complete. Forky is Debian testing/sid; package availability is generally good but
  may break on GCC/libc transitions.

## Validation Re-run (if performed)

All automated success criteria from the plan were re-run independently:

- `grep -n 'DEBIAN_CODENAME' docker/Dockerfile` — **pass** (lines 7 and 8; ARG correctly precedes FROM)
- `CODENAME=bookworm make -n image | grep 'docker build'` — **pass** (`-t openhome-pipewire-dev-bookworm --build-arg DEBIAN_CODENAME=bookworm`)
- `python3 -c "import yaml; yaml.safe_load(open('.github/workflows/build-deb.yml'))"` — **pass** (YAML valid)
- `grep 'matrix.codename' .github/workflows/build-deb.yml | wc -l` — **pass** (output: 3; build-arg line, rename step, artifact name)

## Follow-Up Work

### Deferred from scope (planned)

- PipeWire API surface on Debian 11 (bullseye 0.3.19 vs trixie 1.0.x) — Source:
  research §Potential Next Research. Relevant only if the bullseye CI job fails to
  compile. Reference: `src/pipewire/SinkNode.cpp` (grep `pw_stream_` and
  `spa_audio_info_raw`).
- `libspa-0.2-dev` package name verification on bullseye — Source: research §Potential
  Next Research. Treat as confirmed until a CI failure proves otherwise.
- C++ source changes for cross-version API compatibility — Source: plan §Out of Scope.
  Activate only if bullseye CI build fails.

### Discovered during review (new)

- `make deb` run locally with a non-default CODENAME produces a `.deb` filename
  without the codename embedded (e.g. `openhome-pipewire_1.0_amd64.deb` regardless of
  `CODENAME=bullseye`). The rename only happens in CI. This is consistent with the
  plan (which put the rename step only in the workflow) and is fine for local use
  since `rm -f dist/*.deb` clears the previous build at `Makefile:39`. Surfaced for
  awareness — not a defect. Severity: informational.

## Iteration Path

✅ Complete → review done. Proceed with commit/merge after clearing the Outstanding
items (manual CI verification after first push).
