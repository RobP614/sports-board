# OTA Release Pipeline (Phase 6 release CI, pulled forward) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Pushing a tag such as `v0.2.0-beta.1` builds the firmware on GitHub and publishes it. The dev board then updates itself overnight with no USB cable, and Rob can see which version it runs without serial.

**Architecture:** The board side already exists:
- `firmware/src/ota.cpp`: nightly check at 03:00 ET plus 0-45 min, sha256 verify, rollback within 20 min.
- `relay/src/index.ts:109`: `/firmware/<channel>.json` reads `beta.json` / `stable.json` from the GitHub release tagged `channels`.

The only missing piece is `.github/workflows/release.yml`, which builds on tag, publishes the release and writes the channel manifests. Port it from the Bills board's working workflow; the Bills repo is read-only reference and must not be edited. Seeing the version without USB needs no new code: every board request already sends `User-Agent: SportsBoard/<FW_VERSION>` (`relay.cpp:51`), and `wrangler tail` shows it.

**Tech Stack:** GitHub Actions (built-in `GITHUB_TOKEN` only, no secrets), PlatformIO, `gh`, jq.

**Spec:** docs/SPEC.md §7.6 (OTA, channels, rollback) and §9 phase 6 (release CI part only; the soak and `stable` promotion stay in Phase 6).

## Global Constraints
- **Tags** are `vMAJOR.MINOR.PATCH[-prerelease]`.
  - A prerelease tag writes `beta.json` only. A release tag writes `beta.json` and `stable.json`.
  - A tag containing `-bad` builds with `BB_FAIL_VALIDATION=1`. This is the rollback test.
- **Channels:** env `dev` = `beta` (Rob's bench board today); env `rob` = `stable`. Assets are `firmware-beta.bin` / `firmware-stable.bin`, each with a `.sha256`.
- **Manifest** is `{version, url, sha256}`: 64-hex sha256, https URL on `github.com/RobP614/sports-board/releases/download/<tag>/`. It lives on the release tagged `channels` (prerelease, never "latest").
- **The board updates only when** the manifest version is a newer SemVer, at 03:00-04:30 ET, no game is `in` or starting within 3 h, and `/board` succeeded that cycle.
- **No secrets anywhere:** not in the workflow, the binaries or the release notes. The HockeyTech key stays only in the Worker secret. Never put WiFi network names or home IPs in docs or logs.
- **Hands off the Bills board:** never touch the Bills repo, bills-board-relay, Bills releases or Bills OTA channels.
- **Git:**
  - Push only `phase-1` and the tags this plan names. Never stash, reset or switch branches.
  - Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus
1. **The `channels` release is missing on the first run.** The workflow creates it before uploading, otherwise the first manifest upload fails. This is checked in Task 2, step 3.
2. **Ordering:** a `-bad` tag sorts below the matching `-beta` tag (`0.2.1-bad.1` < `0.2.1-beta.1`), so a later good beta supersedes it. Checked in Task 3 with the board's own SemVer test.
3. **A firmware string that shouldn't be public:** the binaries are public. Task 1, step 2 scans the built `.bin` for the key prefix and for anything from `.local-research/`.
4. **The board is mid-game at 03:00 (West Coast overtime):** the existing guard skips that night. Nothing changes; it is noted for Rob.
5. **First-ever OTA on this board:** the install fails or the image doesn't validate. The rollback test in Task 3 proves the board comes back without USB.

---

### Task 1: Release workflow

**Files:**
- Create: `.github/workflows/release.yml`
- Modify: `firmware/tools/version.py` (only the docstring wording "Bills Board" → "Sports Board", if present; `LOCAL_VERSION` stays `0.1.1`)

**Interfaces:**
- Consumes:
  - `firmware/tools/version.py` reads `BB_VERSION` and `BB_FAIL_VALIDATION`;
  - PlatformIO envs `dev`, `rob`, `native`;
  - output path `firmware/.pio/build/<env>/firmware.bin`.
- Produces:
  - release `<tag>` with assets `firmware-beta.bin(.sha256)`, `firmware-stable.bin(.sha256)`;
  - release `channels` with `beta.json` and, for non-prerelease tags, `stable.json`.

- [ ] **Step 1: Write `release.yml`** as a port of `/Users/robphillips/Documents/Bills/.github/workflows/release.yml` (read only).
  - Keep: the semver check, `pio test -e native`, concurrency group, the `channels` bootstrap and the manifest jq.
  - Changes:
    - build envs `dev` and `rob` (not `mom`);
    - the stable asset comes from `.pio/build/rob/`;
    - release notes say "Sports Board firmware", naming the dev board (beta) and Rob's board (stable);
    - concurrency group `release-sports-board`.
- [ ] **Step 2: Local proof without GitHub:**
  - Run `cd firmware && BB_VERSION=0.2.0-beta.1 pio run -e dev && BB_VERSION=0.2.0-beta.1 pio run -e rob`. Expected: both build, and the log prints `version.py: FW_VERSION=0.2.0-beta.1`.
  - Then `strings .pio/build/dev/firmware.bin | grep -c -i -e hockeytech -e "AIza"`. Expected: `0`.
- [ ] **Step 3: Lint:** `actionlint .github/workflows/release.yml` if installed; otherwise run `python3 -c "import yaml,sys; yaml.safe_load(open(sys.argv[1]))" .github/workflows/release.yml`. Expected: no output.
- [ ] **Step 4: Commit** `.github/workflows/release.yml` (plus `version.py` if touched): "Release CI: tag builds dev/rob firmware, GitHub Release, channel manifests".

### Task 2: First beta release (needs Rob's OK; approving this plan is that OK)

**Files:** none. This task is git, GitHub and the relay.

- [ ] **Step 1:** `git push origin phase-1`. Expected: the 44+ local commits reach `origin/phase-1`.
- [ ] **Step 2:** `git tag v0.2.0-beta.1 && git push origin v0.2.0-beta.1`. Then `gh run watch -R RobP614/sports-board $(gh run list -R RobP614/sports-board -w "Release firmware" -L1 --json databaseId -q '.[0].databaseId')`. Expected: success.
- [ ] **Step 3:** `gh release view channels -R RobP614/sports-board --json assets -q '.assets[].name'`. Expected: `beta.json` and no `stable.json`.
- [ ] **Step 4:** `curl -s https://sports-board-relay.robp614.workers.dev/firmware/beta.json`. Expected:
  - `version` is `"0.2.0-beta.1"`;
  - `sha256` matches `firmware-beta.bin.sha256` on the release;
  - the response header `x-relay-cache` is `channels`.
  - Also `/firmware/stable.json` still gives the 0.0.0 fallback.
- [ ] **Step 5:** Record in docs/SPEC.md §7.6 one line: "Release CI live 2026-12-06 (`v0.2.0-beta.1`)". Commit.

### Task 3: The board updates itself, then proves rollback (no USB)

**Files:** relay/test/fixtures/ahl/FIELD_NOTES.md is not the place for this. Add a short "OTA log" section to docs/SPEC.md §7.6 notes, with versions and dates only.

- [ ] **Step 1: Night 1.** The board must be on power and WiFi; USB unplugged is fine. Between 03:00 and 04:30 ET it fetches `beta.json` and installs.
  - Check later with `npx wrangler tail --format json`, filtered to `.event.request.headers["user-agent"]` only (never IPs).
  - Expected: `/board` requests from `SportsBoard/0.2.0-beta.1`, and none from `SportsBoard/0.1.1` after 04:30.
- [ ] **Step 2: Rollback test (night 2).** Tag `v0.2.1-bad.1` and push it. That night the board installs it, it never validates, and within 20 min the board reverts.
  - Expected UA sequence: `0.2.1-bad.1` for at most 20 min, then back to `0.2.0-beta.1`.
  - The next night it tries again, up to `OTA_MAX_ATTEMPTS` = 3 nights.
- [ ] **Step 3:** After the rollback is seen, tag `v0.2.1-beta.1` from the same commit. It sorts above `0.2.1-bad.1`, so the next night the board installs it and stops retrying the bad one.
  - Expected UA: `SportsBoard/0.2.1-beta.1`.
- [ ] **Step 4:** Note the three results with their dates in SPEC §7.6 and commit. Tell Rob that firmware changes from now on ship by tag, with no USB.

**Out of scope (stays in Phase 6):** the soak through a Sabres night, an Amerks away night and an overlap night; the `stable` release for Rob's board; turning `ALLOW_MOCK` off; an on-demand "update now" trigger. Today that trigger is serial `u` (USB), or waiting for 03:00.
