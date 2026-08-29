BUILD_DIR ?= build
BUILD_TYPE ?= Release
PREFIX ?= $(HOME)/.local
GENERATOR ?= Ninja

CMAKE ?= cmake
CLANG_TIDY ?= clang-tidy
CLAZY ?= clazy-standalone

LINT_SOURCES := \
	src/main.cpp src/capture.cpp src/control.cpp src/edges.cpp src/live.cpp src/loupe.cpp src/measure.cpp src/overlay.cpp src/recognise.cpp src/persistent.cpp src/session.cpp src/settings.cpp src/tools.cpp src/theme.cpp \
	tests/smoke-main.cpp tests/synthetic.cpp tests/capture-smoke.cpp \
	tests/control-smoke.cpp tests/edges-smoke.cpp tests/live-smoke.cpp tests/loupe-smoke.cpp tests/measure-smoke.cpp tests/recognise-smoke.cpp tests/session-smoke.cpp tests/settings-smoke.cpp tests/tools-smoke.cpp \
	tests/overlay-smoke.cpp
# Starts from omasnap's list, minus four checks that argue with deliberate
# choices here: CaptureData is an aggregate on purpose, ensurePrivateDirectory
# recurses on purpose, grim's byte-count/timeout pair reads fine in context,
# and include-cleaner drowns everything else in transitive-include noise.
LINT_CHECKS ?= -*,clang-analyzer-*,bugprone-*,performance-*,misc-*,\
  -misc-include-cleaner,-misc-non-private-member-variables-in-classes,\
  -misc-no-recursion,-bugprone-easily-swappable-parameters

.PHONY: all configure build clean install check smoke e2e lint qt-lint

all: build

configure:
	$(CMAKE) -S . -B $(BUILD_DIR) -G $(GENERATOR) \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_INSTALL_PREFIX=$(PREFIX)

build: configure
	$(CMAKE) --build $(BUILD_DIR) --parallel

smoke: build
	QT_QPA_PLATFORM=offscreen ./$(BUILD_DIR)/caliper-smoke

# End-to-end against the live compositor: needs a real Hyprland session.
e2e: build
	./tests/e2e.sh ./$(BUILD_DIR)/caliper

lint: build
	@set -eu; \
	if command -v "$(CLANG_TIDY)" >/dev/null 2>&1; then \
		commands_dir=$$(mktemp -d); \
		trap 'rm -rf "$$commands_dir"' EXIT; \
		cp "$(BUILD_DIR)/compile_commands.json" \
			"$$commands_dir/compile_commands.json"; \
		sed -i 's/ -mno-direct-extern-access//g' \
			"$$commands_dir/compile_commands.json"; \
		for source in $(LINT_SOURCES); do \
			"$(CLANG_TIDY)" -p "$$commands_dir" \
				-checks="$(LINT_CHECKS)" -header-filter='.*' "$$source"; \
		done; \
	else \
		echo "make check: clang-tidy unavailable; skipping"; \
	fi

qt-lint: build
	@set -eu; \
	if command -v "$(CLAZY)" >/dev/null 2>&1; then \
		for source in $(LINT_SOURCES); do \
			"$(CLAZY)" -p "$(BUILD_DIR)" "$$source"; \
		done; \
	else \
		echo "make check: clazy unavailable; skipping Qt-specific clazy pass"; \
	fi

check: build
	$(MAKE) smoke
	$(MAKE) lint
	$(MAKE) qt-lint

clean:
	@if test -d "$(BUILD_DIR)"; then \
		$(CMAKE) --build "$(BUILD_DIR)" --target clean; \
	fi

install: build
	$(CMAKE) --install $(BUILD_DIR)
