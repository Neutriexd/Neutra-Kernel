ROOT := ../Neutra Ver 1
ROOT_ABS := $(shell cd "$(ROOT)" && pwd)

CC64 ?= x86_64-linux-gnu-gcc
LD64 ?= x86_64-linux-gnu-ld
NASM ?= nasm
GRUB_MKRESCUE ?= grub-mkrescue
QEMU_WIN64 ?= "/mnt/c/Program Files/qemu/qemu-system-x86_64.exe"
QEMU_WIN_ACCEL ?= whpx
QEMU_WIN_CPU ?= qemu64,+rdrand

BUILD_DIR := build
ENTRY_ELF := $(BUILD_DIR)/ENTRY.ELF
TEST_KERNEL := $(BUILD_DIR)/NTRKRNL.ELF
ISO_ROOT := $(BUILD_DIR)/iso-root
ISO_IMAGE := neutra-test.iso

ENTRY_CFLAGS := -m64 -ffreestanding -fno-stack-protector -fno-pie -fno-asynchronous-unwind-tables \
	-fcf-protection=none -mno-red-zone -mgeneral-regs-only -mcmodel=small -O2 -Wall -Wextra \
	-DNEUTRA_X86_64=1 -I"$(ROOT_ABS)/src/kernel"

.PHONY: all iso run-win force-entry force-kernel-build

all: iso

iso: $(ENTRY_ELF) $(TEST_KERNEL)
	mkdir -p "$(ISO_ROOT)/boot/grub"
	cp "$(ENTRY_ELF)" "$(ISO_ROOT)/boot/ENTRY.ELF"
	cp "$(TEST_KERNEL)" "$(ISO_ROOT)/boot/NTRKRNL.ELF"
	cp grub/grub.cfg "$(ISO_ROOT)/boot/grub/grub.cfg"
	$(GRUB_MKRESCUE) -o "$(ISO_IMAGE)" "$(ISO_ROOT)"

run-win: iso
	$(QEMU_WIN64) -cpu $(QEMU_WIN_CPU) \
		-machine pc,accel=$(QEMU_WIN_ACCEL),pcspk-audiodev=audio0 \
		-cdrom "$$(wslpath -w $(ISO_IMAGE))" -serial file:serial.log \
		-device piix3-usb-uhci -device rtl8139,netdev=n0 -netdev user,id=n0 \
		-boot d -m 256 -vga std -display sdl,gl=on -audiodev dsound,id=audio0 \
		-device AC97,audiodev=audio0

$(ENTRY_ELF): force-entry kernel.c loader.c
	mkdir -p "$(BUILD_DIR)"
	$(CC64) -E -P -x c -DNEUTRA_X86_64=1 -DNEUTRA_ENTRY_STAGE=1 \
		"$(ROOT_ABS)/src/linker.ld" -o "$(BUILD_DIR)/entry_linker.ld"
	$(NASM) -DNEUTRA_X86_64=1 -DNEUTRA_VGA_TEXT=1 -f elf64 \
		"$(ROOT_ABS)/src/boot/header.asm" -o "$(BUILD_DIR)/header.o"
	$(NASM) -DNEUTRA_X86_64=1 -DNEUTRA_ENTRY_STAGE=1 -f elf64 \
		"$(ROOT_ABS)/src/boot/main.asm" -o "$(BUILD_DIR)/main.o"
	$(CC64) $(ENTRY_CFLAGS) -c kernel.c -o "$(BUILD_DIR)/kernel.o"
	$(CC64) $(ENTRY_CFLAGS) -c loader.c -o "$(BUILD_DIR)/loader.o"
	$(LD64) -m elf_x86_64 -T "$(BUILD_DIR)/entry_linker.ld" -nostdlib \
		-o "$@" "$(BUILD_DIR)/header.o" "$(BUILD_DIR)/main.o" \
		"$(BUILD_DIR)/kernel.o" "$(BUILD_DIR)/loader.o" \
		$$($(CC64) -m64 -print-libgcc-file-name)

$(TEST_KERNEL): force-kernel-build
	$(MAKE) -C "$(ROOT_ABS)" x64-ntrkrnl-module
	cp "$(ROOT_ABS)/build/x86_64/NTRKRNL.MODULE.ELF" "$@"

force-entry force-kernel-build:
