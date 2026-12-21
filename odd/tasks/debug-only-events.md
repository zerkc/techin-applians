# Feature: debug-only events (helmet / long sleeves)

## Objective
Cloud codes 20 (PERSONA CON CASCO) and 21 (PERSONA CON MANGAS LARGAS) are compliant events. They must not be sent to Azure,
must not sound the buzzer, and must not appear in the logs unless `DEBUG=true`.

## Problem
Today code 20/21 events go through cooldown, JPEG write and the Azure send, and print `[REGLA COMPILADA]` / `[COOLDOWN]` on every frame.
This floods the console and sends compliant events to Azure (which the business treats as the "email").

## Authorized scope
- `src/ppe_rules.hpp`, `src/epp_processor.hpp`, `src/env_config.hpp`, `src/main.cpp`, a new small debug-flag header
- tests for the above, `.env.example`, README mention
- Out of scope: column path (codes 5/6), infractions 10/11, tracker ID instability, Azure-side filtering.

## Constraints
- Main build uses `-std=c++11` (Makefile `CXXSTD`); tests use c++17. `src/` code must stay c++11 compatible.
- `DEBUG` unset or false = silent for 20/21. Parse with existing `cfg.get_bool`, fail fast on a non-boolean like other flags.
- Infraction events 10/11 keep their current logs, cooldown, buzzer and Azure behavior.

## Tasks
- [x] T1 (delegated, trigger: 2+ files + tests) Add `is_debug_only(rule_code)` in ppe_rules + tests; DEBUG flag (get/set) + env parsing + tests; wire in `epp_processor.hpp` and `main.cpp`; document in `.env.example`.

## Acceptance criteria
- With DEBUG unset/false: no `[REGLA COMPILADA]`, no `[COOLDOWN]`, no snapshot, no Azure send, no buzzer for codes 20/21.
- With DEBUG=true: `[REGLA COMPILADA]` line printed for 20/21, still no Azure send and no buzzer.
- Codes 10/11 unchanged.

## Verification
- `g++ -std=c++17 -Wall -Wextra -o /tmp/test_ppe_rules tests/test_ppe_rules.cpp && /tmp/test_ppe_rules`
- `g++ -std=c++17 -Wall -Wextra -o /tmp/test_env_config tests/test_env_config.cpp && /tmp/test_env_config`

## Next step
Done. Pending: on-device check (GStreamer files not compiled on dev host).
