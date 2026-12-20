# Feature: buzzer-notifier

## Objective
Native C++ buzzer notification: when an alert passes the shared alert cooldown, write one byte to the Arduino Nano buzzer over serial (`/dev/ttyUSB0`, 9600 8N1), with a bounded retry (dead-letter style) so a transient serial error does not lose the alert and a persistent one does not retry forever.

## Problem / Why
The Jetsons trigger the buzzer only by hand (Python one-liner). The C++ app has no serial code (verified: no `ttyUSB`/`termios` in `src/`, nor in the compiled binary). Firmware is versioned at `firmware/buzzer_nano/buzzer_nano.ino` (commit 19afebc).

## Authorized scope
- New `src/buzzer.hpp` (+ test), wiring in `src/epp_processor.hpp`, `src/probes.hpp`, `src/main.cpp`, config in `.env.example`, README note.
- No push. Branch: feat/parametrize-versions.

## Decisions (from user, 2026-12-20)
- One Arduino per Jetson. Feature is **enabled by config** (off by default).
- Retry like a dead-letter queue: **max 3 attempts, 5 s retention**; after that the notification is dropped (never retried again).

## Assumptions (confirm if wrong)
- Config: `BUZZER_ENABLED=1` (default off) and `BUZZER_DEVICE` (default `/dev/ttyUSB0`), read via `envcfg` like the other settings.
- Interpretation: a notification is dropped when it has had 3 failed attempts OR is older than 5 s, whichever first. Retry spacing ~1 s.
- Byte map from cloud code: 10 -> '1' (no helmet), 11 -> '2' (short sleeves), 5 -> '3' (column obstructed). Codes 20, 21, 6 and others do not sound.
- Notification is enqueued right after `alert_cooldown().allow_now(...)` succeeds, so the buzzer shares the cooldown.
- Serial port opened ONCE at startup (Nano resets on open via DTR; wait ~2 s before first write), O_NONBLOCK, reopened on failure. Probe thread must never block: a worker thread drains the queue.

## Constraints
- C++17, header-only style like `send_cooldown.hpp`; pure logic testable on macOS without GStreamer/DeepStream.
- `main.cpp`, `probes.hpp`, `epp_processor.hpp` only compile in the Jetson container: state that as unverified.

## Tasks
- [x] T1 Pure logic + test (observed: RED on stub, then host test exit 0): `buzzer_byte(cloud_code)` mapping and `BuzzerRetryQueue` (injected clock, max attempts 3, TTL 5 s, retry spacing) in `src/buzzer.hpp`, `tests/test_buzzer.cpp`. Route: delegated (new file + tests).
- [x] T2 Serial I/O + worker thread: open/termios 9600 8N1/non-blocking write, reopen on failure, drain queue. Same header. Route: delegated. (observed: macOS build clean; Linux branch syntax-checked with forced `__linux__`; runtime on Linux and Nano NOT run)
  - Defect fixed: while the device was missing, `worker_loop()` retried `open_port()` and paused without ever calling `take_due()`, the only path that dropped expired entries. Notifications therefore stayed queued past the 5 s retention window, the queue grew unbounded, and the `notification dropped` log never appeared. Fix: `BuzzerRetryQueue::drop_expired(now_ms)` (public, returns the count) is called in the open-failure branch before the pause, and logs `[BUZZER] N notification(s) dropped: device unavailable` when N > 0. Covered by host tests in `tests/test_buzzer.cpp`. Linux runtime (`tools/probar_buzzer.cpp` dead-letter check) NOT re-run on Linux yet.
- [x] T3 Config + wiring (observed: host tests and docs done; `main.cpp`, `probes.hpp`, `epp_processor.hpp` NOT compiled, Jetson container needed): env keys in `src/env_config.hpp`/`main.cpp`, enqueue after cooldown in `epp_processor.hpp` and `probes.hpp`, `.env.example`, README. Route: delegated.

- [x] T4 `make test-buzzer`: runs `tests/test_buzzer.cpp`, then `tools/probar_buzzer.cpp` (port access, dead-letter check on a missing port, silent codes, 3 sounds). Route: inline (2 files, ~150 lines, written after the notifier API existed). Host verified: unit tests pass; tool exits 2 with a clear message for BUZZER off, missing device and non-Linux. NOT verified: the Linux serial path and the sound check on a Jetson.

## Acceptance criteria
- Mapping test: 10->'1', 11->'2', 5->'3', all others -> no byte.
- Queue test: success removes the entry; failure retries up to 3 attempts total; entry older than 5 s is dropped; dropped entries are never retried; one failing entry does not block others.
- Disabled by default: no port opened, no thread, no log noise beyond one `[CONFIG]` line.
- Host tests green; Jetson compile and real Nano sound check pending.

## Verification
- `g++ -std=c++17 -Wall -Wextra -o /tmp/t_buzzer tests/test_buzzer.cpp && /tmp/t_buzzer`
- Existing tests stay green (`test_send_cooldown`, `test_env_config`, `test_ppe_rules`).

## Next step
Run `make test-buzzer` on each Jetson with BUZZER_ENABLED=1, then compile the app in the container.
