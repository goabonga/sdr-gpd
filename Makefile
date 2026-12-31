# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

CC      ?= cc
ifeq ($(origin CXX),default)
CXX := $(if $(findstring clang,$(CC)),clang++,g++)
endif
PKG_CONFIG ?= pkg-config
CTUI_CFLAGS = $(shell $(PKG_CONFIG) --cflags "ctui >= 0.2.0")
CTUI_LIBS = $(shell $(PKG_CONFIG) --libs "ctui >= 0.2.0")
JSON_CFLAGS = $(shell $(PKG_CONFIG) --cflags json-c)
JSON_LIBS = $(shell $(PKG_CONFIG) --libs json-c)
CPPFLAGS += -D_GNU_SOURCE $(CTUI_CFLAGS) $(JSON_CFLAGS)
LDLIBS  += $(CTUI_LIBS) $(JSON_LIBS)
# librtlsdr receives from the RTL-SDR dongles, in sdr-daemon alone.
RTLSDR_CFLAGS = $(shell $(PKG_CONFIG) --cflags librtlsdr)
RTLSDR_LIBS = $(shell $(PKG_CONFIG) --libs librtlsdr)
CPPFLAGS += $(RTLSDR_CFLAGS)
# libbladeRF receives from the bladeRF boards, in sdr-daemon alone.
BLADERF_CFLAGS = $(shell $(PKG_CONFIG) --cflags libbladeRF)
BLADERF_LIBS = $(shell $(PKG_CONFIG) --libs libbladeRF)
CPPFLAGS += $(BLADERF_CFLAGS)
# libudev tells when a USB device comes or goes, in sdr-daemon alone.
UDEV_CFLAGS = $(shell $(PKG_CONFIG) --cflags libudev)
UDEV_LIBS = $(shell $(PKG_CONFIG) --libs libudev)
CPPFLAGS += $(UDEV_CFLAGS)
# The C++ runtime of the toml11 bridge, for the programs linked by $(CC).
CXXLIBS ?= -lstdc++
CFLAGS  ?= -O2
# Pass WERROR= to build with warnings only (what a package build does).
WERROR  ?= -Werror
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic $(WERROR) -Iinclude
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++11 -Wall -Wextra -Wpedantic $(WERROR) -Iinclude
PREFIX  ?= /usr/local
PYTHON  ?= python3
SANITIZE ?= address,undefined
SOURCES := $(wildcard src/*.c src/*.cpp include/*.h tests/*.c tests/*.h)
HEADERS := $(wildcard include/*.h)
BUILD   := build

LIB_OBJ := $(BUILD)/cli.o $(BUILD)/config.o $(BUILD)/help.o $(BUILD)/tunedlg.o $(BUILD)/ui.o \
	$(BUILD)/toml_bridge.o
# The modules sdr and sdr-daemon share.
CORE_OBJ := $(BUILD)/wire.o $(BUILD)/spectrum.o $(BUILD)/state.o $(BUILD)/socket.o $(BUILD)/options.o \
	$(BUILD)/client.o $(BUILD)/units.o $(BUILD)/waterfall.o
# The modules of sdr-daemon alone.
DAEMON_OBJ := $(BUILD)/capture.o $(BUILD)/devices.o $(BUILD)/fakeradio.o $(BUILD)/receiver.o $(BUILD)/server.o $(BUILD)/daemon.o \
	$(BUILD)/radio_rtlsdr.o $(BUILD)/radio_bladerf.o $(BUILD)/hotplug.o
LIB_OBJ += $(CORE_OBJ)
# What the unit tests link besides their own sources.
TEST_DEPS := src/config.c $(BUILD)/toml_bridge.o

.PHONY: all help test format format-check lint clean install uninstall

all: $(BUILD)/sdr $(BUILD)/sdr-daemon ## Build sdr and sdr-daemon (default target).

$(BUILD)/sdr: $(BUILD)/main.o $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# The daemon links neither ctui nor the C++ bridge.
$(BUILD)/sdr-daemon: $(BUILD)/daemon_main.o $(DAEMON_OBJ) $(CORE_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ $^ $(RTLSDR_LIBS) $(BLADERF_LIBS) $(UDEV_LIBS) -lm

$(BUILD)/toml_bridge.o: src/toml_bridge.cpp include/toml_bridge.h | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<

$(BUILD)/%.o: src/%.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD):
	mkdir -p $@

# Unit tests, built with the address and undefined behaviour sanitizers.
# Non-PIE keeps the executable outside the ASan shadow range on hardened kernels.
# Disable them with `make test SANITIZE=` where the platform rejects them.
test: $(BUILD)/test_cli $(BUILD)/test_config $(BUILD)/test_help $(BUILD)/test_wire $(BUILD)/test_spectrum $(BUILD)/test_state $(BUILD)/test_capture $(BUILD)/test_devices $(BUILD)/test_fakeradio $(BUILD)/test_receiver $(BUILD)/test_server $(BUILD)/test_daemon $(BUILD)/test_radios $(BUILD)/test_hotplug $(BUILD)/test_options $(BUILD)/test_client $(BUILD)/test_units $(BUILD)/test_tunedlg $(BUILD)/test_waterfall $(BUILD)/sdr $(BUILD)/sdr-daemon ## Run the unit, daemon, interface and install tests.
	$(BUILD)/test_cli
	$(BUILD)/test_config
	$(BUILD)/test_help
	$(BUILD)/test_wire
	$(BUILD)/test_spectrum
	$(BUILD)/test_state
	$(BUILD)/test_capture
	$(BUILD)/test_devices
	$(BUILD)/test_fakeradio
	$(BUILD)/test_receiver
	$(BUILD)/test_server
	$(BUILD)/test_daemon
	$(BUILD)/test_radios
	$(BUILD)/test_hotplug
	$(BUILD)/test_options
	$(BUILD)/test_client
	$(BUILD)/test_units
	$(BUILD)/test_tunedlg
	$(BUILD)/test_waterfall
	$(BUILD)/sdr --dump-config | cmp - examples/config.toml
	$(PYTHON) tests/test_daemon.py $(BUILD)/sdr-daemon
	$(PYTHON) tests/test_ui.py $(BUILD)/sdr
	sh tests/test-install.sh

$(BUILD)/test_cli: tests/test_cli.c src/cli.c src/socket.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_cli.c src/cli.c src/socket.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_config: tests/test_config.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_config.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_help: tests/test_help.c src/help.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_help.c src/help.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_wire: tests/test_wire.c src/wire.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_wire.c src/wire.c

$(BUILD)/test_spectrum: tests/test_spectrum.c src/spectrum.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_spectrum.c src/spectrum.c -lm

$(BUILD)/test_state: tests/test_state.c src/state.c src/wire.c src/spectrum.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_state.c src/state.c src/wire.c src/spectrum.c -lm

$(BUILD)/test_capture: tests/test_capture.c src/capture.c src/spectrum.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_capture.c src/capture.c src/spectrum.c -lm

$(BUILD)/test_devices: tests/test_devices.c src/devices.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_devices.c src/devices.c

$(BUILD)/test_fakeradio: tests/test_fakeradio.c src/fakeradio.c src/spectrum.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_fakeradio.c src/fakeradio.c src/spectrum.c -lm

$(BUILD)/test_receiver: tests/test_receiver.c src/receiver.c src/capture.c src/fakeradio.c src/spectrum.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_receiver.c src/receiver.c src/capture.c src/fakeradio.c src/spectrum.c -pthread -lm

$(BUILD)/test_server: tests/test_server.c src/server.c src/socket.c src/wire.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_server.c src/server.c src/socket.c src/wire.c

$(BUILD)/test_daemon: tests/test_daemon.c src/daemon.c src/devices.c src/state.c src/wire.c src/receiver.c src/capture.c src/fakeradio.c src/spectrum.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_daemon.c src/daemon.c src/devices.c src/state.c src/wire.c src/receiver.c src/capture.c src/fakeradio.c src/spectrum.c -pthread -lm

$(BUILD)/test_radios: tests/test_radios.c src/radio_rtlsdr.c src/radio_bladerf.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_radios.c src/radio_rtlsdr.c src/radio_bladerf.c $(RTLSDR_LIBS) $(BLADERF_LIBS) -lm

$(BUILD)/test_hotplug: tests/test_hotplug.c src/hotplug.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_hotplug.c src/hotplug.c $(UDEV_LIBS)

$(BUILD)/test_options: tests/test_options.c src/options.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_options.c src/options.c -lm

$(BUILD)/test_client: tests/test_client.c src/client.c src/server.c src/state.c src/wire.c src/socket.c src/spectrum.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_client.c src/client.c src/server.c src/state.c src/wire.c src/socket.c src/spectrum.c -pthread -lm

$(BUILD)/test_units: tests/test_units.c src/units.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_units.c src/units.c

$(BUILD)/test_tunedlg: tests/test_tunedlg.c src/tunedlg.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_tunedlg.c src/tunedlg.c $(LDLIBS)

$(BUILD)/test_waterfall: tests/test_waterfall.c src/waterfall.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_waterfall.c src/waterfall.c -lm

format: ## Format the sources with clang-format.
	clang-format -i $(SOURCES)

format-check: ## Check the formatting without modifying files.
	clang-format --dry-run -Werror $(SOURCES)

lint: ## Analyse the sources with clang-tidy.
	clang-tidy --quiet $(filter %.c,$(SOURCES)) -- -std=c11 -Iinclude $(CPPFLAGS)
	clang-tidy --quiet $(filter %.cpp,$(SOURCES)) -- -std=c++11 -Iinclude $(CPPFLAGS)

install: all ## Install the programs, the service, the manual pages, the example configuration and the licence under PREFIX, honouring DESTDIR.
	install -Dm755 $(BUILD)/sdr $(DESTDIR)$(PREFIX)/bin/sdr
	install -Dm755 $(BUILD)/sdr-daemon $(DESTDIR)$(PREFIX)/bin/sdr-daemon
	sed -e 's|@BINDIR@|$(PREFIX)/bin|' systemd/sdr-daemon.service.in > $(BUILD)/sdr-daemon.service
	install -Dm644 $(BUILD)/sdr-daemon.service $(DESTDIR)$(PREFIX)/lib/systemd/system/sdr-daemon.service
	install -Dm644 sysusers/sdr-gpd.conf $(DESTDIR)$(PREFIX)/lib/sysusers.d/sdr-gpd.conf
	install -Dm644 udev/71-sdr-gpd.rules $(DESTDIR)$(PREFIX)/lib/udev/rules.d/71-sdr-gpd.rules
	install -Dm644 doc/sdr.1 $(DESTDIR)$(PREFIX)/share/man/man1/sdr.1
	install -Dm644 doc/sdr-daemon.8 $(DESTDIR)$(PREFIX)/share/man/man8/sdr-daemon.8
	install -Dm644 examples/config.toml $(DESTDIR)$(PREFIX)/share/doc/sdr-gpd/config.toml
	install -Dm644 LICENSE $(DESTDIR)$(PREFIX)/share/licenses/sdr-gpd/LICENSE

uninstall: ## Remove the files installed under PREFIX.
	rm -f $(DESTDIR)$(PREFIX)/bin/sdr $(DESTDIR)$(PREFIX)/bin/sdr-daemon
	rm -f $(DESTDIR)$(PREFIX)/lib/systemd/system/sdr-daemon.service
	rm -f $(DESTDIR)$(PREFIX)/lib/sysusers.d/sdr-gpd.conf
	rm -f $(DESTDIR)$(PREFIX)/lib/udev/rules.d/71-sdr-gpd.rules
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/sdr.1
	rm -f $(DESTDIR)$(PREFIX)/share/man/man8/sdr-daemon.8
	rm -f $(DESTDIR)$(PREFIX)/share/doc/sdr-gpd/config.toml
	rm -f $(DESTDIR)$(PREFIX)/share/licenses/sdr-gpd/LICENSE

clean: ## Remove build artifacts.
	rm -rf $(BUILD)

help: ## Show the targets and the build options.
	@printf 'Usage: make [target] [VARIABLE=value ...]\n\nTargets:\n'
	@awk 'BEGIN {FS = ":.*## "} /^[a-zA-Z_-]+:.*## / {printf "  %-16s %s\n", $$1, $$2}' $(MAKEFILE_LIST)
	@printf '\nOptions:\n'
	@printf '  %-16s %s\n' \
		'CC' 'C compiler (default: cc).' \
		'CXX' 'C++ compiler of the toml11 bridge (g++, or clang++ with CC=clang).' \
		'CFLAGS' 'C compiler flags (default: -O2 plus the required C11 flags).' \
		'CXXFLAGS' 'C++ compiler flags (default: -O2 plus the required C++11 flags).' \
		'CPPFLAGS' 'Preprocessor flags; the flags of the libraries are added.' \
		'LDFLAGS' 'Linker flags.' \
		'LDLIBS' 'Libraries of sdr; the ctui and json-c libraries are added.' \
		'WERROR' 'Flag turning warnings into errors (default: -Werror; empty keeps them warnings).' \
		'PKG_CONFIG' 'pkg-config executable (default: pkg-config).' \
		'PREFIX' 'Installation prefix (default: /usr/local).' \
		'DESTDIR' 'Installation staging directory.' \
		'PYTHON' 'Python 3 executable of the daemon and interface tests (default: python3).' \
		'SANITIZE' 'Test sanitizers (default: address,undefined; empty disables them).'
