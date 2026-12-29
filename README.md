# Wokwi RTC Reader Custom Chip (`chip-rtc-reader`)

A [Wokwi Custom Chip](https://docs.wokwi.com/chips-api/getting-started) acting as an autonomous I2C bus master that reads time registers from real-time clock devices (such as DS1307 or DS3231) and logs the timestamp.

---

## Overview

Unlike conventional custom chips that act as I2C slaves or peripherals, the **RTC Reader** implements a bit-banged, timer-driven **I2C Master Finite State Machine (FSM)**:
* **Autonomous I2C Master**: Drives the `SCL` clock and manipulates `SDA` with open-drain pull-up emulation.
* **Periodic Polling**: Queries the RTC slave (default address `0x68`) every 5 seconds to read 7 date/time registers starting from register `0x00` (Seconds, Minutes, Hours, Day of week, Date, Month, Year).
* **BCD Decoding**: Converts Binary-Coded Decimal (BCD) bytes into readable 24-hour date-time strings formatted as `YYYY-MM-DD HH:MM:SS` printed to simulation output. Both 12-hour and 24-hour RTC modes are supported.
* **Configurable Clock Frequency**: Allows setting the I2C master bus speed from 1 kHz to 400 kHz.

---

## Pinout

| Pin Name | Direction | Description |
| :--- | :--- | :--- |
| `SCL` | Bidirectional / Master Out | I2C Serial Clock (driven by internal state machine). |
| `SDA` | Bidirectional (Open Drain) | I2C Serial Data (driven by master or slave with pull-up). |
| `VCC` | Input | Power supply voltage. |
| `GND` | Input | Ground reference. |

---

## Interactive Controls

* **I2C Frequency (KHz)** (`i2c_freq`):
  * Type: `range`
  * Range: 1 kHz to 400 kHz (default: 400 kHz, step: 1)

---

## Usage in Wokwi

### 1. Add as a Project Dependency

To load this chip into your Wokwi project, add it under `dependencies` in your `diagram.json`:

```json
{
  "version": 1,
  "author": "Your Name",
  "editor": "wokwi",
  "parts": [
    {
      "type": "wokwi-ds1307",
      "id": "rtc1",
      "top": 0,
      "left": 200,
      "attrs": {}
    },
    {
      "type": "chip-rtc-reader",
      "id": "reader1",
      "top": 0,
      "left": 0,
      "attrs": { "i2c_freq": "400" }
    }
  ],
  "connections": [
    [ "reader1:VCC", "rtc1:5V", "red", [] ],
    [ "reader1:GND", "rtc1:GND", "black", [] ],
    [ "reader1:SCL", "rtc1:SCL", "orange", [] ],
    [ "reader1:SDA", "rtc1:SDA", "green", [] ]
  ],
  "dependencies": {
    "chip-rtc-reader": "github:Bmiga-1200/wokwi-chip-rtc-reader@1.1.0"
  }
}
```

Replace `1.1.0` with a version number from this repository. Each release contains `chip.zip` with `chip.json` and `chip.wasm`, so Wokwi can load the chip without cloning the repository. Wokwi loads `github:owner/repo@X.Y.Z` from the GitHub Release tagged `vX.Y.Z`, so use the version without the `v` prefix in `diagram.json`.

---

## Wiring Diagram

Connect the `SCL` and `SDA` lines directly to any DS1307 or DS3231 RTC breakout:

![Example Wiring](docs/example-wiring.png)

---

## Example Test Sketch

Under `tests/rtc_readout/rtc_readout.ino`, an Arduino Uno acts as an observer/bridge using `RTClib`:

```cpp
#include <Wire.h>
#include <RTClib.h>

RTC_DS1307 rtc;

void setup() {
  Serial.begin(115200);
  Wire.begin();

  if (!rtc.begin()) {
    Serial.println("Couldn't find RTC");
    while (1);
  }

  if (!rtc.isrunning()) {
    Serial.println("RTC is NOT running, setting the time!");
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
}

void loop() {
  DateTime now = rtc.now();
  Serial.print(now.year(), DEC);
  Serial.print('/');
  Serial.print(now.month(), DEC);
  Serial.print('/');
  Serial.print(now.day(), DEC);
  Serial.print(" ");
  Serial.print(now.hour(), DEC);
  Serial.print(':');
  Serial.print(now.minute(), DEC);
  Serial.print(':');
  Serial.print(now.second(), DEC);
  Serial.println();
  delay(3000);
}
```

---

## Development & Building

### Prerequisites
* `make`, `curl`, and `tar`
* A host C compiler for the host-side tests

`make` installs a missing [WASI SDK](https://github.com/WebAssembly/wasi-sdk) 27.0 into `.tools/wasi-sdk`, and `make test` installs a missing `arduino-cli` into `.tools/bin`. WASI SDK 27.0 matches Wokwi's chip compiler action; newer SDK 35 builds emit a `poll_oneoff` import that the Wokwi runtime does not provide.

### Build WASM Binary
```bash
make
```
To install both local tools without building, run `make install-tools`. To use a specific WASI SDK location, run `make WASI_SDK=/path/to/wasi-sdk`.

### Run Automated Tests
```bash
make test
```
The test suite first runs host-side tests for the I2C state machine and time decoding with `make host-test`. It then installs the `RTClib` library and verifies compilation against `arduino:avr:uno`.

### Release

GitHub Actions runs `make` and `make test` on every push and pull request. To publish a release, push a version tag starting with `v`:

```bash
git tag v1.1.0
git push origin v1.1.0
```

The workflow creates a GitHub Release for the tag with `chip.zip` (containing `chip.json` and `chip.wasm`). Wokwi loads `github:Bmiga-1200/wokwi-chip-rtc-reader@X.Y.Z` from the GitHub Release tagged `vX.Y.Z`, so the release tag must start with `v` while the dependency string must not include `v`, for example `"chip-rtc-reader": "github:Bmiga-1200/wokwi-chip-rtc-reader@1.1.0"`. If you push a tag without the `v` prefix, the workflow adds the prefix when it creates the release. If a release for the tag already exists, the workflow replaces `chip.zip` on that release. GitHub allows only one release per tag, so use a new tag for a new version.

---

## License

This project is licensed under the [GNU Affero General Public License v3.0 (AGPL-3.0)](https://www.gnu.org/licenses/agpl-3.0.html).
