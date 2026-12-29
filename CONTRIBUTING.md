# Contributing to Wokwi RTC Reader Chip

This document details the internal design of the I2C master state machine, timing synchronization, and contribution guidelines for the RTC Reader chip.

---

## Architecture & Internal Mechanics

The RTC Reader chip acts as an I2C master implemented purely in software via a timer-driven finite state machine (`i2c_master.c`, `hal.c`, `rtc-reader.chip.c`).

### Subsystem Layout
* `src/rtc-reader.chip.c`: Top-level loop timer, RTC address setup (`0x68`), register parsing, and BCD to decimal conversion.
* `src/i2c_master.c`: High-level I2C transaction engine handling write-then-read operations (`I2C_OP_WRITE_READ`).
* `src/hal.c`: Low-level bit-level state transitions and pin management for `SCL` and `SDA`.

### I2C Master Finite State Machine
1. **START Condition**: `SDA` pulled low while `SCL` is high.
2. **Address / Register Transmission**: Shifts out 7-bit slave address + Write bit (`0`), waits for ACK, then transmits target register address (`0x00`).
3. **Repeated START Condition**: Issues repeated START followed by slave address + Read bit (`1`).
4. **Data Clocking & ACK/NACK**: Clocks in 7 consecutive data bytes, sending master ACK after bytes 1–6 and master NACK after byte 7.
5. **STOP Condition**: `SDA` released low-to-high while `SCL` is high. The bus is left idle with both `SCL` and `SDA` released high.
6. **NACK Handling**: On a NACK, the master still sends STOP, records an address or data NACK error, and enters `I2C_STATE_ERROR`. The `loop()` callback prints the error and starts a new transfer on its next poll.
7. **State Callback**: Transitions to `I2C_STATE_DONE`, triggering the `loop()` callback to unpack seconds, minutes, hours, day, date, month, and year. Hours are converted from either 24-hour or 12-hour RTC mode.

### Clock Timing

Each I2C bit uses three timer ticks. The tick period is calculated from the selected `i2c_freq` value in kHz:

```
tick_ns = 1,000,000,000 / (3 * freq_khz * 1000)
```

---

## Local Development Setup

### Build
```bash
make
```
Compiles `src/rtc-reader.chip.c`, `src/i2c_master.c`, and `src/hal.c` into `dist/rtc-reader.chip.wasm`. If the WASI SDK is missing, the Makefile downloads WASI SDK 27.0 into `.tools/wasi-sdk`. Version 27.0 matches Wokwi's chip compiler action; SDK 35 builds emit a `poll_oneoff` import that Wokwi does not provide.

### Run Automated Tests
```bash
make host-test   # Host-side I2C FSM and time decoding tests
make test        # Host tests, then compile the Arduino test sketch
```
`make test` runs the host tests, installs `RTClib`, and compiles `tests/rtc_readout/rtc_readout.ino` with `arduino-cli`.

---

## Release Process

The GitHub Actions workflow runs on every push and pull request. It builds the chip with `make`, runs the host tests, compiles the Arduino test sketch, and checks that the WASM binary has no unsupported `poll_oneoff` import.

Pushing a tag creates a GitHub Release with `chip.zip` containing `chip.json` and `chip.wasm`. Wokwi loads `github:owner/repo@X.Y.Z` from the GitHub Release tagged `vX.Y.Z`, so release tags must start with `v`; the workflow adds the prefix if you push a bare version tag. If a release for the tag already exists, the workflow uploads `chip.zip` to that release and replaces an older asset. GitHub allows only one release per tag, so use a new tag for a new version:
```bash
git tag v1.0.1
git push origin v1.0.1
```
Wokwi can then load the chip directly from `diagram.json` without cloning the repository (use the version without the `v` prefix):
```json
"dependencies": {
  "chip-rtc-reader": "github:Bmiga-1200/wokwi-chip-rtc-reader@1.0.1"
}
```
