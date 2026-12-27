# cc-- -- GNU make build file (M0 skeleton)
#
# Targets:
#   make                 build build/cc--
#   make check           build and run the test suite (TEST=<glob> to filter)
#   make accept           regenerate golden expectations -- then review the diff
#   make compile-commands regenerate compile_commands.json for the editor
#   make install          install the compiler and documentation
#   make clean            remove build output
#   make distclean        remove build output and generated editor files

CXX     ?= c++
CXXSTD  ?= -std=c++17
PREFIX  ?= /usr/local
BUILD   ?= build
TEST    ?= *

# Warning policy is part of the definition of done: the build must stay clean.
WARN_FLAGS := -Wall -Wextra -Wpedantic -Werror \
              -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion \
              -Wformat=2 -Wswitch-enum -Wcast-qual -Wundef

CXXFLAGS      ?= -O2 -g
ALL_CXXFLAGS  := $(CXXSTD) $(WARN_FLAGS) $(CXXFLAGS) -Isrc

SOURCES := $(wildcard src/*.cc src/*/*.cc)
OBJECTS := $(patsubst src/%.cc,$(BUILD)/%.o,$(SOURCES))
TARGET  := $(BUILD)/cc--

GIT_DESCRIBE := $(shell git describe --always --dirty --tags 2>/dev/null || echo v0.0.0-unknown)
BUILD_STAMP  := $(shell date -u +%Y-%m-%dT%H:%M:%SZ)
BUILD_HOST   := $(shell uname -sm 2>/dev/null || echo unknown)

VERSION_DEFS := -DCC_VERSION_STRING='"$(GIT_DESCRIBE)"' \
                -DCC_BUILD_STAMP='"$(BUILD_STAMP)"' \
                -DCC_BUILD_HOST='"$(BUILD_HOST)"'

ALL_CXXFLAGS += $(VERSION_DEFS)

.PHONY: all check test accept compile-commands install clean distclean help
.DEFAULT_GOAL := all

all: $(TARGET)

$(TARGET): $(OBJECTS)
	@mkdir -p $(dir $@)
	$(CXX) $(ALL_CXXFLAGS) $(LDFLAGS) $(OBJECTS) -o $@

$(BUILD)/%.o: src/%.cc
	@mkdir -p $(dir $@)
	$(CXX) $(ALL_CXXFLAGS) -MMD -MP -c $< -o $@

-include $(OBJECTS:.o=.d)

compile-commands:
	@tools/gen_compile_commands.sh "$(CXX) $(ALL_CXXFLAGS)" compile_commands.json
	@echo "wrote compile_commands.json"

check: $(TARGET)
	@CC_BIN="$(abspath $(TARGET))" TEST='$(TEST)' tests/harness/run.sh

accept: $(TARGET)
	@ACCEPT=1 CC_BIN="$(abspath $(TARGET))" TEST='$(TEST)' tests/harness/run.sh

install: $(TARGET)
	@mkdir -p "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/share/doc/cc--"
	cp $(TARGET) "$(DESTDIR)$(PREFIX)/bin/cc--"
	cp docs/*.md "$(DESTDIR)$(PREFIX)/share/doc/cc--/"

clean:
	rm -rf $(BUILD)

distclean: clean
	rm -f compile_commands.json

help:
	@echo "see the comment block at the top of the Makefile"
