# Makefile for vtoy_picker.efi (GNU-EFI, x86_64)
#   Debian/Ubuntu:  sudo apt install build-essential gnu-efi
#   make            -> vtoy_picker.efi
#   make test-stub  -> test/ventoy_stub.efi (fake Ventoy used for QEMU testing)
#   Options: make CFLAGS_EXTRA='-DROTATE_UI=90 -DSWAP_TOUCH_AXES=1 -DTOUCH_DEBUG=1'
#   Version: make VERSION=1.0.1   (shown as "v1.0.1" beside the name; default 1.0.1)

ARCH       := x86_64
EFIINC     ?= /usr/include/efi
EFILIB     ?= /usr/lib
CC         ?= gcc
LD         ?= ld
OBJCOPY    ?= objcopy

CFLAGS  = -I$(EFIINC) -I$(EFIINC)/$(ARCH) -I$(EFIINC)/protocol -Isrc \
          -O2 -Wall -Wextra -Wno-unused-parameter -Wno-pointer-sign -Wno-missing-field-initializers \
          -fpic -fshort-wchar -ffreestanding -fno-stack-protector -fno-stack-check \
          -fno-strict-aliasing -mno-red-zone -maccumulate-outgoing-args \
          -mno-mmx -mno-sse -DGNU_EFI_USE_MS_ABI -DEFI_FUNCTION_WRAPPER $(CFLAGS_EXTRA) \
          -DPICKER_VERSION='L"$(VERSION)"'
#   Version shown on the main screen:  make VERSION=1.0.1   (a leading v is dropped)
VERSION ?= 1.0.1
LDFLAGS = -nostdlib -znocombreloc -T $(EFILIB)/elf_$(ARCH)_efi.lds -shared -Bsymbolic \
          -L$(EFILIB) $(EFILIB)/crt0-efi-$(ARCH).o

OBJS = src/vtoy_picker.o src/util.o src/json.o src/exfat.o

all: vtoy_picker.efi

src/vtoy_picker.o: src/font8x16.h src/picker.h
src/util.o src/json.o src/exfat.o: src/picker.h

vtoy_picker.so: $(OBJS)
	$(LD) $(LDFLAGS) $^ -o $@ -lefi -lgnuefi

test/ventoy_stub.o: CFLAGS += -Isrc
test/ventoy_stub.so: test/ventoy_stub.o src/util.o
	$(LD) $(LDFLAGS) $^ -o $@ -lefi -lgnuefi

%.efi: %.so
	$(OBJCOPY) -j .text -j .sdata -j .data -j .rodata -j .dynamic -j .dynsym -j .rel \
	           -j .rela -j .rel.* -j .rela.* -j .reloc --output-target pei-x86-64 --subsystem=10 $< $@

test-stub: test/ventoy_stub.efi

src/font8x16.h:
	python3 tools/mkfont.py

# Host-side tests for the ventoy.json editor. Uses the host compiler, not the EFI flags.
json-test:
	gcc -Wall -Wextra -O2 -fshort-wchar -Itest/host-efi -Isrc -o /tmp/json_clear_test test/json_clear_test.c src/json.c
	/tmp/json_clear_test

clean:
	rm -f src/*.o test/*.o *.so test/*.so test/*.efi vtoy_picker.efi

.PHONY: all clean test-stub json-test
