# NTRKRNL ABI module host test

This is a separate test folder alongside `Neutra Ver 1`. From WSL, run:

```sh
make -C "/mnt/d/code_stuff/Neutra test" run-win
```

Or run `make -C "/mnt/d/code_stuff/Neutra test"` to build only the ISO.

`kernel.c` is the tiny Multiboot2 entry point; `entry_main()` calls
`prep_neutra()` for module loading and ABI setup. `loader.c` finds the
`ntrkrnl` Multiboot2 module, validates its x86-64 `ET_DYN` ELF image, copies
its load segments, applies supported RELA relocations, and resolves the
exported `ntrkrnl_get_abi_v2` symbol through the module's dynamic symbol table.
The small ABI v2 table supplies VGA clear/write and explicit OS-start functions.
These versioned ABI entries are the supported public interface; see
`NTRKRNL_FUNCTIONS.txt` for their signatures and behavior. That catalog also
indexes all defined global/weak ELF function exports. Entries outside the ABI
table are implementation symbols without a versioned API or compatibility
guarantee; some descriptions are inferred from their names. They can still be
resolved by name with `ntrkrnl_module_symbol()`. Boot-animation functions are
not part of the ABI and are hidden from the module's dynamic exports. The host
remains idle unless explicitly configured to start the OS.

To explicitly start Neutra for a later test, change `CFG_START_NEUTRA_OS` in
`kernel.c` to `1`. `CFG_BOOT_ANIMATION` configures the animation flag passed
through ABI v2. The module currently uses its linker-selected load address
(`0x02000000`), so the host verifies that the complete load range is available
RAM and does not overlap the GRUB module.

The ISO contains only `ENTRY.ELF` and `NTRKRNL.ELF`; it has no FAT image or
userland programs. The ordinary kernel build remains separate.
