# ----------------------------------------------------------------
# Toolchain settings
# ----------------------------------------------------------------
TOOLS_DIR ?= $(CURDIR)/.tools
.DEFAULT_GOAL := all

# WASI SDK (used to compile the WebAssembly chip binary).
# Pin 27.0 to match Wokwi's chip compiler action; newer libc (e.g. SDK 35)
# emits a poll_oneoff import that the Wokwi runtime does not provide.
WASI_SDK_VERSION ?= 27.0
WASI_SDK_RELEASE ?= wasi-sdk-27
WASI_SDK_TARBALL ?= wasi-sdk-$(WASI_SDK_VERSION)-x86_64-linux.tar.gz
WASI_SDK_URL ?= https://github.com/WebAssembly/wasi-sdk/releases/download/$(WASI_SDK_RELEASE)/$(WASI_SDK_TARBALL)
WASI_SDK ?= $(TOOLS_DIR)/wasi-sdk
WASI_SDK_STAMP := $(TOOLS_DIR)/.wasi-sdk-$(WASI_SDK_VERSION)

# arduino-cli (used to compile the Arduino test sketch)
ARDUINO_CLI_VERSION ?= 1.6.1
ARDUINO_CLI_TARBALL ?= arduino-cli_$(ARDUINO_CLI_VERSION)_Linux_64bit.tar.gz
ARDUINO_CLI_URL ?= https://downloads.arduino.cc/arduino-cli/$(ARDUINO_CLI_TARBALL)

ifeq ($(shell command -v arduino-cli 2>/dev/null),)
ARDUINO_CLI ?= $(TOOLS_DIR)/bin/arduino-cli
else
ARDUINO_CLI ?= arduino-cli
endif

# Install missing tools only when the project-local paths are in use.
ifeq ($(abspath $(WASI_SDK)),$(abspath $(TOOLS_DIR)/wasi-sdk))
WASI_SDK_DEP := $(WASI_SDK_STAMP)
else
WASI_SDK_DEP :=
endif

ifeq ($(abspath $(ARDUINO_CLI)),$(abspath $(TOOLS_DIR)/bin/arduino-cli))
ARDUINO_CLI_DEP := $(TOOLS_DIR)/bin/arduino-cli
else
ARDUINO_CLI_DEP :=
endif

SOURCES = src/rtc-reader.chip.c src/i2c_master.c src/hal.c
TARGET  = dist/rtc-reader.chip.wasm
HOST_SOURCES = $(SOURCES) tests/host/test_rtc_reader.c
HOST_TEST = dist/test_rtc_reader
HOST_CFLAGS = -std=c99 -Wall -Wextra -Werror -Wno-attributes -Wno-unused-function -Isrc

.PHONY: install-tools
install-tools: $(WASI_SDK_DEP) $(ARDUINO_CLI_DEP)

$(WASI_SDK_STAMP):
	@echo "Installing WASI SDK $(WASI_SDK_VERSION) into $(TOOLS_DIR)/wasi-sdk"
	mkdir -p $(TOOLS_DIR)/downloads
	curl -fL --retry 3 -o $(TOOLS_DIR)/downloads/$(WASI_SDK_TARBALL).part "$(WASI_SDK_URL)"
	rm -rf $(TOOLS_DIR)/wasi-sdk
	mkdir -p $(TOOLS_DIR)/wasi-sdk
	tar -xzf $(TOOLS_DIR)/downloads/$(WASI_SDK_TARBALL).part --strip-components=1 -C $(TOOLS_DIR)/wasi-sdk
	rm -f $(TOOLS_DIR)/downloads/$(WASI_SDK_TARBALL).part
	touch $@

$(TOOLS_DIR)/bin/arduino-cli:
	@echo "Installing arduino-cli $(ARDUINO_CLI_VERSION) into $(TOOLS_DIR)/bin"
	mkdir -p $(TOOLS_DIR)/bin $(TOOLS_DIR)/downloads
	curl -fL --retry 3 -o $(TOOLS_DIR)/downloads/$(ARDUINO_CLI_TARBALL).part "$(ARDUINO_CLI_URL)"
	tar -xzf $(TOOLS_DIR)/downloads/$(ARDUINO_CLI_TARBALL).part -C $(TOOLS_DIR)/bin arduino-cli
	chmod +x $(TOOLS_DIR)/bin/arduino-cli
	rm -f $(TOOLS_DIR)/downloads/$(ARDUINO_CLI_TARBALL).part

# ----------------------------------------------------------------
# Pattern rule to build .o files from .c files
# ----------------------------------------------------------------
%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

.PHONY: all
all: $(TARGET) dist/rtc-reader.chip.json

.PHONY: clean
clean:
	rm -rf dist

# ----------------------------------------------------------------
# Ensure the output directory exists
# ----------------------------------------------------------------
dist:
	mkdir -p dist

# ----------------------------------------------------------------
# Link step – builds the final wasm module
# ----------------------------------------------------------------
$(TARGET): dist $(SOURCES) src/wokwi-api.h $(WASI_SDK_DEP)
	$(WASI_SDK)/bin/clang \
		--target=wasm32-wasip1 \
		--sysroot $(WASI_SDK)/share/wasi-sysroot \
		-nostartfiles \
		-Wl,--import-memory \
		-Wl,--export-table \
		-Wl,--no-entry \
		-Werror \
		-o $(TARGET) $(SOURCES)

# ----------------------------------------------------------------
# Copy the JSON description alongside the wasm file
# ----------------------------------------------------------------
dist/rtc-reader.chip.json: dist rtc-reader.chip.json
	cp rtc-reader.chip.json dist

.PHONY: host-test
host-test: $(HOST_TEST)
	./$(HOST_TEST)

$(HOST_TEST): dist $(HOST_SOURCES) src/wokwi-api.h src/i2c_master.h
	$(CC) $(HOST_CFLAGS) -o $@ $(HOST_SOURCES)

.PHONY: test
test: host-test $(ARDUINO_CLI_DEP)
	cd tests && \
	export ARDUINO_DIRECTORIES_DATA="$(TOOLS_DIR)/arduino/data" && \
	export ARDUINO_DIRECTORIES_DOWNLOADS="$(TOOLS_DIR)/arduino/downloads" && \
	export ARDUINO_DIRECTORIES_USER="$(TOOLS_DIR)/arduino/user" && \
	$(ARDUINO_CLI) core install arduino:avr && \
	$(ARDUINO_CLI) lib install RTClib && \
	$(ARDUINO_CLI) compile --export-binaries --fqbn arduino:avr:uno --jobs 0 --optimize-for-debug rtc_readout
