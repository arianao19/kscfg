# SPDX-License-Identifier: GPL-3.0-or-later
# Host development build. Legacy target scripts live under scripts/build/.
CXX ?= c++
CXXSTD ?= -std=c++03
WARNINGS ?= -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion
CXXFLAGS ?= -O2 -g $(CXXSTD) $(WARNINGS) -fno-exceptions -fno-rtti -I. -Icore -Itests -MMD -MP
LDFLAGS ?=

BUILD_DIR := build
TEST_BIN := $(BUILD_DIR)/tests/run
CORE_SRC := \
	core/line_document.cpp \
	core/adv360_catalog.cpp \
	core/adv360_layout.cpp \
	core/adv360_led.cpp \
	core/adv360_settings.cpp \
	core/adv360_validate.cpp \
	core/descriptor.cpp \
	core/device_registry.cpp \
	core/legacy_format.cpp \
	core/family_catalog.cpp \
	core/legacy_workspace.cpp \
	core/presets.cpp \
	core/protobuf_wire.cpp \
	core/zmk_studio.cpp \
	core/workspace.cpp \
	core/diff.cpp \
	core/session.cpp \
	core/transaction.cpp
PLATFORM_SRC := \
	platform/posix/posix_fs.cpp \
	platform/posix/posix_env.cpp \
	platform/posix/posix_serial.cpp
TEST_SRC := $(wildcard tests/*.cpp)
TEST_OBJ := $(patsubst tests/%.cpp,$(BUILD_DIR)/tests/%.o,$(TEST_SRC))
CORE_OBJ := $(patsubst core/%.cpp,$(BUILD_DIR)/core/%.o,$(CORE_SRC))
PLATFORM_OBJ := $(patsubst platform/posix/%.cpp,$(BUILD_DIR)/platform/posix/%.o,$(PLATFORM_SRC))
TUI_MODEL_OBJ := $(BUILD_DIR)/app/tui_model.o

.PHONY: all check check-cli check-emulation clean gen-catalog gen-catalog-check host-hello fuzz cli tui gui apps

all: check cli

CLI_BIN := $(BUILD_DIR)/kscfg-cli
TUI_BIN := $(BUILD_DIR)/kscfg-tui
GUI_BIN := $(BUILD_DIR)/kscfg-gui
check-cli: $(CLI_BIN)
	sh tests/cli_smoke.sh
	sh tests/readonly_smoke.sh
	sh tests/cli_safety_smoke.sh

check-emulation: $(CLI_BIN) $(GUI_BIN)
	sh tests/emulation_smoke.sh

cli: $(CLI_BIN)
$(CLI_BIN): app/cli_main.cpp $(CORE_OBJ) $(PLATFORM_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) app/cli_main.cpp $(CORE_OBJ) $(PLATFORM_OBJ) -o $@ $(LDFLAGS)

$(BUILD_DIR)/app/%.o: app/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

tui: $(TUI_BIN)
$(TUI_BIN): app/tui_main.cpp $(TUI_MODEL_OBJ) $(CORE_OBJ) $(PLATFORM_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) app/tui_main.cpp $(TUI_MODEL_OBJ) $(CORE_OBJ) $(PLATFORM_OBJ) -o $@ $(LDFLAGS)

# GUI proof/client uses FLTK on modern host; legacy targets use their own scripts.
FLTK_DIR ?= /tmp/deps/fltk-1.4.5-build
FLTK_SRC ?= /tmp/deps/fltk-release-1.4.5
gui: $(GUI_BIN)
$(GUI_BIN): app/gui_main.cpp $(CORE_OBJ) $(PLATFORM_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) -std=c++11 -O2 $(WARNINGS) -isystem $(FLTK_SRC) -isystem $(FLTK_DIR) -I. -Icore \
		app/gui_main.cpp $(CORE_OBJ) $(PLATFORM_OBJ) -o $@ \
		$(FLTK_DIR)/lib/libfltk_images.a $(FLTK_DIR)/lib/libfltk_png.a \
		$(FLTK_DIR)/lib/libfltk_jpeg.a $(FLTK_DIR)/lib/libfltk_z.a \
		$(FLTK_DIR)/lib/libfltk.a -lpthread -framework Cocoa -framework Carbon \
		-framework ApplicationServices -framework ScreenCaptureKit

apps: cli tui gui host-hello

$(BUILD_DIR)/core/adv360_catalog.o: core/adv360_catalog_data.inc
$(BUILD_DIR)/core/family_catalog.o: core/family_catalog_data.inc

$(BUILD_DIR)/core/%.o: core/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/platform/posix/%.o: platform/posix/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/tests/%.o: tests/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TEST_BIN): $(CORE_OBJ) $(PLATFORM_OBJ) $(TUI_MODEL_OBJ) $(TEST_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

check: $(TEST_BIN)
	./$(TEST_BIN)

gen-catalog:
	python3 scripts/gen_adv360_catalog.py
	python3 -I scripts/gen_family_catalog.py

gen-catalog-check:
	python3 scripts/gen_adv360_catalog.py
	git diff --exit-code -- core/adv360_catalog_data.inc
	python3 -I scripts/gen_family_catalog.py --check
	python3 -I scripts/extract_smartset_ui.py --check

# M0 host proof only; legacy targets are built by scripts/build/<target>.sh.
FLTK_DIR ?= /tmp/deps/fltk-1.4.5-build
FLTK_SRC ?= /tmp/deps/fltk-release-1.4.5
host-hello: $(BUILD_DIR)/hello_fltk
$(BUILD_DIR)/hello_fltk: app/hello_fltk.cpp
	@mkdir -p $(dir $@)
	$(CXX) -std=c++11 -O2 $(WARNINGS) -isystem $(FLTK_SRC) -isystem $(FLTK_DIR) \
		app/hello_fltk.cpp -o $@ \
		$(FLTK_DIR)/lib/libfltk.a -lpthread -framework Cocoa -framework Carbon \
		-framework ApplicationServices -framework ScreenCaptureKit

# Deterministic fuzz driver with ASan/UBSan (works without libFuzzer).
FUZZ_ITERS ?= 5000
fuzz:
	@mkdir -p $(BUILD_DIR)
	$(CXX) -std=c++11 -O1 -g -Wall -Wextra -Wpedantic -Werror -Icore \
		-fsanitize=address,undefined \
		fuzz/fuzz_driver.cpp fuzz/fuzz_adv360_layout.cpp $(CORE_SRC) -o $(BUILD_DIR)/fuzz_driver
	./$(BUILD_DIR)/fuzz_driver $(FUZZ_ITERS)

DEPS := $(CORE_OBJ:.o=.d) $(PLATFORM_OBJ:.o=.d) $(TEST_OBJ:.o=.d) $(TUI_MODEL_OBJ:.o=.d)
-include $(DEPS)

clean:
	rm -rf $(BUILD_DIR)
