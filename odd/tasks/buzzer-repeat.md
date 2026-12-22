# Feature: repeating buzzer for helmet and short sleeves

## Objective
For infractions 10 (PERSONA SIN CASCO) and 11 (PERSONA CON MANGAS CORTAS): the buzzer sounds within 2 s of the first detection and keeps
sounding every BUZZER_REPEAT_SECONDS while the infraction keeps being detected. It stops by itself when the infraction is no longer seen.
Azure behavior is unchanged (one send per cooldown window). Column code 5 is OUT of scope for this feature (later).

## Problem (verified)
- Today the buzzer sounds once per alert that passes the 180 s cooldown (src/epp_processor.hpp, notify() after allow_now).
- A lost beep is never retried: the port is write-only, there is no ack, and the cooldown blocks the same camera+person+code for 180 s.
- The Nano firmware (firmware/buzzer_nano/buzzer_nano.ino) blocks with delay() while a pattern plays and then flushes the serial buffer
  (`while (Serial.available() > 0) Serial.read();`). Any byte that arrives during a pattern is discarded, so helmet + sleeves at the
  same time sounds only once. Pattern lengths from the firmware: '1' = 1570 ms, '2' = 1320 ms, '3' = 1380 ms.
- Tracker IDs are unstable (same person gets several IDs), so repetition must not be keyed by person ID.

## Design
1. `BuzzerRepeatGate` (pure, injected clock in ms, mutex): key = (camera id, cloud code). `allow(camera, code, now_ms)` returns true
   the first time and then only when now - last_allowed >= repeat_ms. Process-wide accessor + setter, like send_cooldown.hpp.
   Detections arriving every frame while the infraction lasts make the buzzer repeat every repeat_ms; when detections stop, it stops.
2. `BuzzerPacer` (pure, in buzzer.hpp): after a byte is written, the next byte must wait for that pattern's length (+ small margin),
   so the Nano never discards a queued byte. Pattern lengths: '1' 1750 ms, '2' 1500 ms, '3' 1550 ms (firmware length + margin).
   Worst-case wait for a second queued event is about 1.75 s, inside the 2 s target.
3. epp_processor.hpp: the buzzer call moves BEFORE the alert cooldown gate and uses BuzzerRepeatGate; the old call after allow_now is removed.
   The Azure path (cooldown, snapshot, send) is untouched. Debug-only codes 20/21 still `continue` before everything.
4. Config: BUZZER_REPEAT_SECONDS, integer >= 2, default 5. The alert cooldown no longer gates the buzzer for PPE events.
5. The column path in probes.hpp is NOT changed (still notify after its cooldown).

## Constraints
- src/ code -std=c++11; tests c++17. main.cpp, epp_processor.hpp and the Linux worker cannot run on the dev Mac (no GStreamer, serial is Linux only).
- The 2 s warmup after every port open stays (Nano resets on DTR); it is only paid when the port is (re)opened.

## Tasks
- [x] T1 (delegated: new header + pacer + env + tests) BuzzerRepeatGate, BuzzerPacer, BUZZER_REPEAT_SECONDS parsing, host tests. (observed: RED was compile errors for the missing header/symbols; GREEN: buzzer_repeat, buzzer and env_config tests pass on host; both headers pass `-std=c++11 -fsyntax-only`. Not wired: T2.)
- [ ] T2 (delegated: epp_processor, main, worker pacing, docs; not compilable on host) wire gate and pacer, update docs.

## Acceptance criteria
- Host tests pass for the gate, the pacer and the env parsing.
- Read-through: PPE buzzer call is before the cooldown gate and uses the gate; Azure path unchanged; worker waits the pattern length between writes.
- On the Jetson (pending): person without helmet sounds at once and repeats every ~5 s while visible, stops when gone; helmet + sleeves
  together sound both patterns one after the other; Azure still sends once per 180 s.

## Verification
- `g++ -std=c++17 -Wall -Wextra -pthread -o /tmp/test_buzzer_repeat tests/test_buzzer_repeat.cpp && /tmp/test_buzzer_repeat`
- `g++ -std=c++17 -Wall -Wextra -pthread -o /tmp/test_buzzer tests/test_buzzer.cpp && /tmp/test_buzzer`
- `g++ -std=c++17 -Wall -Wextra -o /tmp/test_env_config tests/test_env_config.cpp && /tmp/test_env_config`
- `g++ -std=c++11 -fsyntax-only -Wall -Wextra -pthread -D__linux__ -x c++ src/buzzer.hpp`

## Next step
Launch `implement` for T1.
