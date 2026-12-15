# Feature: cleanup-and-readme

## Objective
Review the DeepStream C++ EPP project, make the C++ build reproducible, remove dead files, document how to run it.

## Authorized scope
Delete unused backups, binaries, generated outputs and old models (git-tracked, recoverable). Add Makefile + README.md. No push / PR.

## Tasks
- [x] T1 Map project (inline + map subagent)
- [x] T2 Remove backups, snapshots, binaries, runtime outputs, unreferenced old models (route: inline git rm)
- [x] T3 Add root Makefile for app, test_video and custom parser libs; update .gitignore (route: delegated implement)
- [x] T4 Write README.md (route: delegated implement)
- [x] T5 Verify with `make -n` (cannot compile on macOS: no DeepStream/CUDA; dry run only, see Verification evidence)

## Acceptance
- Active configs still resolve every referenced model, label and custom lib.
- `make -n` expands without errors.

## Verification evidence (macOS, dry run only)
- `make -n all`: expands to 4 g++ commands (2 compile, 2 link) plus `mkdir -p`; exit 0; no `No rule` or `missing separator` errors.
- `make -n clean`: `rm -rf bin build`; exit 0.
- `make -n -B libs`: expands to the 3 parser `.so` builds; exit 0. Plain `make -n libs` reports "Nothing to be done" because the tracked `.so` files are up to date.
- `make help`: prints targets and variables; exit 0.
- `grep -n 'ADMUX\|PrimaryKey\|VqFl' README.md Makefile`: no matches.
- `git check-ignore`: `build/`, `bin/`, `events/*.jpg`, `*.log`, `__pycache__/`, `*.o`, `*.d` ignored; `events/.gitkeep`, tracked `.so` and `.engine` files not ignored.
- Not verified: actual compilation and linking (needs DeepStream 7.0, CUDA, GStreamer dev headers on Jetson). `pkg-config` gstreamer flags are empty on this macOS host, so the dry-run commands lack GStreamer flags. C++ standard `c++11` is unverified for `src/*.cpp`.
- Scope: only `Makefile`, `README.md`, `.gitignore` and this file changed. `.atl/` was already untracked before this task and was left alone.

## README revision evidence (T4 rewrite, 2026-12-14)
- Scope: only `README.md` and this file edited for this revision. No source, config or Makefile changes. Nothing staged or committed.
- Discrepancies found while documenting (code is source of truth, not changed here):
  - Cooldown: `src/cooldown_manager.hpp:17` sets 10 seconds. Older notes said 3 minutes.
  - Event rule: `src/epp_processor.hpp` treats rule codes 1-4 alike. Class 0 (compliant) matches also save JPEGs and send telemetry, subject to cooldown. Older notes said events fire only for class 1.
  - Tracker config: active code loads the DeepStream samples copy of `config_tracker_NvDCF_perf.yml`, not `configs/config_tracker_NvDCF_perf.yml`.
- Secrets: hardcoded Azure `SharedAccessKey` values also exist in `test_premium_azure.py`, `test_ping_azure.py`, `test_payload_azure.py`, `test_plano_azure.py` and `prueba-iot/prueba_jetson.py`, not only in `src/`. Values not recorded here. Rotation recommended.
- Not verified: any build or run on the Jetson (no DeepStream/CUDA on this host). JetPack 6.0 / L4T 36.x is inferred.

## Next step
Review on Jetson: `make` then `make libs` (check `git diff --stat`), then run `bin/techint_app` and `bin/techint_test_video` with a sample video.
