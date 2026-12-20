# Feature: Column obstruction detection via block NCC + temporal persistence

## Objective
Detect objects (helmets, tools) left under the machine columns robustly against lighting changes (open door, dawn/dusk, hard shadows).

## Problem
`calcular_cambio_base_columna` (src/analitica_columna.hpp) compares per-pixel chromaticity against an EMA background (ALPHA=0.02). Door light changes color, not only brightness, and slow drift absorbs forgotten objects into the background.

## Authorized scope
- src/analitica_columna.hpp (rewrite detection core)
- src/probes.hpp (only the column check call site, ~lines 143-145)
- tests/test_analitica_columna.cpp (new, standalone g++ test)

## Constraints
- Sampling cadence (10 s) unchanged; persistence counted in samples.
- Keep ROI_CAM0/ROI_CAM1 coordinates and helper functions.
- Artifacts in English.

## Design
- Grayscale on the existing step-4 sampling grid; split ROI bbox into blocks; per block NCC vs reference.
- Low-texture reference blocks: fall back to "std of current block exceeds threshold".
- Reference update frozen on blocks flagged as changed (do not absorb objects); slow update on clean blocks.
- Changed-block fraction >= threshold => candidate; obstructed after N consecutive candidate samples, cleared after M consecutive clean samples.
- API: struct ResultadoColumna { double score; bool obstruida; }.

## Tasks
- [ ] T1 ODD doc (inline)
- [x] T2 Implement + tests (delegated: >20 lines, 3 files, test runs)
  - Evidence RED: `g++ -std=c++17 -O2 tests/test_analitica_columna.cpp` failed to compile (unknown type `ResultadoColumna`, undeclared `reiniciar_fondo_columna`) before the header change.
  - Evidence GREEN: `/tmp/test_columna` -> `43 checks, 0 failed`, exit 0.
  - Calibration: a 80x60 px object patch scored 0.143 (below 0.15); the test uses 100x70 px (score 0.200). A 0.15 fraction over 32 px blocks needs roughly 7 blocks of object coverage.
  - Files: src/analitica_columna.hpp, src/probes.hpp (call site only), tests/test_analitica_columna.cpp (new), this doc.
- [ ] T3 Verify (delegated verify)

## Acceptance criteria
- Brightness x0.5 / x1.5 and color tint on empty textured floor: not obstructed.
- Hard half-ROI shadow (x0.4): not obstructed.
- Textured object patch: not obstructed before N samples, obstructed at N; clears after removal.
- Object does not get absorbed into reference while present.

## Verification
- g++ -std=c++17 -O2 tests/test_analitica_columna.cpp -o /tmp/test_columna && /tmp/test_columna

## Next step
T3 verify (not yet run by the writer).

## Offline clip run

Harness: `tools/probar_columna_clips.cpp` (standalone, ROI_CAM0 as-is, camara_id 0, no DeepStream). Run per clip:
`ffmpeg -v error -i <clip> -vf fps=1 -f rawvideo -pix_fmt bgr24 - | /tmp/probar_columna 1`
CSVs in `/tmp/columna_clips/` (not versioned). First sample (t=0) only initializes the reference (score 0) and is excluded from the stats.

Caveats:
- Clips are WhatsApp 848x480 video upscaled to 1920x1080 @ 25 fps: fine detail is not real.
- At 1 sample/s the persistence rule (3 on / 2 off) spans ~3 s instead of the production 30 s.
- ROI_CAM0 is not calibrated for this view (overlay: the bbox covers part of the blue mat and bare concrete).
- No ground truth labels: `obstruida` is not validated against anything.
- Burned-in timestamp on the frames (09-02-2026 16:26:22) does not match the filename date (2026-12-17).

| clip | samples | min | mean | max | first t obstruida=1 (s) | % obstruida |
|---|---:|---:|---:|---:|---:|---:|
| WhatsApp Video 2026-12-17 at 17.56.18 | 17 | 0.000 | 0.000 | 0.000 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.01.18 | 57 | 0.057 | 0.755 | 0.943 | 9 | 86.0 |
| WhatsApp Video 2026-12-17 at 18.03.48 | 19 | 0.000 | 0.159 | 0.286 | 4 | 31.6 |
| WhatsApp Video 2026-12-17 at 18.04.49 | 19 | 0.000 | 0.000 | 0.000 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.04.51 | 14 | 0.000 | 0.000 | 0.000 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.04.52 | 17 | 0.000 | 0.000 | 0.000 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.05.51 | 34 | 0.429 | 0.694 | 0.857 | 3 | 94.1 |
| WhatsApp Video 2026-12-17 at 18.06.00 | 67 | 0.057 | 0.111 | 0.114 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.06.56 | 12 | 0.000 | 0.007 | 0.086 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.07.00 | 19 | 0.000 | 0.000 | 0.000 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.07.58 | 28 | 0.000 | 0.000 | 0.000 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.07.59 | 19 | 0.000 | 0.000 | 0.000 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.08.00 | 17 | 0.000 | 0.000 | 0.000 | never | 0.0 |
| WhatsApp Video 2026-12-17 at 18.08.01 | 13 | 0.000 | 0.044 | 0.343 | never | 0.0 |
| WhatsApp Video 2026-12-17 ata 18.08.01 | 42 | 0.000 | 0.000 | 0.000 | never | 0.0 |

Overlays (ROI_CAM0 bbox 1120,380 330x200, t=5 s): `/tmp/columna_clips/overlay_1.png` (18.05.51), `overlay_2.png` (18.03.48), `overlay_3.png` (18.04.49).

## Offline clip run v2 (correct ROIs)

Supersedes the v1 run above for the B clips: v1 scored every clip with `ROI_CAM0`, which is wrong for the B clips. v2 selects the ROI per clip with the `<camara_id>` argument of `tools/probar_columna_clips.cpp`.

Commands (one process per clip and pass; `-nostdin` keeps ffmpeg from consuming the loop input):
- 1 s pass: `ffmpeg -nostdin -v error -i <clip> -vf fps=1 -f rawvideo -pix_fmt bgr24 - | /tmp/probar_columna 1 <cam>`
- 10 s pass: `ffmpeg -nostdin -v error -i <clip> -vf fps=0.1 -f rawvideo -pix_fmt bgr24 - | /tmp/probar_columna 10 <cam>`

CSVs: `/tmp/columna_clips_v2/V<NN>.csv` (1 s) and `V<NN>_10s.csv` (10 s). Index: `/tmp/columna_clips_v2/index.tsv`. Summary: `/tmp/columna_clips_v2/summary.md`. Montage: `/tmp/columna_clips_v2/roi_crops.png`. Scripts: `/tmp/columna_scripts/` (`run_v2.sh`, `summarize_v2.py`, `montage_v2.py`).

### Mapping (V<NN> = clip order in `clips/scaled_1080/`, alphabetical)

| ID | Clip (WhatsApp Video 2026-12-17 ...) | camara_id | ROI | Note |
|---|---|---:|---|---|
| V01 | at 17.56.18 | 0 | ROI_CAM0 (A, cam 555) | |
| V02 | at 18.01.18 | - | none | Aerial people-in-quadrant view, SKIPPED |
| V03 | at 18.03.48 | 1 | ROI_CAM1 (B, cam 556) | ROI displaced in this view (user) |
| V04 | at 18.04.49 | 1 | ROI_CAM1 (B, cam 556) | |
| V05 | at 18.04.51 | 1 | ROI_CAM1 (B, cam 556) | |
| V06 | at 18.04.52 | 1 | ROI_CAM1 (B, cam 556) | |
| V07 | at 18.05.51 | 1 | ROI_CAM1 (B, cam 556) | |
| V08 | at 18.06.00 | 1 | ROI_CAM1 (B, cam 556) | |
| V09 | at 18.06.56 | 1 | ROI_CAM1 (B, cam 556) | |
| V10 | at 18.07.00 | 1 | ROI_CAM1 (B, cam 556) | |
| V11 | at 18.07.58 | 1 | ROI_CAM1 (B, cam 556) | |
| V12 | at 18.07.59 | 1 | ROI_CAM1 (B, cam 556) | |
| V13 | at 18.08.00 | 1 | ROI_CAM1 (B, cam 556) | |
| V14 | at 18.08.01 | 0 | ROI_CAM0 (A, cam 555) | |
| V15 | ata 18.08.01 | 0 | ROI_CAM0 (A, cam 555) | |

### Summary, 1 s sampling (fps=1, arg 1)

Scores exclude the t=0 init sample. `samples` counts post-init samples. `longest streak` is in samples.

| ID | ROI | samples | min | mean | max | t_max (s) | first t obstruida=1 (s) | % obstruida | longest streak (samples) | obstruida at end | note |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|---|
| V01 | ROI_CAM0 (A, cam 555) | 17 | 0.000 | 0.000 | 0.000 | 1 | never | 0.0 | 0 | no |  |
| V03 | ROI_CAM1 (B, cam 556) | 19 | 0.121 | 0.330 | 0.394 | 7 | 4 | 84.2 | 16 | yes | ROI displaced (user) |
| V04 | ROI_CAM1 (B, cam 556) | 19 | 0.394 | 0.450 | 0.515 | 1 | 3 | 89.5 | 17 | yes |  |
| V05 | ROI_CAM1 (B, cam 556) | 14 | 0.000 | 0.266 | 0.576 | 9 | 6 | 64.3 | 9 | yes |  |
| V06 | ROI_CAM1 (B, cam 556) | 17 | 0.030 | 0.030 | 0.030 | 1 | never | 0.0 | 0 | no |  |
| V07 | ROI_CAM1 (B, cam 556) | 34 | 0.273 | 0.831 | 0.939 | 23 | 3 | 94.1 | 32 | yes |  |
| V08 | ROI_CAM1 (B, cam 556) | 67 | 0.091 | 0.391 | 0.606 | 67 | 4 | 95.5 | 64 | yes |  |
| V09 | ROI_CAM1 (B, cam 556) | 12 | 0.000 | 0.268 | 0.636 | 10 | 9 | 33.3 | 4 | yes |  |
| V10 | ROI_CAM1 (B, cam 556) | 19 | 0.000 | 0.142 | 0.485 | 15 | 16 | 21.1 | 4 | yes |  |
| V11 | ROI_CAM1 (B, cam 556) | 28 | 0.030 | 0.146 | 0.242 | 11 | 9 | 53.6 | 11 | yes | cleared 20-24, re-latched 25 |
| V12 | ROI_CAM1 (B, cam 556) | 19 | 0.000 | 0.005 | 0.061 | 7 | never | 0.0 | 0 | no |  |
| V13 | ROI_CAM1 (B, cam 556) | 17 | 0.000 | 0.000 | 0.000 | 1 | never | 0.0 | 0 | no |  |
| V14 | ROI_CAM0 (A, cam 555) | 13 | 0.000 | 0.044 | 0.343 | 4 | never | 0.0 | 0 | no |  |
| V15 | ROI_CAM0 (A, cam 555) | 42 | 0.000 | 0.000 | 0.000 | 1 | never | 0.0 | 0 | no |  |

### Summary, 10 s sampling (fps=0.1, arg 10)

| ID | ROI | samples | min | mean | max | t_max (s) | first t obstruida=1 (s) | % obstruida | longest streak (samples) | obstruida at end | note |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|---|
| V01 | ROI_CAM0 (A, cam 555) | 1 | 0.000 | 0.000 | 0.000 | 10 | never | 0.0 | 0 | no |  |
| V03 | ROI_CAM1 (B, cam 556) | 1 | 0.394 | 0.394 | 0.394 | 10 | never | 0.0 | 0 | no | ROI displaced (user) |
| V04 | ROI_CAM1 (B, cam 556) | 1 | 0.394 | 0.394 | 0.394 | 10 | never | 0.0 | 0 | no |  |
| V05 | ROI_CAM1 (B, cam 556) | 1 | 0.303 | 0.303 | 0.303 | 10 | never | 0.0 | 0 | no |  |
| V06 | ROI_CAM1 (B, cam 556) | 1 | 0.030 | 0.030 | 0.030 | 10 | never | 0.0 | 0 | no |  |
| V07 | ROI_CAM1 (B, cam 556) | 2 | 0.818 | 0.833 | 0.848 | 10 | never | 0.0 | 0 | no |  |
| V08 | ROI_CAM1 (B, cam 556) | 6 | 0.394 | 0.444 | 0.485 | 20 | 30 | 66.7 | 4 | yes |  |
| V09 | ROI_CAM1 (B, cam 556) | 0 | - | - | - | - | - | - | - | - | no post-init samples |
| V10 | ROI_CAM1 (B, cam 556) | 1 | 0.455 | 0.455 | 0.455 | 10 | never | 0.0 | 0 | no |  |
| V11 | ROI_CAM1 (B, cam 556) | 2 | 0.000 | 0.091 | 0.182 | 20 | never | 0.0 | 0 | no |  |
| V12 | ROI_CAM1 (B, cam 556) | 1 | 0.000 | 0.000 | 0.000 | 10 | never | 0.0 | 0 | no |  |
| V13 | ROI_CAM1 (B, cam 556) | 1 | 0.000 | 0.000 | 0.000 | 10 | never | 0.0 | 0 | no |  |
| V14 | ROI_CAM0 (A, cam 555) | 0 | - | - | - | - | - | - | - | - | no post-init samples |
| V15 | ROI_CAM0 (A, cam 555) | 3 | 0.000 | 0.000 | 0.000 | 10 | never | 0.0 | 0 | no |  |

Note: the 10 s pass has 0-6 post-init samples per clip. Obstruction needs 3 consecutive candidates, so at most V08 (6 samples) can latch in this pass. The 10 s table does not test the production persistence window.

### Latched state (1 s pass, from the CSVs)

Obstruction intervals `[first t, last t]` where `obstruida=1`:
- Open at the last sample (latched until clip end): V03 [4,19], V04 [3,19], V05 [6,14], V07 [3,34], V08 [4,67], V09 [9,12], V10 [16,19], V11 [25,28].
- Closed: V11 [9,19] cleared at 20-24, then re-latched.
- Never obstruida: V01, V06, V12, V13, V14, V15.

So five clips (V03, V04, V05, V07, V08) stay `obstruida=1` from early on to the last sample. In the sampled frames, the occupant is still in the ROI at the end (see observations), so these latches are consistent with presence. They are not proof of a stuck detector. Without ground truth, a permanent scene change would also latch, because the reference is frozen on changed blocks.

### Observations (visual, from `roi_crops.png`, 1 s pass; not validated)

What the sampled frames show in the ROI. These are observations only, not proof.
- V01 (A): no change visible in the ROI. Score 0 throughout.
- V03 (B, displaced): t=7 a large white sheet/bag-like object covers the upper part of the polygon (score 0.394, obstruida from t=4). The object is still in the bbox at t=19. The polygon does not sit on the column base, which matches the user's note.
- V04 (B): a worker in dark uniform at the left of the ROI at t=1 (0.515). At t=19 a worker stands at the right edge (0.424, obstruida from t=3).
- V05 (B): no person in the ROI at t=1 (0.000). At t=9 a worker enters the ROI (0.576). At t=14 the worker is still at the edge (0.364, latched).
- V06 (B): a worker at the right edge of the ROI. Low score (0.030), never latched.
- V07 (B): t=1 two workers at the left (0.273). t=23 a group of about 4 workers with red helmets in front of the column (0.939). t=34 one worker in blue (0.848, latched from t=3 to the end). Driven by people.
- V08 (B): t=1 a worker at the left edge (0.091). t=67 a worker in blue with arm near the machine inside the ROI (0.606, latched from t=4 to the end). Driven by a person standing for most of the clip.
- V09 (B): overexposed/sun-glare scene. t=10 a worker in the ROI with raised arm (0.636). t=12 worker at the right (0.485, latched 9-12). Driven by a person.
- V10 (B): overexposed scene. t=16 a worker by the column (0.485), t=19 worker at the right edge (0.424, latched 16-19). Driven by a person.
- V11 (B): t=11 a worker at the edge (0.242, latched). Cleared 20-24 when the worker moved away, then re-latched 25-28 with the worker still in the ROI (0.152).
- V12 (B): no person visible in the sampled frames. Score 0.061 at t=7 with no obvious cause at this resolution (possibly exposure or sun). Not latched.
- V13 (B): empty ROI, score 0.
- V14 (A): one worker in a red helmet at the right edge at t=4 (0.343). Single high sample, below the 3-sample persistence, not latched.
- V15 (A): empty ROI, score 0 in the sampled frames.

Montage: `/tmp/columna_clips_v2/roi_crops.png` (crops ROI bbox + 40 px, polygon in yellow, 1 s pass only, the 10 s pass is not in the montage).

### Caveats
- Upscaled WhatsApp video: 848x480 upscaled to 1920x1080, so fine detail is not real. Scores reflect upscaled texture.
- No object ground truth. `obstruida` is not validated against labels. The observations above are visual reads of 2-3 frames per clip.
- V03 ROI is displaced (user note). Its scores were computed with `ROI_CAM1` as instructed, so they are not representative of the true column area.
- V02 skipped (no column ROI in that aerial view).
- Timestamps: `t_seconds` = sample index x the arg. Frames are not resampled. The burned-in clock on the frames (09-02-2026 16:26:22 in the v1 note) still does not match the filename date (2026-12-17). Not re-checked in v2.
- 1 s persistence (3 on / 2 off) spans 3-5 s, not the production 30 s / 20 s. The 1 s results test the logic, not the production timing.
- The 10 s pass has too few samples for latching to test anything (see note above).

## Detection evidence images

Purpose: let the user judge precision by eye. Verdicts are pending from the user; nothing is labelled or classified.

- Generator: `/tmp/columna_scripts/make_detections.py` (run with `/tmp/roi_venv/bin/python -I`), reading the 1 s pass CSVs. Frames are decoded with `-vf fps=1`, the same sampling as the CSVs; decoded frame count equals CSV row count for every clip.
- Output: `detections/` (gitignored, not versioned). `detections/INDEX.md` has one row per clip, onset (0->1) and release (1->0) times, and an empty `Verdict (TP/FP/?)` column.
- Per clip with onsets: `V<NN>/onset_t<TT>s.png` (full frame, ROI polygon, label), `onset_t<TT>s_crop.png` (ROI bbox + 60 px, 2x zoom), `release_t<TT>s.png` (full frame). Clips with no onset: `README.txt`.
- Count: 8 clip folders with onsets (V03, V04, V05, V07, V08, V09, V10, V11) holding 9 onset frames, 9 crops and 1 release frame (19 images). 6 README-only folders (V01, V06, V12, V13, V14, V15). V02 skipped (no ROI).
- Overview: `/tmp/columna_clips_v2/detections_overview.png` (the 9 onset crops, labelled ID, t, score).
- Caveats: verdicts pending from the user. V03 ROI displaced (noted in its label). The burned-in clock on the V03 frame reads 07-17-2026, which does not match the 2026-12-17 filename date. Source is upscaled WhatsApp video.

## Phase 2: fixed empty-column reference (authorized by user)
Problem: the detector learns the first frame as background, so an object already on the base at start (black case in V04/V08) is never detected.
Scope: src/analitica_columna.hpp, tests/test_analitica_columna.cpp, tools/probar_columna_clips.cpp (no probes.hpp wiring in this phase).
- [x] T4 Fixed reference API (capture from a frame, no automatic update when fixed, optional person-box mask) + tests, RED then GREEN (delegated)
  - Evidence RED: `g++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-function tests/test_analitica_columna.cpp` failed to compile on the new symbols (`RectPersona`, `fijar_referencia_columna`, `ResultadoColumna::indeterminada`), 6 errors.
  - Evidence GREEN: `/tmp/test_columna` -> `82 checks, 0 failed`, exit 0 (43 original + 39 new). Build clean under `-Wall -Wextra`.
  - Synthetic acceptance met: object present at the first detector call is obstructed at sample 3 and held for 5 more; brightness x0.5/x1.5, tint and hard shadow on the empty floor are not obstructed with a fixed reference.
- [x] T5 Offline run: reference from V12 / V13 frame against V04, V08 and all B clips (delegated). Run complete (20/20 CSVs); the real-clip acceptance ("empty-base clips stay clean") is NOT met, see Phase 2 results.
- [ ] T6 Review and report; decide person-mask wiring into probes.hpp with the user
Acceptance: with a fixed empty reference, a static object on the base is detected after 3 samples without anyone moving; empty-base clips stay clean; synthetic illumination tests still pass.

## Phase 2 results

### What was built
- `src/analitica_columna.hpp`:
  - `fijar_referencia_columna(camara_id, frame, pitch, rx_min, ry_min, rx_max, ry_max)` captures the step-4 gray grid (same ROI polygon) and marks the camera reference FIXED. A fixed reference is never EMA-updated and is never re-learned; a grid-size mismatch is ignored (score 0, state kept).
  - `reiniciar_fondo_columna` clears the fixed flag. Without a fixed reference the learn-first-frame behaviour is unchanged.
  - `RectPersona { x0, y0, x1, y1 }` and optional trailing `personas` argument (default `nullptr`). Blocks within 16 px of a person box are removed from the changed-block numerator and denominator and are not used to update the reference. If more than 60% of evaluable blocks are masked, the sample is indeterminate (`ResultadoColumna::indeterminada = true`) and neither streak advances.
  - Shared grid sampler `muestrear_rejilla` (used by the detector and by the fixed-reference capture).
- `tests/test_analitica_columna.cpp`: 4 new scenarios (fixed object at sample 3, illumination on fixed reference, person mask / indeterminate, `reiniciar` clears fixed). The original 43 checks are unchanged and still pass.
- `tools/probar_columna_clips.cpp`: optional third argument `<reference_raw_bgr_file>` (one raw bgr24 1920x1080 frame, loaded with `fijar_referencia_columna` before stdin is read). Old two-argument usage unchanged.
- `src/probes.hpp`: not touched in this phase. The person mask is not wired into DeepStream.

### Reference frames
- `/tmp/columna_clips_v3/ref_V12.raw`: `clips/scaled_1080/WhatsApp Video 2026-12-17 at 18.07.59.mp4` at t=1 s. `ref_V13.raw`: `... at 18.08.00.mp4` at t=1 s. Both 6,220,800 bytes, camara_id 1 (ROI_CAM1, B). Reference crop: `/tmp/columna_clips_v3/ref_crop_V12.png` (base empty, no black case visible).

### Offline run (1 s sampling, `ffmpeg -nostdin -vf fps=1`, camara_id 1)
Command per pair: `ffmpeg -nostdin -v error -i <clip> -vf fps=1 -f rawvideo -pix_fmt bgr24 - | /tmp/probar_columna 1 1 /tmp/columna_clips_v3/ref_V<RR>.raw > /tmp/columna_clips_v3/V<NN>_ref<RR>.csv`. 20 CSVs (11 B clips x 2 refs, minus the 2 self-matches). Fixed reference: t=0 is evaluated (no init sample), so `samples` counts every decoded frame. Table generated by `/tmp/columna_scripts/summarize_v3.py` (also `/tmp/columna_clips_v3/summary.md`).

| clip | ref | samples | min | mean | max | first t obstruida=1 (s) | % obstruida | obstruida at end | note |
|---|---|---:|---:|---:|---:|---:|---:|---|---|
| V03 | V12 | 20 | 0.970 | 0.998 | 1.000 | 2 | 90.0 | yes | ROI displaced in this view (user note) |
| V03 | V13 | 20 | 0.970 | 0.998 | 1.000 | 2 | 90.0 | yes | ROI displaced in this view (user note) |
| V04 | V12 | 20 | 0.545 | 0.642 | 0.788 | 2 | 90.0 | yes |  |
| V04 | V13 | 20 | 0.576 | 0.677 | 0.818 | 2 | 90.0 | yes |  |
| V05 | V12 | 15 | 0.515 | 0.630 | 0.727 | 2 | 86.7 | yes |  |
| V05 | V13 | 15 | 0.485 | 0.622 | 0.727 | 2 | 86.7 | yes |  |
| V06 | V12 | 18 | 0.636 | 0.665 | 0.667 | 2 | 88.9 | yes |  |
| V06 | V13 | 18 | 0.667 | 0.697 | 0.727 | 2 | 88.9 | yes |  |
| V07 | V12 | 35 | 0.394 | 0.639 | 0.879 | 2 | 94.3 | yes |  |
| V07 | V13 | 35 | 0.455 | 0.668 | 0.879 | 2 | 94.3 | yes |  |
| V08 | V12 | 68 | 0.576 | 0.691 | 0.758 | 2 | 97.1 | yes |  |
| V08 | V13 | 68 | 0.606 | 0.709 | 0.758 | 2 | 97.1 | yes |  |
| V09 | V12 | 13 | 0.242 | 0.429 | 0.667 | 2 | 84.6 | yes |  |
| V09 | V13 | 13 | 0.273 | 0.469 | 0.758 | 2 | 84.6 | yes |  |
| V10 | V12 | 20 | 0.242 | 0.405 | 0.455 | 2 | 90.0 | yes |  |
| V10 | V13 | 20 | 0.273 | 0.421 | 0.485 | 2 | 90.0 | yes |  |
| V11 | V12 | 29 | 0.424 | 0.444 | 0.485 | 2 | 93.1 | yes |  |
| V11 | V13 | 29 | 0.424 | 0.459 | 0.515 | 2 | 93.1 | yes |  |
| V12 | V13 | 20 | 0.000 | 0.006 | 0.091 | never | 0.0 | no | empty-vs-empty control (V12 is the ref-V12 source) |
| V13 | V12 | 18 | 0.000 | 0.000 | 0.000 | never | 0.0 | no | empty-vs-empty control (V13 is the ref-V13 source) |

### Onset crops (V04, V08; both references)
Frame at the first `obstruida=1` sample (t=2 s in all four), ROI_CAM1 bbox + 60 px, polygon in yellow: `/tmp/columna_clips_v3/onset_V04_ref12.png`, `onset_V04_ref13.png`, `onset_V08_ref12.png`, `onset_V08_ref13.png`. Written outside `detections/`.

Visual read (observation, not proof):
- V04 t=2 (ref12 0.758): a worker in a dark uniform stands at the left of the ROI and in front of the column. A dark case is visible on the top-right of the base; it is not in the reference crop.
- V08 t=2 (ref12 0.667): a worker in a dark uniform stands at the centre of the ROI, and a worker with a red helmet is at the bottom-left. Its ROI mean (106, 102, 98) is tinted differently from the reference (111, 126, 133), see the lighting check below. The black case was not checked on this crop.
- So at onset the ROI is occupied by people. The onset cannot separate the black case from the people.

### Results
- Controls work: V12 vs ref13 and V13 vs ref12 (same session, both empty) stay clean (max 0.091, never obstructed). The fixed-reference path itself is not the problem.
- Every other B clip (V03..V11) is obstructed from t=2 and stays latched to the clip end in 84-97% of samples. This is a false-positive pattern across sessions, not a per-object detection. The T5 acceptance (empty-base clips stay clean) is not met.
- Likely cause: photometry. ROI-bbox mean BGR (from `/tmp/columna_scripts/lighting_check_v3.py`): ref_V12 (111, 126, 133), ref_V13 (110, 125, 131); t=0 of V04 (77, 80, 83), V05 (77, 78, 79), V06 (86, 88, 89), V07 (65, 65, 66), V08 (106, 102, 98), V09 (131, 134, 133), V10 (139, 137, 134), V11 (139, 137, 135). The test clips are darker (V04-V07), tinted (V08) or brighter (V09-V11) than the reference. The t=0 score of V04 is already 0.55-0.82, so the mismatch shows before any person enters.
- The black case in V04/V08 is not isolated by these runs: both flagged at t=2, both with people in the ROI.

### Tuning concerns (for T6)
- A fixed reference from one session is too specific to that session's exposure. Options to evaluate in T6 (not implemented): per-session reference captured from each clip's own empty first seconds; photometric normalisation (per-block mean/std) before the NCC; a reference set per time-of-day.
- A person box covering only the object's blocks removes those blocks, so the rest of the ROI can look clean and clear an obstruction in 2 samples. Not tested; decide in T6 whether an indeterminate rule is needed for partial masks.
- Hard shadow x0.4 on a fixed reference scores 0.143 on synthetic frames, just under the 0.15 candidate threshold.

### Caveats
- Upscaled WhatsApp video (848x480 to 1920x1080): fine texture is not real.
- References come from other clips: different lighting and possibly a different camera pose than V03..V11. V12 and V13 agree with each other, not with the test clips.
- No object ground truth. `obstruida` is not validated; the onset reads above are 1 frame per clip.
- People still count: the person mask is not wired into DeepStream, and the offline harness passes no person boxes.
- `src/probes.hpp` not touched in this phase (it has unrelated local changes in the working tree, left as they were).
- stderr from ffmpeg `Broken pipe` lines appears only when the crop script stops reading early; the crop frames are complete.

## Toolbox focus experiment (V04..V08, fixed reference, same-camera framing)

Question: can the fixed-reference block NCC detector see the black toolbox on the column base in V04..V08 with an empty-base reference from the same camera framing, aligned by translation? Only the box on the base top is of interest; people are not masked by the detector.

### References used
- **V09 (primary)**: `clips/scaled_1080/WhatsApp Video 2026-12-17 at 18.06.56.mp4`, t=0.5 s. Base top visibly empty, no black case. A worker stands about 60-100 px left of the base (outside the base footprint). Reviewed in `/tmp/columna_clips_v4/base_crops_t05.png`.
- **V10 (not used as reference)**: t=0.5 s has a worker at the base front-right, so it was not used. Used only as a control.
- **V12 (secondary, requested)**: `... at 18.07.59.mp4`, t=0.5 s. Base empty, worker at the right-front of the column (outside the ROI). Reviewed in `/tmp/columna_clips_v4/framing_09_12_04.png`.
- Controls: V10 and V11 against the V09 reference (aligned). Both are framed like V09 and have matching exposure (ROI gray mean 136 vs 142).

Correction to the earlier note in Phase 2: V12 is NOT a different framing (see alignment). The failure was photometric (see below).

### Alignment
Method (`/tmp/columna_scripts/align_v4.py`, run with `-I`): ORB (6000 features, CLAHE gray) on the static region x 350..900, y 250..700, with person boxes masked (rough, by eye); RANSAC similarity fit on matches; translation = median of inlier displacements. ECC (MOTION_TRANSLATION, blurred, masked) as a cross-check. Static NCC = Pearson correlation of gray pixels in the static region, person boxes excluded.

Sanity check: a copy of V09 shifted by (+6,-4) px was matched against V04 and returned the shift (ORB -6.00, +4.00 test-minus-ref; ECC -6.04, +3.73). The estimator recovers known shifts.

| test | ref | ORB dx,dy (px) | inliers | scale | rot (deg) | ECC dx,dy (px) | ECC cc | static NCC before -> after |
|---|---|---:|---:|---:|---:|---|---:|---|
| V04 | V09 | 0.00, 0.00 | 702/779 | 0.9999 | +0.014 | -0.04, -0.26 | 0.548 | 0.575 -> 0.575 |
| V05 | V09 | 0.00, 0.00 | 666/739 | 1.0000 | +0.019 | -0.16, -0.10 | 0.515 | 0.547 -> 0.547 |
| V06 | V09 | 0.00, 0.00 | 383/465 | 0.9994 | +0.029 | +0.36, -0.24 | 0.594 | 0.584 -> 0.584 |
| V07 | V09 | 0.00, 0.00 | 787/880 | 0.9999 | +0.014 | +0.12, -0.30 | 0.582 | 0.605 -> 0.605 |
| V08 | V09 | 0.00, 0.00 | 401/485 | 0.9995 | +0.029 | -0.01, -0.33 | 0.509 | 0.530 -> 0.530 |
| V10 (control) | V09 | 0.00, 0.00 | 971/1058 | 1.0004 | +0.003 | +0.02, +0.09 | 0.936 | 0.928 -> 0.928 |
| V11 (control) | V09 | 0.00, 0.00 | 975/1076 | 1.0002 | -0.003 | +0.04, +0.12 | 0.935 | 0.927 -> 0.927 |
| V04 | V12 | 0.00, 0.00 | 65/118 | 0.9999 | -0.061 | -0.50, -1.73 | 0.274 | 0.294 -> 0.294 |
| V05 | V12 | 0.00, 0.00 | 70/110 | 1.0002 | -0.047 | -0.66, -1.62 | 0.276 | 0.298 -> 0.298 |
| V06 | V12 | 0.00, 0.00 | 50/103 | 1.0024 | -0.047 | +0.04, -1.56 | 0.312 | 0.309 -> 0.309 |
| V07 | V12 | 0.00, 0.00 | 65/117 | 1.0017 | +0.047 | -0.62, -1.96 | 0.335 | 0.338 -> 0.338 |
| V08 | V12 | 0.00, 0.00 | 55/90 | 0.9998 | +0.026 | -0.64, -1.69 | 0.315 | 0.332 -> 0.332 |

Reading:
- V09 and V12 both have the same framing as V04..V11: scale 1.000 +/- 0.002, rotation below 0.06 deg, translation 0 px (ORB) with ECC residuals below 0.4 px for V09. The aligned copies are identical to the raw frames.
- V12 ECC cc is 0.27-0.34, so its -1.6 to -2 px y shift is not trusted. Harness runs with V12 shifted dy=-2 px and dy=+2 px were both worse than dy=0 (mean score on V04: 0.797 and 0.758 vs 0.642), so the unshifted V12 is the best of the three.
- The low NCC for V12 and for V04..V08 is photometric, not geometric. ROI gray mean (polygon pixels, t=0.5 s): V09 142.3, V12 122.4, V10 135.6, V11 136.0, while V04 71.1, V05 68.5, V06 91.5, V07 51.9, V08 87.8.

Files: `/tmp/columna_clips_v4/ref_V09_to_V{04..08,10,11}.raw`, `ref_V12_to_V{04..08}.raw`, aligned references (raw bgr24 1920x1080). JSON: `align_results_04_05_06_07_08_10_11.json` (V09 reference), `align_results_ref12_04_05_06_07_08.json` (V12 reference).

### Harness table (fixed reference, 1 s sampling, camara_id 1, `ffmpeg -nostdin -vf fps=1`)
Command: `ffmpeg -nostdin -v error -i <clip> -vf fps=1 -f rawvideo -pix_fmt bgr24 - | /tmp/probar_columna 1 1 <ref.raw> <dump_dir>`. Post-init samples = all frames (fixed reference, no init sample).

| clip | ref | samples | min | mean | max | first t obstruida=1 (s) | % obstruida | obstruida at end |
|---|---|---:|---:|---:|---:|---:|---:|---|
| V04 | V09 aligned | 20 | 0.424 | 0.552 | 0.758 | 2 | 90.0 | yes |
| V04 | V12 aligned (= raw) | 20 | 0.545 | 0.642 | 0.788 | 2 | 90.0 | yes |
| V05 | V09 aligned | 15 | 0.364 | 0.549 | 0.727 | 2 | 86.7 | yes |
| V05 | V12 aligned (= raw) | 15 | 0.515 | 0.638 | 0.727 | 2 | 86.7 | yes |
| V06 | V09 aligned | 18 | 0.515 | 0.534 | 0.576 | 2 | 88.9 | yes |
| V06 | V12 aligned (= raw) | 18 | 0.667 | 0.695 | 0.697 | 2 | 88.9 | yes |
| V07 | V09 aligned | 35 | 0.545 | 0.725 | 0.909 | 2 | 94.3 | yes |
| V07 | V12 aligned (= raw) | 35 | 0.394 | 0.660 | 0.879 | 2 | 94.3 | yes |
| V08 | V09 aligned | 68 | 0.545 | 0.639 | 0.758 | 2 | 97.1 | yes |
| V08 | V12 aligned (= raw) | 68 | 0.606 | 0.706 | 0.758 | 2 | 97.1 | yes |
| V10 (control) | V09 aligned | 20 | 0.000 | 0.317 | 0.424 | 2 | 75.0 | no |
| V11 (control) | V09 aligned | 29 | 0.394 | 0.411 | 0.455 | 2 | 93.1 | yes |

Every test clip latches at t=2 with both references and stays latched. The harness does not mask people (no person boxes are passed), so the scores include people.

### Per-block diagnostic
The harness gained an optional 4th argument `<dump_blocks_dir>` (needs a fixed reference; pass `-` as the reference to skip it). It writes `s000.tsv`..`s005.tsv` (first 6 samples): one line per block with its frame rectangle (inclusive) and status `ok | changed | skip`. The flags are recomputed with the header's own `muestrear_rejilla` and `bloque_cambiado` (both `static`, reachable from the same translation unit) and the header's block grid. The header is unchanged.

Overlays (`/tmp/columna_clips_v4/`): `toolbox_blocks_ref09_t0.png`, `toolbox_blocks_ref12_t0.png` (full ROI crop, t=0, changed blocks tinted red), `toolbox_zoom_blocks_t0.png` (zoom on the toolbox box, both refs, V04 and V08), `control_V10_V11_ref09_t0.png`.

Toolbox box (frame px, from `toolbox_zoom_t05.png`, V04 and V08 at t=0.5): x 698..770, y 447..497. About 79% of its pixels lie inside the ROI_CAM1 polygon.

Separability over samples 0..5 (rough person boxes, 16 px margin; `/tmp/columna_scripts/separability_v4.py`):

| ref | clip | toolbox blocks (evaluable) | toolbox changed % | empty blocks | empty changed % |
|---|---|---:|---:|---:|---:|
| V09 | V04 | 18 | 100 | 6 | 100 |
| V09 | V05 | 6 | 100 | 48 | 25 |
| V09 | V06 | 36 | 50 | 60 | 37 |
| V09 | V07 | 6 | 0 | 6 | 100 |
| V09 | V08 | 36 | 69 | 24 | 58 |
| V12 | V04 | 18 | 100 | 6 | 100 |
| V12 | V05 | 6 | 100 | 48 | 50 |
| V12 | V06 | 36 | 81 | 60 | 72 |
| V12 | V07 | 6 | 0 | 6 | 100 |
| V12 | V08 | 36 | 83 | 24 | 71 |
| V09 (ctl) | V10 | 6 | 0 | 18 | 0 |
| V09 (ctl) | V11 | 0 | - | 48 | 2 |

Caveat: the person boxes are coarse and cover most of the ROI in V04 and V07, so the evaluable sets there are tiny (6 empty blocks). Treat these percentages as indicative only.

### What lights up
- **Toolbox**: the blocks over the toolbox box are changed with both references in V04 and V08 at t=0 (`toolbox_zoom_blocks_t0.png`: all toolbox-box blocks red for ref09 and ref12). So the signal is there.
- **Empty areas do not stay dark**: the bare concrete of the base top left of the toolbox and the mat/floor blocks outside person boxes are flagged in V06 and V08 (and in V05 for ref12). The flags are stable across samples 0..5 (e.g. V04 empty blocks 70-74% each sample with ref09), so they are static, not people moving.
- **Which reference is better**: V09. It gives higher static NCC (0.53-0.61 vs 0.29-0.34), fewer flagged empty blocks in V05, V06 and V08 (25/37/58% vs 50/72/71%), and in V08 the top-left concrete stays dark with ref09 but is flagged with ref12. Neither reference separates the toolbox from the empty surface around it.
- **Controls**: with exposure matched (V10, ECC cc 0.94), the empty blocks outside the person boxes stay clean (0 of 18 flagged in samples 0..5; V11 2 of 48). The core NCC rule works when the exposure matches. The V10 and V11 flags in the harness (75% and 93% obstructed) are on the worker's body and legs (`control_V10_V11_ref09_t0.png`).

### Conclusions
1. The detector can see the toolbox with a same-camera empty reference, but it cannot separate it from the surrounding empty concrete at the current settings (block NCC < 0.6 or flat-block std rule). Verdict: not detected in a usable way.
2. The main false-positive source is exposure, not people and not framing. V04..V08 ROI mean is 2-3x darker than V09 (and V12). Geometric alignment is not needed (translation 0, scale 1, rotation < 0.06 deg).
3. The ODD claim that V12/V13 use a different framing is not supported by the alignment numbers; V12 is the same framing with different exposure. The Phase 2 "empty-base clips stay clean" failure is photometric.
4. The ROI already covers ~79% of the toolbox box, so restricting the ROI to the base top does not fix the false positives on the base top concrete itself.

### Recommendation for the detector (not implemented; `src/analitica_columna.hpp` is out of scope)
1. **Photometric normalization before the NCC**: fit gain and offset of the current frame to the reference on static pixels (excluding person boxes and changed blocks), then compare the residual. A block is changed only if the residual is large, not only when NCC < 0.6. This is the first thing to test; it is a hypothesis, not yet measured.
2. **Require both signals on low-texture blocks**: NCC below threshold AND residual above an energy threshold, to stop noise-limited concrete from flagging.
3. **Reference per exposure or per session**: capture the reference from the same clip's empty start (when the base is empty) or keep a small set per exposure. A reference from another clip is only good when the exposure matches (V10 control).
4. **Smaller blocks** are not recommended before 1 and 2: the toolbox spans about 2x2 blocks at 32 px, and smaller blocks increase the noise flags.
5. **ROI restriction** to the base top is a useful secondary step (the toolbox is inside), but it does not solve the false positives on the base top itself.

### Caveats
- WhatsApp video upscaled 848x480 to 1920x1080: texture on concrete is compression noise. This favours false NCC flags on flat blocks.
- No labels: "toolbox changed" and "empty changed" are visual reads and rough masks, not ground truth. Person boxes were drawn by eye on 1 frame per clip.
- The V09 reference has a worker about 60-100 px left of the base (outside the footprint). A person-free frame near the base was not searched for.
- Alignment uses t=0.5 s frames; harness samples are t=0..N at 1 s. Test frames at t=0 are used for the overlays.
- The toolbox box was located by eye from the zoom (`toolbox_zoom_t05.png`), not measured.
- Outputs are in `/tmp/columna_clips_v4/` (not versioned). Scripts in `/tmp/columna_scripts/`.
