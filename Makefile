# make: build/devloop.3dsx, build/loopcheck.3dsx and build/crashtest.3dsx. Needs devkitARM and libctru (devkitPro's 3ds-dev).
ifeq ($(strip $(DEVKITARM)),)
$(error DEVKITARM is not set: install devkitPro's 3ds-dev, or run make in the devkitpro/devkitarm container)
endif
CC     := $(DEVKITARM)/bin/arm-none-eabi-gcc
CTRU   := $(DEVKITPRO)/libctru
TOOLS  := $(DEVKITPRO)/tools/bin
CFLAGS := -O2 -g -Wall -Wextra -Werror -Wno-format -Wno-unused-parameter -mword-relocations -ffunction-sections \
          -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -D__3DS__ -I. -I$(CTRU)/include
LDFLAGS := -specs=3dsx.specs -Wl,--gc-sections -L$(CTRU)/lib -lctru -lm

# The skill's template is only built to see that it still compiles
all: build/devloop.3dsx build/loopcheck.3dsx build/crashtest.3dsx build/template.elf

build/devloop.elf: source/main.c devloop_return.h
build/loopcheck.elf: examples/loopcheck.c devloop_return.h
build/crashtest.elf: examples/crashtest.c devloop_return.h devloop_watchdog.h
build/template.elf: skills/devloop-3ds/template.c devloop_return.h
build/devloop.smdh: ABOUT = "Dev Loop" "Takes test builds over Wi-Fi"
build/loopcheck.smdh: ABOUT = "Loop check" "Example for Dev Loop"
build/crashtest.smdh: ABOUT = "Crash test" "Crashes on purpose, for Dev Loop"

build/%.elf:
	@mkdir -p build
	$(CC) $(CFLAGS) $< $(LDFLAGS) -o $@
build/%.smdh:
	@mkdir -p build
	$(TOOLS)/smdhtool --create $(ABOUT) "KClough" $(CTRU)/default_icon.png $@
build/%.3dsx: build/%.elf build/%.smdh
	$(TOOLS)/3dsxtool $< $@ --smdh=build/$*.smdh

clean:
	rm -rf build
.PHONY: all clean
.SECONDARY:
