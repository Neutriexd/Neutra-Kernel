#include <stdint.h>

#include "ntrkrnl_abi.h"
#include "module_loader.h"

#define CFG_START_NEUTRA_OS 0u
#define CFG_BOOT_ANIMATION 1u

static uint32_t multiboot_info_address;
static const NtrkrnlAbiV2 *neutra_abi;

static void port_out8(uint16_t port, uint8_t value) {
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static uint8_t port_in8(uint16_t port) {
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void serial_init(void) {
    port_out8(0x3F9, 0x00);
    port_out8(0x3FB, 0x80);
    port_out8(0x3F8, 0x01);
    port_out8(0x3F9, 0x00);
    port_out8(0x3FB, 0x03);
    port_out8(0x3FA, 0xC7);
    port_out8(0x3FC, 0x0B);
}

static void serial_write(const char *text) {
    if (text == 0) return;
    while (*text) {
        uint32_t spins = 100000u;
        while (spins-- != 0 && (port_in8(0x3FD) & 0x20u) == 0)
            __asm__ volatile("pause");
        if (spins != 0) port_out8(0x3F8, (uint8_t)*text);
        text++;
    }
}


static void halt(const char *message) {
    serial_write(message);
    serial_write("\r\n");
    if (neutra_abi != 0 && neutra_abi->vga_write != 0) {
        neutra_abi->vga_write(message);
        neutra_abi->vga_write("\n");
    }
    for (;;) __asm__ volatile("cli; hlt");
}

void prep(void) {
    serial_init();
    serial_write("Loading NTRKRNL module\r\n");

    NtrkrnlModule module;
    const NtrkrnlLoadStatus load_status = ntrkrnl_module_load(multiboot_info_address, &module);
    if (load_status != NTRKRNL_LOAD_OK) halt(ntrkrnl_load_status_string(load_status));

    void *symbol = ntrkrnl_module_symbol(&module, "ntrkrnl_get_abi_v2");
    if (symbol == 0) halt("NTRKRNL ABI v2 export not found");
    NtrkrnlGetAbiV2 get_abi = (NtrkrnlGetAbiV2)(uintptr_t)symbol;
    const NtrkrnlAbiV2 *abi = get_abi(NTRKRNL_ABI_VERSION);
    if (abi == 0 || abi->version != NTRKRNL_ABI_VERSION || abi->size < sizeof(NtrkrnlAbiV2) ||
        abi->vga_write == 0 || abi->vga_clear == 0 || abi->start_os == 0)
        halt("NTRKRNL ABI v2 is incompatible") ; 
    neutra_abi = abi;
    
    if (CFG_START_NEUTRA_OS) {
        const NtrkrnlConfigV2 config = {
            .size = sizeof(NtrkrnlConfigV2),
            .flags = CFG_BOOT_ANIMATION ? NTRKRNL_CONFIG_BOOT_ANIMATION : 0u,
        };
        if (neutra_abi->start_os(multiboot_info_address, &config) != 0)
            halt("Neutra OS start returned unexpectedly");
        halt("Neutra OS start returned");
    }
}

void entry_main(uint32_t multiboot_info) {
    multiboot_info_address = multiboot_info;
    prep();

    // os code goes here


    neutra_abi->vga_write("Hello World!\n");



    for (;;) __asm__ volatile("cli; hlt");
}
