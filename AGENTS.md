# AGENTS.md — Radiance (pwnedbygary fork)

> **Repository:** `pwnedbygary/radiance` (GitHub fork)
> **Upstream:** `https://codeberg.org/StillDeadcode/radiance` (`docs/UPSTREAM.md`)
> **Live host:** cachy-pwn / RX 9070 XT (gfx1201) / Radiance container `radiance-tp1`
> **Scope:** Operating manual for LLM coding agents editing, reviewing, testing, and syncing this fork.

---

## 1. Mission & Operating Principles

1. **Preserve fork identity.** This fork adds the persisted settings UI (fleet + per-model policy), explicit model Park/Unload/Load controls, model rename, and correct driver-level VRAM release on park/unload. Upstream changes must not silently regress these features.
2. **Evidence over assumption.** Read the target source, tests, config, and recent commits before changing anything. Do not guess YAML keys, API routes, dashboard bindings, or Docker mounts.
3. **Minimal, surgical diffs.** Change only what the task requires. Avoid unrelated formatting sweeps, broad refactors, or renames, especially in vendored trees (`vendor/`, `lib*`, `kernelcommon/`).
4. **Upstream is a merge source, not an overwrite.** Never rebase, reset, or force-push `main` to match upstream. Merge upstream into a branch/PR so our commits and history stay intact (`docs/UPSTREAM.md`).
5. **Verification honesty.** Distinguish compiled, host-tested, live-container-tested, and inspected-only. Never claim live VRAM/UI behavior from code reading alone.
6. **The live config and model service are user state.** Do not clobber `/home/garyb/radiance-compose/config/radiance.yaml`, user-selected settings (currently `ttl: 15m`, `park: disk`, `queue-reserve: 4`), running models, or the Docker image tag without reason.

---

## 2. Repository Map & Toolchain

| Path | Responsibility | Sensitivity |
| :--- | :--- | :--- |
| `core/fleet/` | Fleet scheduler, model lifecycle, YAML config & settings/rename routes | High — our fork changes live here (`fleet.cpp`, `config.{h,cpp}`, `yaml_edit.{h,cpp}`) |
| `core/device/` | HIP/AQL backend, paging/parking (`paging.cpp`, `dispatch.cpp`, `aql.cpp`, `hip.cpp`) | Critical — spare VRAM handles (`g_spares`, `trim_spares`) matter for actual VRAM release |
| `core/server/` | HTTP/OpenAI API, admin routes, history/dashboard (`dashboard_page.h` is generated) | High |
| `core/sched/`, `core/engine*`, `core/place/`, `core/mem/` | Scheduler, engine bringup/serving, placement, memory | Critical |
| `dashboard/` | React + Vite + Tailwind dashboard source; builds to `dist/index.html` | High — must stay in sync with embedded page |
| `tests/` | C++ unit/suite tests, page rules, artifact hashes | High — `tests/ARTIFACTS` pins `dashboard_page.h` |
| `docs/` | User/operator documentation (`MULTIMODEL.md`, `UPSTREAM.md`, `GUIDE.md`, …) | Medium |
| `scripts/` | Helper scripts (including `upstream-sync.sh`) | Medium |
| `Dockerfile`, `docker/`, `core/…/CMakeLists.txt` | Engine/container build | High |
| `vendor/`, `lib*`, `kernelcommon/`, `arch/`, `abi/` | Vendored/architecture code | Low unless the task targets them |

### Toolchain & environment (cachy-pwn)
- **Engine build:** C++20 + HIP (ROCm 10.1), CMake + Ninja, g++-14. Host backend (`-DRAD_WITH_HIP=OFF`) works for unit tests.
- **Local host cmake (when present):** `/tmp/opencode/cmake/bin/cmake`; host test build dir `/home/garyb/radiance-build-host`.
- **Dashboard:** Node/npm in `dashboard/`. `npm ci && npm run embed` rebuilds `dashboard/dist/index.html`, writes `core/server/dashboard_page.h`, and updates `dashboard/THIRD-PARTY-LICENSES.txt`.
- **Live container:** `radiance-local:2.12.0-ui` (upstream `stilldeadcode/radiance:latest` with our rebuilt `/opt/radiance/bin/radiance`), compose `/home/garyb/radiance-compose/tp1.yaml`, config source `/home/garyb/radiance-compose/config/radiance.yaml` mounted rw at `/etc/radiance/radiance.yaml`.
- **Docker note:** the host's Docker bridge networking is broken; run one-off containers with `--network host`. The ROCm build image is `docker.io/rocm/dev-ubuntu-24.04:10.1.0-full`; ccache lives at `/home/garyb/radiance-ccache`.
- **Data/temp:** `/tmp` is a 16 GiB tmpfs; keep build trees/additional artifacts on `/home` or `/tmp/opencode` only as appropriate. Never commit `build*/`, `node_modules/`, `dist/`, or generated model files.

### Build & test commands

```sh
# Dashboard build + embed (required after ANY dashboard source change)
cd dashboard && npm ci && npm run embed
cd .. && sh tests/artifact_sums.sh . --record core/server/dashboard_page.h

# Dashboard/page tests (from a configured CMake build dir)
ctest --test-dir /home/garyb/radiance-build-host \
  -R "yaml_edit|fleet_config|dashboard_page|artifact_sums|page_rules" --output-on-failure

# Filter example for relevant fleet tests
ctest --test-dir /home/garyb/radiance-build-host -R "fleet|yaml_edit|dashboard" --output-on-failure

# Official upstream build script (full reproducible image; heavy)
docker/build.sh

# Local fork deployment: ROCm binary + derived radiance-local:<version>-ui image
# (uses scripts/radiance-rocm-container-build.sh; PULL_BASE=1 refreshes the runtime image)
scripts/build-local-radiance.sh

# Live container check
cd /home/garyb/radiance-compose
docker compose -f tp1.yaml up -d --force-recreate
docker logs --tail 50 radiance-tp1
```

After engine code changes the running image must be rebuilt with `scripts/build-local-radiance.sh` (ROCm container with FFmpeg 8.1.3 at `/opt/ffmpeg`, configure with `-DRAD_WITH_HIP=ON -DRAD_WITH_FFMPEG=ON -DRAD_GPU_TARGETS=gfx1201`, build target `radiance`, strip, copy into a derived image from `stilldeadcode/radiance:latest`). It writes `/home/garyb/radiance-build-docker/radiance` and tags `radiance-local:<version>-ui`. Update `RADIANCE_IMAGE` in `/home/garyb/radiance-compose/.env` if tagging a new image.

---

## 3. Fork-Specific Invariants

1. **Settings write directly to `radiance.yaml`.**
   - `POST /admin/models/:name/settings` and `POST /admin/settings` edit the mounted YAML through `yaml_edit.cpp`, validate with the normal config checks, write atomically, hot-reload, and roll back on failure.
   - Preserve comments, ordering, indentation, and CRLF. Do not replace the YAML with a serializer dump.
   - Settings must survive container recreation/restart (they live in the host-mounted file, not memory-only overrides).
   - `ttl_seconds` is always emitted by `/admin/fleet`; `0` means Never.
2. **Model rename (`POST /admin/models/:name/rename`).**
   - Renames the model key under `models:`; updates `pool:`, `together:`, and `exclusive:` references; removes the new name from the model's own aliases if present; keeps the old id as an alias for backward compatibility.
   - Routes for `/admin/models/:name/rename` and `/settings` must be registered **before** the generic `/admin/models/:name/:action` route, or the generic handler intercepts them.
   - Renaming a loaded model may unload/reload it through reload; warn in UI if relevant.
3. **Park/Unload must actually release VRAM to the driver.**
   - `Fleet::park()` and `Fleet::unload()` call `trim_spares(...)`; otherwise decommitted chunks remain as process-owned spare handles (`core/device/aql.cpp`) that Radiance counts as free but the kernel/Noctalia still counts as used.
   - Verify with `/sys/class/drm/card1/device/mem_info_vram_used` and `/proc/<pid>/fdinfo/*` (`drm-memory-vram`), not only Radiance's `free_bytes`.
   - Explicit `park` follows the model's `park:` policy and falls back to full unload when parking is disabled or declined.
4. **Dashboard embed ring.**
   - Never edit `core/server/dashboard_page.h` by hand; edit `dashboard/src/**`, run `npm run embed`, then re-record `tests/ARTIFACTS` with `tests/artifact_sums.sh`.
   - `dashboard_page`, `artifact_sums`, and `page_rules` must pass after UI changes.
   - New API fields read by the dashboard must be declared in `dashboard/src/lib/api.ts`; the embed check enforces route field declarations for listed interfaces.
5. **UI consistency.** Use existing shadcn/Base UI components, Tailwind tokens, and theme variables. Support dark/light themes. Keep dialog actions accessible (labels, keyboard `Esc`, `Ctrl+,` for Settings).
6. **Docker config mount.** `tp1.yaml` mounts `./config` (not read-only `configs:`) so the container can write `radiance.yaml` atomically. Do not restore the read-only `configs:` mount unless settings persistence is redesigned.

---

## 4. Upstream Sync & Change Workflow

- Remotes: `origin` = `pwnedbygary/radiance`, `upstream` = `https://codeberg.org/StillDeadcode/radiance`.
- Manual sync:
  ```sh
  scripts/upstream-sync.sh --check   # list new upstream commits
  scripts/upstream-sync.sh           # merge upstream/main into current branch
  ```
- Automated: `.github/workflows/upstream-sync.yml` runs weekly and on `workflow_dispatch`, opens/updates an `upstream-sync` PR when clean, or opens/updates an **Upstream sync conflict** issue when conflicted. It never writes to `main`.
- Conflict protocol: resolve conflicts in a feature branch by keeping our fork invariants (§3) while adapting to upstream APIs; update docs/tests/embedded dashboard; rebuild and live-test before merging. Do not discard our settings/rename/park changes to take upstream wholesale.
- Our changes go through branches and PRs merged into `main`; write PR descriptions in markdown, include tests and screenshots for UI changes (`docs/screenshots/`), and link related issues/PRs where appropriate.

---

## 5. Per-Change Gate

Applies to every agent-authored code, test, doc, or config change:

1. **Scope.** State one bounded objective, prerequisites, files/paths, invariants touched, acceptance checks, and stop conditions. Check branch, HEAD, `git status`, upstream state, and live container/model state first. Preserve unrelated work.
2. **Implement.** Make the minimum evidence-justified change. Do not leave diagnostic scaffolding or unsafe debug hooks.
3. **Check proportionately.**
   - Behavior changes: add/update failing-before/passing-after tests where practical (e.g. `tests/yaml_edit_test.cpp`, `tests/fleet_config_test.cpp`).
   - Dashboard: `npm run build`, `npm run embed`, record artifact hash, run page tests.
   - Engine routes/fleet: rebuild host tests where possible; live-verify against the container via guarded `/admin/*` routes and inspect `/admin/fleet`, logs, sysfs VRAM.
   - Record exact commands, outcomes, and checks not run (with reason).
4. **Snapshot & review.** Before committing non-trivial changes, inspect `git diff`/`git status`, stage explicit paths (avoid `git add -A` sweeps), and where an independent reviewer/subagent is available, have it recompute the diff/checks read-only. If independent review is unavailable, say so; do not claim it occurred.
5. **Commit & publish.** Commit with a clear message summarizing what/why and verification. Push non-force to a feature branch or via PR into `main`. After merge, update local `main` from `origin`. Never push force to `main` or rewrite shared history.
6. **Report.** Deliverable, changed files, exact commands/results, live verification evidence, remaining limitations/blockers.

### Package handoff template (when delegating/reviewing)

```text
Scope and invariants:
Base revision / exact paths + diff hashes:
Verified observations and commands:
Derived results / assumptions:
Remaining hypotheses or unknowns:
Changed files:
Checks run and results:
Checks not run and why:
Reviewer verdict / findings (if independent review used):
Commit / PR / publication status:
Remaining blockers and next step:
```

---

## 6. Agent Orchestration & Local Radiance

- **Provider:** local Radiance at `http://127.0.0.1:8000/v1` (requires bearer key from `/home/garyb/radiance-compose/.env`; never print or commit it).
- **Single-slot worker model:** `radiance/qwen4-uncensored-iq4r` (and the `qwen4` pool) have `max-num-seqs: 1`. Run **strictly one** Radiance worker/subagent request at a time; never parallelize onto the single slot. Other providers (e.g. `deepseek`) can run in parallel.
- **Destructive actions kill workers:** unloading/parking/restarting `radiance-tp1` while a Radiance subagent is running terminates that subagent's request. Wait for subagent completion before any `unload`, `park`, container recreate/restart, or config reload that reconfigures its model.
- **Unload before heavy builds:** free the model/host RAM before large C++/HIP/clang builds (host has ~30 GiB RAM shared with pinned host pools and swap pressure). Stop or unload IQ4R first when no Radiance worker is active.
- **Bounded waits:** never leave a delegated shell wait unbounded. Wrap waits in `timeout` or a counted retry loop with a failure exit; confirm the target process/container exists before waiting; after repeated failure stop with the verbatim error and artifact path instead of unrelated workarounds.
- **Worker contract:** bounded task, exact files/paths, deliverables, budget/stop rule; worker touches only its assigned worktree/directory, does not commit/push unless told, no destructive git/cleanup outside `/tmp/opencode`, no secrets.

---

## 7. Prohibited Actions

- Force-pushing or rebasing `main`; resetting/clobbering the user's config, model settings, or unrelated work.
- Editing `core/server/dashboard_page.h` manually or committing without regenerating/recording the artifact hash after dashboard source changes.
- Restoring the read-only Compose `configs:` mount for `radiance.yaml`, breaking settings persistence.
- Removing `trim_spares()` from park/unload, or claiming VRAM is freed based only on Radiance's internal free figure.
- Committing secrets (`RADIANCE_API_KEY`, GitHub tokens, `.env` contents), build trees, `node_modules/`, model files, or generated binaries.
- Shipping temporary debug hooks/logging, silently skipping tests, or logging user secrets/tokens.
- Running multiple `radiance/qwen4-*` requests concurrently against the single-slot local engine.
- Blindly overwriting fork changes during upstream syncs; resolve conflicts explicitly against §3 invariants.

---

## 8. PR & Documentation Expectations

- UI or user-facing behavior changes: include concise markdown summary, verification notes, and screenshots when applicable (`docs/screenshots/*.png` referenced from the PR body).
- API/config changes: update `docs/MULTIMODEL.md` (admin routes, config keys) and/or other docs in the same change.
- Keep `README`/docs honest about fork features and upstream tracking (`docs/UPSTREAM.md`).
- Link the PR/issue to the working session per OpenChamber guidance where available.
