# Feature: cleanup-and-readme

## Objective
Review the DeepStream C++ EPP project, make the C++ build reproducible, remove dead files, document how to run it.

## Authorized scope
Delete unused backups, binaries, generated outputs and old models (git-tracked, recoverable). Add Makefile + README.md. No push / PR.

## Tasks
- [x] T1 Map project (inline + map subagent)
- [x] T2 Remove backups, snapshots, binaries, runtime outputs, unreferenced old models (route: inline git rm)
- [ ] T3 Add root Makefile for app, test_video and custom parser libs; update .gitignore (route: delegated implement)
- [ ] T4 Write README.md (route: delegated implement)
- [ ] T5 Verify with `make -n` (cannot compile on macOS: no DeepStream/CUDA)

## Acceptance
- Active configs still resolve every referenced model, label and custom lib.
- `make -n` expands without errors.

## Next step
T3
