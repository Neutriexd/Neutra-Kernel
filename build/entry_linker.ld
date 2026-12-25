OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)
ENTRY(start)
SECTIONS
{
    . = 0x00800000;
    __kernel_start = .;
    .multiboot_header : ALIGN(8)
    {
        KEEP(*(.multiboot_header))
    }
    .text.boot : ALIGN(4K)
    {
        KEEP(*(.text.boot))
    }
    .text : ALIGN(4K)
    {
        *(.text .text.*)
    }
    .rodata : ALIGN(4K)
    {
        *(.rodata .rodata.*)
    }
    .data : ALIGN(4K)
    {
        *(.data .data.*)
    }
    .bss (NOLOAD) : ALIGN(4K)
    {
        *(COMMON)
        *(.bss .bss.*)
    }
    __kernel_end = .;
    /DISCARD/ :
    {
        *(.note.GNU-stack)
        *(.gnu_debuglink)
        *(.gnu.lto_*)
        *(.eh_frame .eh_frame.*)
    }
}
