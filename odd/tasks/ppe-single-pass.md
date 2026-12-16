# Feature: ppe-single-pass (perf plan P5)

## Objective
Evaluate PPE rules once per frame instead of once per object, with identical emitted events.

## Problem
`src/probes.hpp` (~112-118) calls `evaluar_detecciones_gabinete(...)` inside `for each obj`; each call (src/epp_processor.hpp) rescans ALL objects of the frame twice (collect accessories, then match persons). With N objects the work and the console output repeat N times (O(N^2)); duplicates of "[REGLA COMPILADA]" / "[COOLDOWN ADAPTABLE]" in the logs. Measured probe_ms is only 0.0-0.3, so the gain is CPU in crowded scenes and log noise, not FPS.

## Authorized scope
- `src/ppe_rules.hpp` (new, pure, no GStreamer/DeepStream types), `tests/test_ppe_rules.cpp` (new), `src/epp_processor.hpp`, `src/probes.hpp` (call site only).
- Branch `feat/parametrize-versions`. No push.

## Constraints (behavior preservation)
- Same rule mapping: component 2 (helmet): class 0 -> code 1 "PERSONA CON CASCO", class 1 -> code 2 "PERSONA SIN CASCO"; component 3 (sleeves): class 0 -> code 4 "PERSONA CON MANGAS LARGAS", class 1 -> code 3 "PERSONA CON MANGAS CORTAS". Cloud map: 1->20, 2->10, 3->11, 4->21.
- Persons: component 1, class 0, confidence*100 >= 15 (strictly `< 15` skipped).
- Intersection test unchanged (inclusive: x_right >= x_left && y_bottom >= y_top), box ints from truncation as today.
- Same side effects on the metadata (free display_text for accessories and persons, border_width = 1 for evaluated persons), done once.
- Same cooldown semantics: CooldownManager is still consulted per (person, matching accessory) in the same order as before, event crop/JPEG/base64/Azure send unchanged. Log text unchanged; only the duplicates disappear.
- Evaluate only when the frame has at least one object (same as today, where the call happened per object).
- `camara_index` heuristic in probes.hpp stays as is.

## Tasks
- [x] T1 Pure `ppe_rules.hpp` (match persons vs accessories -> list of events) + host test (RED first)
- [x] T2 Rewire epp_processor.hpp (collect once -> pure match -> act) and probes.hpp (one call per frame) — NOT compiled (no GStreamer/DeepStream on macOS); verified by diff reading only
- [x] T3 Verify + work-unit commit (host tests green, diff reviewed; Jetson before/after pending)

## Acceptance
- Host test covers rule mapping, conf threshold boundary (14.99 skipped, 15.0 kept), intersection inclusive edges, non-matching boxes, several accessories on one person, several persons, empty inputs, ordering of events (person order then accessory order).
- Diff shows exactly one evaluator call per frame.
- main.cpp/probes.hpp/epp_processor.hpp not compilable on macOS; reported as not verifiable.

## Jetson validation (user)
Run `make bench` before/after in the same scene: the count of "[REGLA COMPILADA]" lines per event must drop to one per (person, accessory) per frame; emitted events (operario_*.jpg) must be the same.
