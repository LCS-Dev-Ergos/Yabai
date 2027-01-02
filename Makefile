# Shortcuts for the CMake presets in CMakePresets.json, which own the build
# directories, compiler settings and sanitizers. `make help` lists them.

PRESET ?= debug
CMAKE_ARGS ?=

.DEFAULT_GOAL := build
.PHONY: build configure test debug release sanitize thread-sanitize fuzz analyze check man clean help

configure:
	cmake --preset $(PRESET) $(CMAKE_ARGS)

build: configure
	cmake --build --preset $(PRESET) --parallel

test: build
	ctest --preset $(PRESET)

debug release sanitize thread-sanitize:
	$(MAKE) build PRESET=$@

fuzz:
	$(MAKE) test PRESET=$@

analyze:
	tools/analyze.sh

# The presets run one after the other: each configuration relinks
# compile_commands.json, and the last one leaves it on the debug preset.
check:
	$(MAKE) test PRESET=release
	$(MAKE) test PRESET=sanitize
	$(MAKE) test PRESET=thread-sanitize
	$(MAKE) test PRESET=debug
	$(MAKE) analyze

man:
	asciidoctor -b manpage doc/yabai.asciidoc -o doc/yabai.1

clean:
	rm -rf build/$(PRESET)

help:
	@echo 'make [build]           build PRESET into build/PRESET/bin'
	@echo 'make test              build PRESET and run its tests'
	@echo 'make configure         configure PRESET only'
	@echo 'make debug|release|sanitize|thread-sanitize   build that preset'
	@echo 'make fuzz              build and run the fuzz targets'
	@echo 'make analyze           run the static analyzer'
	@echo 'make check             test the four presets and run the analyzer'
	@echo 'make man               regenerate doc/yabai.1 (needs asciidoctor)'
	@echo 'make clean             remove build/PRESET'
	@echo
	@echo 'PRESET=debug|release|sanitize|thread-sanitize|fuzz (default debug)'
	@echo 'CMAKE_ARGS="-DNAME=VALUE" passes options to the configuration'
