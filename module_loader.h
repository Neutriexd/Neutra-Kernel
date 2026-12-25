#ifndef NEUTRA_TEST_MODULE_LOADER_H
#define NEUTRA_TEST_MODULE_LOADER_H

#include <stdint.h>

#define NTRKRNL_MODULE_MAX_SEGMENTS 16u

typedef struct {
    uint64_t start;
    uint64_t end;
} NtrkrnlLoadRange;

typedef struct {
    uint64_t load_bias;
    uint64_t min_vaddr;
    uint64_t max_vaddr;
    uint64_t dynsym;
    uint64_t dynstr;
    uint64_t strsz;
    uint64_t symcount;
    uint64_t syment;
    NtrkrnlLoadRange ranges[NTRKRNL_MODULE_MAX_SEGMENTS];
    uint32_t range_count;
} NtrkrnlModule;

typedef enum {
    NTRKRNL_LOAD_OK = 0,
    NTRKRNL_LOAD_BAD_BOOT_INFO,
    NTRKRNL_LOAD_MODULE_MISSING,
    NTRKRNL_LOAD_BAD_ELF,
    NTRKRNL_LOAD_MEMORY_UNAVAILABLE,
    NTRKRNL_LOAD_BAD_DYNAMIC
} NtrkrnlLoadStatus;

NtrkrnlLoadStatus ntrkrnl_module_load(uint32_t multiboot_info, NtrkrnlModule *module);
void *ntrkrnl_module_symbol(const NtrkrnlModule *module, const char *name);
const char *ntrkrnl_load_status_string(NtrkrnlLoadStatus status);

#endif
