# Feature: configurable alert cooldown (ALERT_COOLDOWN_SECONDS)

## Objective
One configurable cooldown, `ALERT_COOLDOWN_SECONDS` (default 180), that blocks repeated alerts in ALL alert paths:
the same person (tracker id) or the same column does not fire the same event again inside the window.

## Problem
Today the active build has only hardcoded 10 s windows (evidence: map run 284037f9):
- PPE: `CooldownManager` 10 s per camera+tracker, shared by all PPE codes (`src/epp_processor.hpp:94`, `src/cooldown_manager.hpp:15-35`), then Azure `SendCooldown` 10 s per camera+tracker+code (`src/azure_iot_manager.hpp:105`).
- Column: fixed 10 s per channel (`src/probes.hpp:50,94-96,127-130`), then Azure 10 s per camera+999+code.
- JPEG snapshots are written BEFORE the Azure gate (`src/epp_processor.hpp:95-108`, `src/probes.hpp:150-157`), so snapshots repeat even when telemetry is blocked.
- Original code (git history, `src/ultimo/cooldown_manager.hpp`) used 180 s; 10 s was a live-test reduction (`src/cooldown_manager.hpp:16`).

## Why
Avoid bursts of sends for the same person/column (Azure saturation, 256 KB messages, `events/` full of duplicate snapshots).

## Authorized scope
Active build only: `src/main.cpp` and the headers it includes. Backup folders, `test_laboratorio`, `latestversionsrc` are out of scope.

## Design decisions
- Single gate: key = camera + object/tracker id + event code. A different event code for the same person is NOT blocked (a person without helmet, then with short sleeves, still alerts once each).
- Value: integer seconds, default 180. `0` disables the cooldown (every event passes). Negative or non-integer is a startup error.
- The gate runs BEFORE the JPEG write, so blocked events write no snapshot and send nothing.
- A blocked attempt never resets the timer (existing `SendCooldown` behavior, keep it).
- Column: keep the 10 s sampling cadence (it also drives analysis and background-model updates, `src/analitica_columna.hpp:39-53,75-85`). Only the snapshot+send is gated per camera+code with the cooldown.
- "Sent" means an admitted attempt, not confirmed delivery (same as today).
- Thread safety: one shared mutex-protected instance (`SendCooldown`).

## Constraints
- C++11 compatible in headers compiled by the Jetson toolchain; pure logic stays host-testable (no DeepStream/GStreamer deps).
- Artifacts in English. No `Co-Authored-By`.
- `main.cpp`, `probes.hpp`, `epp_processor.hpp` cannot be compiled on the macOS host (DeepStream). Keep their changes minimal and move decision logic into host-testable headers.

## Tasks
- [x] T0 Map alert decision points (route: delegated `map`, done)
- [x] T1 Core: configurable window + shared instance in `src/send_cooldown.hpp`, tests first (RED then GREEN) in `tests/test_send_cooldown.cpp` (route: delegated `implement`). Observed: `tests/test_send_cooldown.cpp` passes (RED was a compile error, undeclared `alert_cooldown`)
- [ ] T2 Config: read and validate `ALERT_COOLDOWN_SECONDS` in `src/main.cpp`, inject before streaming; test parsing helper in `tests/test_env_config.cpp` if a helper is added (route: delegated). Parser helper `envcfg::alert_cooldown_seconds` passes its test; `src/main.cpp` wiring NOT compiled on host (needs DeepStream/GStreamer)
- [ ] T3 PPE path: single gate camera+tracker+code before JPEG; drop the 10 s `CooldownManager` gate from the active path (route: delegated). Code written; `src/epp_processor.hpp` NOT compiled on host
- [ ] T4 Column path: keep 10 s sampling, gate snapshot+send per camera+code (route: delegated). Code written; `src/probes.hpp` NOT compiled on host
- [x] T5 Docs: `.env.example` and README "Configuration" table (route: delegated). Written and re-read; no automated check

## Acceptance criteria
- Same camera+tracker+code: second attempt inside the window is blocked, allowed at exactly the window boundary.
- Different code or different tracker or different camera: independent.
- `ALERT_COOLDOWN_SECONDS=0` passes everything; negative or `abc` fails at startup with a clear message.
- Blocked events write no JPEG and send nothing, for both PPE and column.
- Default is 180 when unset or empty.

## Verification commands
- `g++ -std=c++17 -Wall -Wextra -o /tmp/t_cd tests/test_send_cooldown.cpp && /tmp/t_cd`
- same pattern for `test_env_config`, `test_ppe_rules`, `test_azure_settings`, `test_fps_meter`
- Jetson (user): `make run` with `ALERT_COOLDOWN_SECONDS=20`, confirm repeated alerts are blocked and logged.

## Commits
- 214dc6b feat: add ALERT_COOLDOWN_SECONDS (T1-T5 code; T2-T4 pending Jetson build)

## Next step
Build on the Jetson (`make run` with ALERT_COOLDOWN_SECONDS=20) to close T2-T4; then push.

## Key Learnings
1. PPE keys on the cloud code (20/10/11/21) and column on 5/6, the same value Azure receives as `frameNro`, so the gate key and the telemetry key match.
2. The Azure-side cooldown was removed because `SendCooldown::allow` records on admission, so a second check on the same shared key would block the event the upstream gate had just admitted.
3. A window of 0 returns true without recording, so disabling the cooldown leaves no state behind.
4. `ALERT_COOLDOWN_SECONDS` is validated twice: the parser rejects negative and non-integer values at startup, and `set_alert_cooldown_seconds` rejects negatives with `std::invalid_argument`.
5. `main.cpp`, `probes.hpp`, `epp_processor.hpp` and `azure_iot_manager.hpp` were not compiled on this host (no DeepStream/GStreamer or OpenSSL headers), so they need a Jetson build.
