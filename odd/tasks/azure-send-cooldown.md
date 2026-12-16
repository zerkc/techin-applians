# Feature: azure-send-cooldown

## Objective
Restore master's last-line anti-saturation filter at the single Azure send entry point, and the >240 KB size warning.

## Problem
master `src/azure_iot_manager.hpp` had `verificar_cooldown(camara_id, object_id, frame_num, 10)` (key camara_object_frame, 10 s) and a warning for base64 > 240000 bytes. The branch was built from the older Jetson 2 snapshot (74172c5) and lacks both. Paths without their own cooldown (probes.hpp column send, epp_utils.hpp) are unprotected.

## Authorized scope
- `src/send_cooldown.hpp` (new, pure, host-testable), `tests/test_send_cooldown.cpp` (new), `src/azure_iot_manager.hpp`, `README.md` (one short note).
- Branch `feat/parametrize-versions`. No push.

## Constraints
- Behavior identical to master: key `camara_id_object_id_frame_num`, window 10 s, mutex-guarded, order in send: enabled() -> base64 empty -> cooldown -> size warning -> build/send.
- Disabled Azure must NOT record cooldown entries.
- Clock injected into the pure logic for tests (no sleeps).
- English artifacts; payload unchanged.

## Tasks
- [x] T1 Pure SendCooldown + host test (RED first)
- [x] T2 Wire into azure_iot_manager.hpp + size warning + README note (azure_iot_manager.hpp not compiled on macOS; verified by diff reading only)
- [x] T3 Verify + work-unit commit (host tests green, diff reviewed)

## Verification
- `g++ -std=c++17 -Wall -Wextra -o /tmp/test_send_cooldown tests/test_send_cooldown.cpp && /tmp/test_send_cooldown`
- other host tests still pass; azure_iot_manager.hpp not compilable on macOS (curl/openssl).
