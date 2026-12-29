# Skills & Operational Commands: RTC Reader Chip

## Local-Only Memory Files
- `.agent/active-task.md` and `.agent/project-context.md` are ignored by `.gitignore`. Keep the local copies, but do not add them to Git.
- Verify tracked memory files:
```bash
git ls-files .agent
```
  This must list only `skills.md`.
- Do not use a normal commit to remove a tracked file from old commits. If either file is ever committed again, replace the history with a new root commit and force-push.

## Local Tools
The Makefile installs missing tools into the gitignored `.tools/` directory automatically:
- WASI SDK 27.0: `.tools/wasi-sdk` (clang 20.1.8; pinned to match Wokwi's chip compiler action; SDK 35 adds an unsupported `poll_oneoff` import)
- `arduino-cli` 1.6.1: `.tools/bin/arduino-cli`
- Arduino AVR core 1.8.8, RTClib 2.1.4, Adafruit BusIO 1.17.4: `.tools/arduino/`

Useful commands:
```bash
make install-tools                  # install missing local tools without building
make WASI_SDK=/path/to/wasi-sdk     # use another WASI SDK
make TOOLS_DIR=/path/to/tools       # use another local tools directory
```
- `.DEFAULT_GOAL := all` keeps plain `make` building the chip.
- `.tools/.wasi-sdk-27.0` is a version stamp. Changing `WASI_SDK_VERSION` forces a reinstall.
- `WASI_SDK` or an `arduino-cli` on `PATH` overrides the local tools.
- Manual Arduino environment for plain `arduino-cli`:
```bash
export ARDUINO_DIRECTORIES_DATA="$PWD/.tools/arduino/data"
export ARDUINO_DIRECTORIES_DOWNLOADS="$PWD/.tools/arduino/downloads"
export ARDUINO_DIRECTORIES_USER="$PWD/.tools/arduino/user"
```

## Local Compilation
```bash
make
```
- Outputs: `dist/rtc-reader.chip.wasm` and `dist/rtc-reader.chip.json` (copied from `rtc-reader.chip.json`).
- Compile target: `wasm32-wasip1`, using `.tools/wasi-sdk/bin/clang`, `-nostartfiles -Wl,--import-memory -Wl,--export-table -Wl,--no-entry -Werror`, sources `src/rtc-reader.chip.c src/i2c_master.c src/hal.c`.
- Verified result on 2026-12-29: 144,609 bytes; WASI imports are `fd_close`, `fd_fdstat_get`, `fd_seek`, `fd_write` only (no `poll_oneoff`); exports are `__wokwi_api_version_1` and `chipInit`.

Check WASI imports after a build (must not contain `poll_oneoff`):
```bash
node -e "const fs=require('fs');const m=new WebAssembly.Module(fs.readFileSync('dist/rtc-reader.chip.wasm'));console.log(WebAssembly.Module.imports(m).filter(i=>i.module.includes('wasi')).map(i=>i.name))"
```

## Running Automated Tests
```bash
make host-test   # Host-side I2C FSM and time decoding tests
make test        # Host tests, then compile the Arduino firmware
```
- `make host-test` compiles `dist/test_rtc_reader` from `src/*.c` and `tests/host/test_rtc_reader.c` with a fake Wokwi API (`-std=c99 -Wall -Wextra -Werror`). It prints `host tests passed`.
- `make test` runs `host-test`, then in `tests/`:
  - `arduino-cli core install arduino:avr`
  - `arduino-cli lib install RTClib`
  - `arduino-cli compile --export-binaries --fqbn arduino:avr:uno --jobs 0 --optimize-for-debug rtc_readout`
- Verified compile result: 5,840 bytes flash, 538 bytes RAM.
- Observer sketch output path: `tests/rtc_readout/build/arduino.avr.uno/rtc_readout.ino.elf`.

## Wokwi Loading & `tests/wokwi.toml`
- `tests/wokwi.toml` needs no changes. `name = 'rtc-reader'` matches diagram part type `chip-rtc-reader`; `binary = '../dist/rtc-reader.chip.wasm'` matches the build output. The paired JSON is `dist/rtc-reader.chip.json`.
- `firmware = "../src/rtc-reader.chip.c"` is a decoy comment. `elf` points to the compiled observer sketch above. Ports: RFC2217 4000, GDB 3333.
- Wokwi downloads chip releases as `chip.zip` with `chip.json` and `chip.wasm` at the zip root.
- Release asset URL pattern: `https://github.com/<owner>/<repo>/releases/download/<tag>/chip.zip`.
- Wokwi serves GitHub chips from `https://wokwi.com/api/external/chips/<encodeURIComponent(spec)>/chip.json` and `/chip.wasm`, where `spec` is the dependency value.
- Wokwi maps `github:owner/repo@X.Y.Z` to the GitHub Release tagged `vX.Y.Z`: the release tag needs the `v` prefix, but the `diagram.json` dependency string must be `@X.Y.Z` without `v` (`@vX.Y.Z` returns `Unknown scheme`).
- Wokwi `diagram.json` dependency pattern:
```json
"dependencies": {
  "chip-rtc-reader": "github:Bmiga-1200/wokwi-chip-rtc-reader@X.Y.Z"
}
```
- No releases exist yet. Push a `v`-prefixed tag to publish the first release.
- Wokwi simulation was not run here (no `wokwi-cli` or token). `tests/diagram.json` has no Arduino board for the observer sketch; confirm if a runtime simulation needs one.
- `esp_ppp_rtc/wokwi/diagram.json` has the `chip-rtc-reader` dependency but no `chip-rtc-reader` part, so the chip loads but will not appear in the diagram until a part is added.

## Chip Rules & Findings
- Control ID is `i2c_freq` in code and in both `chip.json` and `rtc-reader.chip.json`. Keep both JSON files identical.
- Slider: range 1 to 400 kHz, step 1, default 400 kHz.
- Timing tick: `period_nanos = 1000000000 / (3 * freq_khz * 1000)`; each bit uses 3 ticks. `start_i2c_timer()` uses `timer_start_ns()`.
- `I2C_ERROR_NACK_ADDRESS` = `0x01`, `I2C_ERROR_NACK_DATA` = `0x02`, `I2C_ERROR_BUSY` = `0xFF`.
- On NACK: reset `current_phase` before STOP, send a real STOP, classify address vs data NACK with `waiting_address_ack`, enter `I2C_STATE_ERROR`, and leave SCL and SDA high.
- DONE and ERROR handlers must release both SCL and SDA high to leave the bus idle.
- `loop()` prints the error code, sets IDLE, and retries a new transfer.
- 12-hour RTC decoding is in `rtc_decode_hours()` and handles AM/PM and 12 AM/12 PM.

## GitHub Actions Workflow
File: `.github/workflows/build.yaml`.
- Triggers: every `push` (all branches and tags), `pull_request`, and `workflow_dispatch`.
- Single job `build-test-release` on `ubuntu-latest`, `permissions: contents: write`.
- `actions/checkout@v7` uses Node 24 and avoids the Node.js 20 deprecation warning.
- Steps: `make` -> `make test` -> Node check that rejects `poll_oneoff` -> package `chip.zip` -> publish release for tags.
- Packaging steps (also use these locally for a manual upload):
```bash
cp dist/rtc-reader.chip.json dist/chip.json
cp dist/rtc-reader.chip.wasm dist/chip.wasm
(cd dist && zip -9 ../chip.zip chip.json chip.wasm)
unzip -l chip.zip
```
- Release step runs only when `github.event_name == 'push' && startsWith(github.ref, 'refs/tags/')`. It uses `GH_TOKEN: ${{ secrets.GITHUB_TOKEN }}` and `--repo "$GITHUB_REPOSITORY"`.
- Any pushed tag works (with or without `v`); the workflow adds the `v` prefix when it creates or updates the release.
- If the release exists, the step runs `gh release upload "$RELEASE_TAG" chip.zip --clobber`. Otherwise it runs `gh release create "$RELEASE_TAG" chip.zip --generate-notes --target "$GITHUB_SHA"`.

## Release Procedure
```bash
git tag v1.1.0
git push origin v1.1.0
```
GitHub Actions builds, tests, packages, and publishes `chip.zip` on release `v1.1.0`. Verify the asset:
```bash
curl -fsSL -o /tmp/chip.zip https://github.com/Bmiga-1200/wokwi-chip-rtc-reader/releases/download/v1.1.0/chip.zip
unzip -l /tmp/chip.zip
```
The zip must list only `chip.json` and `chip.wasm` at the root. Use `@1.1.0` (without `v`) in `diagram.json`.

## Troubleshooting
- `Failed to start simulation` / `Unexpected token '<', "<!DOCTYPE "... is not valid JSON` with a `github:owner/repo@X.Y.Z` dependency -> Wokwi could not load `https://wokwi.com/api/external/chips/<encoded-spec>/chip.json` (it returned HTML instead of JSON). Check that a GitHub Release with tag `vX.Y.Z` exists and contains `chip.zip` with `chip.json` and `chip.wasm` at the zip root. A release tag without the `v` prefix fails.
- `Failed to load chip-rtc-reader: LinkError: WebAssembly.instantiate(): Import #14 "wasi_snapshot_preview1" "poll_oneoff": function import requires a callable` -> the WASM was built with WASI SDK 35. Build with pinned WASI SDK 27.0 and run the import check above.
- `a release with the same tag name already exists: <tag>` -> a GitHub Release already exists for that tag. The workflow now replaces `chip.zip` with `gh release upload --clobber`, or you can upload it manually.
- `Node.js 20 is deprecated` -> old `actions/checkout@v4`; use `actions/checkout@v7`.
- `tests/wokwi.toml` was suspected after a Wokwi load error, but its names and paths are correct; the real cause was the `poll_oneoff` import from WASI SDK 35.
