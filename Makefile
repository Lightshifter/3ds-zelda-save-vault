export DEVKITPRO ?= /opt/devkitpro
export DEVKITARM ?= $(DEVKITPRO)/devkitARM
export PATH := $(DEVKITARM)/bin:$(DEVKITPRO)/tools/bin:$(PATH)

ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS := -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections $(ARCH) -D__3DS__ -I$(DEVKITPRO)/libctru/include
SPECS := 3dsx.specs

.PHONY: all clean assets screenshots-host
all: Zelda-Save-Vault.cia Zelda-Save-Vault.3dsx

assets:
	python3 generate_assets.py

source/fonts.h icon.png banner.png audio.wav: generate_assets.py
	python3 generate_assets.py

build/main.o: source/main.c source/fonts.h source/vault.h source/ui.h
	mkdir -p build
	$(DEVKITARM)/bin/arm-none-eabi-gcc $(CFLAGS) -c source/main.c -o $@

build/vault.elf: build/main.o
	$(DEVKITARM)/bin/arm-none-eabi-g++ $(ARCH) -specs=$(SPECS) -Wl,--gc-sections -o $@ $< -L$(DEVKITPRO)/libctru/lib -lctru -lm

icon.icn: icon.png
	bannertool makesmdh -s "Zelda Save Vault" -l "Back up and restore Wind Waker and Twilight Princess saves" -p "Lightshifter" -i icon.png -o icon.icn

banner.bnr: banner.png audio.wav
	bannertool makebanner -i banner.png -a audio.wav -o banner.bnr

Zelda-Save-Vault.cia: build/vault.elf vault.rsf icon.icn banner.bnr
	makerom -f cia -o $@ -elf build/vault.elf -rsf vault.rsf -icon icon.icn -banner banner.bnr -target t

Zelda-Save-Vault.3dsx: build/vault.elf icon.icn
	3dsxtool build/vault.elf $@ --smdh=icon.icn

screenshots-host: source/main.c source/fonts.h source/vault.h source/ui.h tests/test.c
	mkdir -p build
	gcc -std=gnu11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -DHOST_PREVIEW -DVAULT_TEST tests/test.c -lm -o build/test
	./build/test
	python3 make_screenshots.py

clean:
	rm -rf build Zelda-Save-Vault.cia Zelda-Save-Vault.3dsx icon.icn banner.bnr
