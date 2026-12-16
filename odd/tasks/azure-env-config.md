# Feature: azure-env-config

## Objective
Read the Azure IoT Hub settings (hostname, device id, device key) from the environment / `.env` instead of hardcoding them in `src/azure_iot_manager.hpp`.

## Problem
`src/azure_iot_manager.hpp:76-78` hardcodes `HOSTNAME`, `DEVICE_ID` ("jetson01") and `PRIMARY_KEY`. The key is committed to git; the device id is identical on every Jetson; changing any value needs a rebuild.

## Authorized scope
- `src/azure_iot_manager.hpp`, `src/env_config.hpp` (only if a helper is needed), `src/main.cpp` (load + inject settings), `tests/`, `.env.example`, `README.md`.
- Branch: `feat/parametrize-versions`. No push, no PR.

## Constraints
- Variables: `AZURE_IOTHUB_HOSTNAME`, `AZURE_DEVICE_ID`, `AZURE_DEVICE_KEY` (precedence: real env > .env > none).
- NO secrets/defaults in code. If any is missing, Azure sending is disabled with ONE clear log line at startup (never crash the pipeline).
- Never print the key.
- `.env.example` uses placeholders only.
- Existing `tests/test_env_config.cpp` must keep passing.

## Tasks
- [x] T1 Config plumbing + disabled-when-missing behavior + host-side test (route: delegated `implement`)
- [x] T2 `.env.example` + README docs (route: delegated, same run)
- [x] T3 Verify + work-unit commit (host tests green, grep clean)

## Acceptance
- No hostname/device/key literals remain in `src/`.
- Host test covers: all set, any missing -> disabled, empty values count as unset.
- Key rotation note in README (old key is in git history).

## Verification
- `g++ -std=c++17 -Wall -Wextra -o /tmp/test_env_config tests/test_env_config.cpp && /tmp/test_env_config`
- New azure config test, same pattern.
- `grep -n "azure-devices.net\|PRIMARY_KEY" src/*.hpp src/*.cpp` returns nothing.

## Next step
Delegate to `implement`.
