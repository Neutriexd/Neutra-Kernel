# Neutra Kernel (NTRKRNL)

NTRKRNL is the modular kernel component of the Neutra OS project.

It is an x86-64 ELF64 kernel module (`ET_DYN`) designed to be loaded and controlled by an external host.

Instead of starting Neutra OS directly, the host loads NTRKRNL and communicates with it through a defined interface called **NTRKRNL ABI v1**.

This architecture separates the host, kernel functionality and additional ELF modules.

---

# 1. Architecture

NTRKRNL is not a standalone executable kernel.

It is designed to be loaded by a separate host, which controls its initialization and access to its functionality.

```text
                    GRUB
                      |
                      v
                  ENTRY.ELF
                  (Host)
                      |
                      v
                  kernel.c
                      |
                      v
                   loader.c
                      |
                      v
                 NTRKRNL.ELF
                      |
                      v
                NTRKRNL ABI v1
                      |
          +-----------+-----------+
          |           |           |
          v           v           v
         VGA        Memory      Network
                      |
                      v
                 User Modules
                      |
          +-----------+-----------+
          |           |           |
          v           v           v
       NXBASE       NXFS        NXGUI
          |           |           |
          +-----------+-----------+
                      |
                      v
                 Neutra OS
```

The host does not need to start Neutra OS immediately after loading NTRKRNL.

It can retrieve the ABI, access available functionality and remain idle.

# 2. Technical Details

| Property | Value |
|---|---|
| Architecture | x86-64 |
| Binary Format | ELF64 |
| Kernel ELF Type | ET_DYN |
| Component Type | Loadable Kernel Module |
| ELF Entry Point | 0 |
| ABI | NTRKRNL ABI v1 |
| Bootloader | GRUB |
| Host Required | Yes |
| Module Format | ELF64 |

# 3. Requirements

Before building the project, you need:

| Tool | Purpose |
|---|---|
| GCC / x86-64 cross-compiler | Compile C source |
| NASM | Assemble boot code |
| GNU Binutils | ELF linking and inspection |
| GRUB | Bootloader |
| QEMU | Virtual machine testing |
| Make | Build automation |

You should also understand basic C programming, pointers, function pointers and ELF files.

# 4. Project Structure

The repository is organized as follows:

```text
├── Makefile
├── README.md
├── kernel.c
├── loader.c
├── module_loader.h
├── grub/
│   └── grub.cfg
├── build/
│   ├── ENTRY.ELF
│   ├── NTRKRNL.ELF
│   ├── entry_linker.ld
│   ├── fatdisk.img
│   ├── header.o
│   ├── kernel.o
│   ├── loader.o
│   ├── main.o
│   ├── mkfat32
│   ├── iso-root/
│   │   └── boot/
│   │       ├── ENTRY.ELF
│   │       ├── NTRKRNL.ELF
│   │       └── grub/
│   │           └── grub.cfg
│   └── user/
│       ├── NEUTRA.ELF
│       ├── NEUTRAW.ELF
│       ├── NXBASE.ELF
│       ├── NXBOOT.ELF
│       ├── NXFS.ELF
│       ├── NXGUI.ELF
│       ├── NXIMAGE.ELF
│       ├── NXNET.ELF
│       ├── NXPROC.ELF
│       └── NXWEB.ELF
├── neutra-test.iso
└── serial.log
```

## 4.1 Source Files

**`kernel.c`**

Contains the host implementation. It initializes serial output, loads NTRKRNL, resolves the ABI and controls whether Neutra OS should start.

**`loader.c`**

Contains the module-loading implementation.

**`module_loader.h`**

Defines the module loader's public interface and associated declarations.

**`Makefile`**

Automates compilation, linking and image generation.

**`grub/grub.cfg`**

Contains the GRUB boot configuration.

**`build/entry_linker.ld`**

Contains the linker configuration used for the host entry binary.

## 4.2 Build Directory

The `build/` directory contains generated objects, ELF binaries and boot images.

It is not the primary source directory.

# 5. Creating a Basic Host

The first step is creating a host that can be started independently of NTRKRNL.

Create or edit `kernel.c`.

Start with:

```c
#include <stdint.h>

void entry_main(uint32_t multiboot_info)
{
    (void)multiboot_info;

    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}
```

The function `entry_main()` is the host entry function.

It receives the Multiboot information supplied by the bootloader.

The exact handoff depends on the boot assembly and GRUB protocol.

The host should now have a minimal entry point.

# 6. Adding Serial Output

Before loading NTRKRNL, we need a way to debug the host.

We will use COM1.

## 6.1 Port Output

Add:

```c
static void port_out8(uint16_t port, uint8_t value)
{
    __asm__ volatile(
        "outb %0, %1"
        :
        : "a"(value), "Nd"(port)
    );
}
```

This function writes an 8-bit value to an I/O port.

## 6.2 Port Input

Add:

```c
static uint8_t port_in8(uint16_t port)
{
    uint8_t value;

    __asm__ volatile(
        "inb %1, %0"
        : "=a"(value)
        : "Nd"(port)
    );

    return value;
}
```

This function reads an 8-bit value from an I/O port.

## 6.3 Initialize COM1

```c
static void serial_init(void)
{
    port_out8(0x3F9, 0x00);
    port_out8(0x3FB, 0x80);
    port_out8(0x3F8, 0x01);
    port_out8(0x3F9, 0x00);
    port_out8(0x3FB, 0x03);
    port_out8(0x3FA, 0xC7);
    port_out8(0x3FC, 0x0B);
}
```

This configures the first serial port.

## 6.4 Write Text

```c
static void serial_write(const char *text)
{
    if (text == 0)
        return;

    while (*text) {
        uint32_t spins = 100000u;

        while (spins-- != 0 &&
               (port_in8(0x3FD) & 0x20u) == 0)
            __asm__ volatile("pause");

        if (spins != 0)
            port_out8(0x3F8, (uint8_t)*text);

        text++;
    }
}
```

The function waits for the transmitter to become ready and then sends each character.

## 6.5 Test Serial Output

Modify the entry function:

```c
void entry_main(uint32_t multiboot_info)
{
    (void)multiboot_info;

    serial_init();

    serial_write("HOST: Basic Host started\r\n");

    for (;;)
        __asm__ volatile("cli; hlt");
}
```

Expected output:

```text
HOST: Basic Host started
```

# 7. Preparing the Module Loader

Now we need to load NTRKRNL.

The project already contains:

```text
loader.c
module_loader.h
```

These files implement and expose the module loader.

Include the header in `kernel.c`:

```c
#include "module_loader.h"
```

The host needs a module structure:

```c
NtrkrnlModule module;
```

This structure represents the loaded NTRKRNL module.

The loader must provide the following capabilities:

- Read ELF64 files.
- Validate the ELF architecture.
- Recognize `ET_DYN`.
- Load ELF segments.
- Allocate and initialize BSS.
- Apply required relocations.
- Resolve exported symbols.

The exact implementation is contained in `loader.c`.

# 8. Loading NTRKRNL

The current module is built as:

```text
Format:       ELF64
Architecture: x86-64
Type:         ET_DYN
Entry Point:  0
```

The test loader currently uses:

```text
0x02000000
```

as its fixed load address.

The host must not jump to the module's ELF entry point.

Instead, it loads the module and resolves its exported ABI function.

The loader is called through:

```c
const NtrkrnlLoadStatus load_status =
    ntrkrnl_module_load(
        multiboot_info_address,
        &module
    );
```

Check whether loading succeeded:

```c
if (load_status != NTRKRNL_LOAD_OK) {
    serial_write("HOST: NTRKRNL loading failed\r\n");

    for (;;)
        __asm__ volatile("cli; hlt");
}
```

Only continue when the module has been loaded successfully.

# 9. NTRKRNL ABI

NTRKRNL exposes its functionality through an Application Binary Interface.

The exported symbol is:

```c
ntrkrnl_get_abi_v1
```

The host retrieves this function using the module loader.

```c
void *symbol =
    ntrkrnl_module_symbol(
        &module,
        "ntrkrnl_get_abi_v1"
    );
```

Check whether the symbol exists:

```c
if (symbol == 0) {
    serial_write("HOST: ABI export not found\r\n");

    for (;;)
        __asm__ volatile("cli; hlt");
}
```

Convert the symbol into the correct function pointer:

```c
NtrkrnlGetAbiV1 get_abi =
    (NtrkrnlGetAbiV1)(uintptr_t)symbol;
```

Request ABI version 1:

```c
const NtrkrnlAbiV1 *abi =
    get_abi(NTRKRNL_ABI_VERSION);
```

The returned structure contains the functions provided by NTRKRNL.

## 9.1 Validate the ABI

Before using the ABI, check its version and required functions:

```c
if (abi == 0 ||
    abi->version != NTRKRNL_ABI_VERSION ||
    abi->size < sizeof(NtrkrnlAbiV1) ||
    abi->vga_write == 0 ||
    abi->vga_clear == 0 ||
    abi->start_os == 0) {

    serial_write("HOST: ABI incompatible\r\n");

    for (;;)
        __asm__ volatile("cli; hlt");
}
```

The host should never call an ABI function before validating the interface.

# 10. Accessing VGA

After retrieving the ABI, the host can use NTRKRNL's VGA implementation.

Store the interface:

```c
static const NtrkrnlAbiV1 *neutra_abi;

neutra_abi = abi;
```

Clear the screen:

```c
neutra_abi->vga_clear();
```

Write text:

```c
neutra_abi->vga_write("Hello World!\n");
```

The host does not implement these functions.

It calls the implementations provided by NTRKRNL.

This is the purpose of the ABI.

# 11. User Modules

NTRKRNL is designed to work with additional ELF modules.

These modules are stored in:

```text
build/user/
```

The current build contains:

```text
build/user/
├── NEUTRA.ELF
├── NEUTRAW.ELF
├── NXBASE.ELF
├── NXBOOT.ELF
├── NXFS.ELF
├── NXGUI.ELF
├── NXIMAGE.ELF
├── NXNET.ELF
├── NXPROC.ELF
└── NXWEB.ELF
```

## 11.1 Why Separate Modules?

Instead of placing all functionality into one enormous ELF binary, Neutra separates components into individual ELF files.

This provides a modular architecture.

Each component can be built independently and loaded according to the requirements of the kernel.

The exact loading mechanism and dependencies are determined by the module implementations.

## 11.2 Module Overview

| Module | Component |
|---|---|
| `NEUTRA.ELF` | Neutra component |
| `NEUTRAW.ELF` | Neutra component |
| `NXBASE.ELF` | Base functionality |
| `NXBOOT.ELF` | Boot functionality |
| `NXFS.ELF` | Filesystem functionality |
| `NXGUI.ELF` | Graphical interface |
| `NXIMAGE.ELF` | Image functionality |
| `NXNET.ELF` | Networking |
| `NXPROC.ELF` | Process management |
| `NXWEB.ELF` | Web functionality |

These files are part of the Neutra module ecosystem.

They should not be confused with the host executable or NTRKRNL itself.

## 11.3 Build Output

The user modules must be available in the expected directory when the build system prepares the boot image.

```text
build/
├── ENTRY.ELF
├── NTRKRNL.ELF
└── user/
    ├── NEUTRA.ELF
    ├── NEUTRAW.ELF
    ├── NXBASE.ELF
    ├── NXBOOT.ELF
    ├── NXFS.ELF
    ├── NXGUI.ELF
    ├── NXIMAGE.ELF
    ├── NXNET.ELF
    ├── NXPROC.ELF
    └── NXWEB.ELF
```

# 12. Controlling OS Initialization

Loading NTRKRNL does not automatically start Neutra OS.

The host controls when the operating system initialization begins.

The Basic Host uses:

```c
#define CFG_START_NEUTRA_OS 0u
#define CFG_BOOT_ANIMATION 1u
```

With `CFG_START_NEUTRA_OS` set to `0`, the host only loads NTRKRNL and accesses its ABI.

The OS initialization function is:

```c
neutra_abi->start_os(
    multiboot_info_address,
    &config
);
```

It can be called explicitly when the host is configured to start Neutra OS.

# 13. Linking

The project contains:

```text
build/entry_linker.ld
```

This linker script defines the memory layout and linking configuration for the entry binary.

The host and NTRKRNL are separate ELF binaries.

The host must be linked with its startup code and module loader.

The exact linker arguments are controlled by the Makefile.

# 14. GRUB

The project uses:

```text
grub/grub.cfg
```

The generated boot directory contains:

```text
build/iso-root/boot/
├── ENTRY.ELF
├── NTRKRNL.ELF
└── grub/
    └── grub.cfg
```

GRUB loads the host.

The host subsequently loads NTRKRNL.

This means that GRUB does not need to execute NTRKRNL as an ordinary kernel entry point.

# 15. Building the Project

The repository uses a Makefile to automate the build.

Build the project using:

```bash
make
```

The generated files include:

```text
build/
├── ENTRY.ELF
├── NTRKRNL.ELF
├── fatdisk.img
└── user/
```

The ISO is generated as:

```text
neutra-test.iso
```

The precise build targets and dependencies are defined in the Makefile.

# 16. Inspecting the ELF Files

You can inspect the resulting binaries with `readelf`.

Inspect NTRKRNL:

```bash
readelf -h build/NTRKRNL.ELF
```

Check its exported ABI:

```bash
readelf -Ws build/NTRKRNL.ELF | grep ntrkrnl_get_abi_v1
```

Check its relocations:

```bash
readelf -r build/NTRKRNL.ELF
```

The module should report:

```text
Class:   ELF64
Machine: Advanced Micro Devices X86-64
Type:    DYN
```

The entry point is intentionally zero.

# 17. Testing with QEMU

After generating the ISO, run:

```bash
qemu-system-x86_64 \
    -cdrom neutra-test.iso \
    -serial stdio \
    -m 256M
```

Serial output can be used to debug the host and module loader.

The Basic Host should:

1. Start through GRUB.
2. Initialize serial communication.
3. Load NTRKRNL.
4. Resolve ABI v1.
5. Validate the ABI.
6. Access VGA functions.
7. Print `Hello World!`.
8. Remain idle without explicitly starting Neutra OS.

# 18. Current NTRKRNL Build

The current module has the following characteristics:

| Property | Value |
|---|---|
| Architecture | x86-64 |
| Format | ELF64 |
| Type | ET_DYN |
| Entry Point | 0 |
| ABI | NTRKRNL ABI v1 |
| Load Address | `0x02000000` |
| ELF Size | Approximately 1.53 MB |
| Relative Relocations | 1,976 |
| Largest BSS Region | Approximately 65.5 MiB |

Additional memory is required for BSS and runtime allocations.
