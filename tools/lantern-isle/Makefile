# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

# Makes lantern-isle.3dsx with devkitPro's tools. See README.md for what has to run before.

ifeq ($(strip $(DEVKITPRO)),)
$(error Set DEVKITPRO to the folder of devkitPro, for example /opt/devkitpro)
endif

export PATH := $(DEVKITPRO)/tools/bin:$(DEVKITPRO)/devkitARM/bin:$(PATH)

NAME     := lantern-isle
CC       := arm-none-eabi-gcc
CPU      := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS   := -g -Wall -O2 -mword-relocations -ffunction-sections -D__3DS__ $(CPU) \
            -I$(DEVKITPRO)/libctru/include -Ibuild
LDFLAGS  := -specs=3dsx.specs -g $(CPU) -L$(DEVKITPRO)/libctru/lib
LIBS     := -lcitro3d -lctru -lm

TEXTURES := $(patsubst gfx/%.t3s,build/%.t3x,$(sort $(wildcard gfx/*.t3s)))
# In this order they are linked, so that the same tools give the same file.
DATA     := build/isle.bin build/scene.shbin $(TEXTURES)

.PHONY: all clean
.SECONDARY:

all: $(NAME).3dsx

build:
	mkdir -p $@

build/isle.bin: data/isle.bin | build
	cp $< $@

build/%.shbin: source/%.v.pica | build
	picasso -o $@ $<

build/%.t3x: gfx/%.t3s gfx/%.png | build
	tex3ds -i $< -o $@

# Each file becomes a piece of memory that is named after it, with a header.
build/%.s: build/%
	bin2s -a 4 -H build/$(subst .,_,$*).h $< > $@

build/%.data.o: build/%.s
	$(CC) -x assembler-with-cpp -g $(CPU) -c $< -o $@

build/main.o: source/main.c source/isle_names.h $(DATA:=.s)
	$(CC) $(CFLAGS) -c $< -o $@

$(NAME).elf: $(DATA:=.data.o) build/main.o
	$(CC) $(LDFLAGS) $^ $(LIBS) -o $@

$(NAME).smdh: icon.png
	smdhtool --create "Lantern Isle" "A small scene to try picture effects with" "Fusion3DS" $< $@

$(NAME).3dsx: $(NAME).elf $(NAME).smdh
	3dsxtool $< $@ --smdh=$(NAME).smdh

clean:
	rm -rf build $(NAME).elf $(NAME).smdh
