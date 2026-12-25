#include "module_loader.h"

#include <stddef.h>
#include <stdint.h>

#define MB2_TAG_END 0u
#define MB2_TAG_MODULE 3u
#define MB2_TAG_MMAP 6u
#define ELF_PT_LOAD 1u
#define ELF_PT_DYNAMIC 2u
#define ELF_TYPE_DYN 3u
#define ELF_MACHINE_X86_64 62u
#define ELF_SHN_UNDEF 0u
#define ELF_SHN_ABS 0xFFF1u
#define ELF_STB_GLOBAL 1u
#define ELF_STB_WEAK 2u
#define ELF_STV_DEFAULT 0u
#define ELF_STV_PROTECTED 3u
#define ELF_DT_NULL 0
#define ELF_DT_NEEDED 1
#define ELF_DT_HASH 4
#define ELF_DT_STRTAB 5
#define ELF_DT_SYMTAB 6
#define ELF_DT_RELA 7
#define ELF_DT_RELASZ 8
#define ELF_DT_RELAENT 9
#define ELF_DT_STRSZ 10
#define ELF_DT_SYMENT 11
#define ELF_DT_JMPREL 23
#define ELF_DT_PLTRELSZ 2
#define ELF_DT_PLTREL 20
#define ELF_DT_RELACOUNT 0x6FFFFFF9
#define ELF_R_X86_64_NONE 0u
#define ELF_R_X86_64_64 1u
#define ELF_R_X86_64_PC32 2u
#define ELF_R_X86_64_GLOB_DAT 6u
#define ELF_R_X86_64_JUMP_SLOT 7u
#define ELF_R_X86_64_RELATIVE 8u
#define ELF_R_X86_64_32 10u
#define ELF_R_X86_64_32S 11u
#define MODULE_LOAD_BASE 0x02000000ull
#define MODULE_ADDRESS_LIMIT 0x1000000000ull
#define MAX_DYNAMIC_ENTRIES 512u
#define MAX_RELOCATIONS 16384u
#define MAX_SYMBOLS 65536u
#define MAX_MODULE_SPAN 0x10000000ull

typedef struct __attribute__((packed)) {
    uint32_t type;
    uint32_t size;
} Mb2Tag;

typedef struct __attribute__((packed)) {
    uint32_t type;
    uint32_t size;
    uint32_t start;
    uint32_t end;
    char command[1];
} Mb2ModuleTag;

typedef struct __attribute__((packed)) {
    uint32_t type;
    uint32_t size;
    uint32_t entry_size;
    uint32_t entry_version;
} Mb2MmapTag;

typedef struct __attribute__((packed)) {
    uint64_t address;
    uint64_t length;
    uint32_t type;
    uint32_t reserved;
} Mb2MmapEntry;

typedef struct __attribute__((packed)) {
    unsigned char ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t program_offset;
    uint64_t section_offset;
    uint32_t flags;
    uint16_t header_size;
    uint16_t program_entry_size;
    uint16_t program_count;
    uint16_t section_entry_size;
    uint16_t section_count;
    uint16_t section_names_index;
} Elf64Header;

typedef struct __attribute__((packed)) {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t virtual_address;
    uint64_t physical_address;
    uint64_t file_size;
    uint64_t memory_size;
    uint64_t alignment;
} Elf64ProgramHeader;

typedef struct __attribute__((packed)) {
    int64_t tag;
    uint64_t value;
} Elf64Dynamic;

typedef struct __attribute__((packed)) {
    uint64_t offset;
    uint64_t info;
    int64_t addend;
} Elf64Rela;

typedef struct __attribute__((packed)) {
    uint32_t name;
    uint8_t info;
    uint8_t other;
    uint16_t section;
    uint64_t value;
    uint64_t size;
} Elf64Symbol;

typedef struct {
    uint64_t hash;
    uint64_t rela;
    uint64_t relasz;
    uint64_t relaent;
    uint64_t jmprel;
    uint64_t pltrelsz;
    uint64_t strtab;
    uint64_t strsz;
    uint64_t symtab;
    uint64_t syment;
    uint64_t symcount;
    int has_dynamic;
    int uses_rela_plt;
    int has_needed;
} DynamicInfo;

static void copy_bytes(void *destination, const void *source, uint64_t length) {
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;

    while (length--)
        *out++ = *in++;
}

static void clear_bytes(void *destination, uint64_t length) {
    uint8_t *out = (uint8_t *)destination;

    while (length--)
        *out++ = 0;
}

static int range_end(uint64_t start, uint64_t length, uint64_t *end) {
    if (end == 0 || length == 0 || start > UINT64_MAX - length) return 0;
    *end = start + length;
    return 1;
}

static int ranges_overlap(uint64_t first_start, uint64_t first_end, uint64_t second_start, uint64_t second_end) {
    return first_start < second_end && second_start < first_end;
}

static int multiboot_info_size(uint32_t address, uint32_t *size_out) {
    if (address == 0 || size_out == 0) return 0;
    const uint8_t *info = (const uint8_t *)(uintptr_t)address;
    const uint32_t size = *(const uint32_t *)info;
    if (size < 16u || size > UINT32_MAX - address) return 0;
    *size_out = size;
    return 1;
}

static int memory_range_available(uint32_t info_address, uint64_t start, uint64_t length) {
    uint32_t total_size = 0;
    uint64_t end = 0;
    if (!multiboot_info_size(info_address, &total_size) || !range_end(start, length, &end)) return 0;
    const uint8_t *info = (const uint8_t *)(uintptr_t)info_address;
    uint32_t offset = 8u;

    while (offset <= total_size - sizeof(Mb2Tag)) {
        const Mb2Tag *tag = (const Mb2Tag *)(info + offset);
        if (tag->size < sizeof(Mb2Tag) || tag->size > total_size - offset) return 0;
        if (tag->type == MB2_TAG_MMAP && tag->size >= sizeof(Mb2MmapTag)) {
            const Mb2MmapTag *map = (const Mb2MmapTag *)tag;
            if (map->entry_size < sizeof(Mb2MmapEntry)) return 0;
            uint64_t covered_end = start;
            while (covered_end < end) {
                uint64_t next_end = covered_end;
                uint32_t entry_offset = sizeof(Mb2MmapTag);
                while (entry_offset <= tag->size && map->entry_size <= tag->size - entry_offset) {
                    const Mb2MmapEntry *entry = (const Mb2MmapEntry *)((const uint8_t *)tag + entry_offset);
                    uint64_t available_end = 0;
                    if (entry->type == 1u && entry->address <= covered_end &&
                        range_end(entry->address, entry->length, &available_end) && available_end > next_end)
                        next_end = available_end;
                    entry_offset += map->entry_size;
                }
                if (next_end == covered_end) return 0;
                covered_end = next_end < end ? next_end : end;
            }
            return 1;
        }
        if (tag->type == MB2_TAG_END) break;
        const uint32_t aligned_size = (tag->size + 7u) & ~7u;
        if (aligned_size < tag->size || aligned_size > total_size - offset) return 0;
        offset += aligned_size;
    }
    return 0;
}

static int command_is_ntrkrnl(const char *command, uint32_t maximum) {
    static const char expected[] = "ntrkrnl";
    for (uint32_t i = 0; i < sizeof(expected) - 1u; i++)
        if (i >= maximum || command[i] != expected[i]) return 0;
    return sizeof(expected) <= maximum && command[sizeof(expected) - 1u] == '\0';
}

static int find_ntrkrnl_module(uint32_t info_address, uint32_t total_size, const uint8_t **image_out, uint32_t *size_out, uint32_t *start_out) {
    if (image_out == 0 || size_out == 0 || start_out == 0) return 0;
    const uint8_t *info = (const uint8_t *)(uintptr_t)info_address;
    uint32_t offset = 8u;

    while (offset <= total_size - sizeof(Mb2Tag)) {
        const Mb2Tag *tag = (const Mb2Tag *)(info + offset);
        if (tag->size < sizeof(Mb2Tag) || tag->size > total_size - offset) return 0;
        if (tag->type == MB2_TAG_MODULE && tag->size >= offsetof(Mb2ModuleTag, command) + 1u) {
            const Mb2ModuleTag *module = (const Mb2ModuleTag *)tag;
            const uint32_t command_size = tag->size - (uint32_t)offsetof(Mb2ModuleTag, command);
            if (module->end >= module->start && command_is_ntrkrnl(module->command, command_size)) {
                const uint32_t module_size = module->end - module->start;
                if (module_size < sizeof(Elf64Header)) return 0;
                *image_out = (const uint8_t *)(uintptr_t)module->start;
                *size_out = module_size;
                *start_out = module->start;
                return 1;
            }
        }
        if (tag->type == MB2_TAG_END) break;
        const uint32_t aligned_size = (tag->size + 7u) & ~7u;
        if (aligned_size < tag->size || aligned_size > total_size - offset) return 0;
        offset += aligned_size;
    }
    return 0;
}

static int read_elf_header(const uint8_t *image, uint32_t image_size, Elf64Header *header) {
    if (image == 0 || header == 0 || image_size < sizeof(*header)) return 0;
    copy_bytes(header, image, sizeof(*header));
    if (header->ident[0] != 0x7Fu || header->ident[1] != 'E' || header->ident[2] != 'L' || header->ident[3] != 'F' ||
        header->ident[4] != 2u || header->ident[5] != 1u || header->ident[6] != 1u || header->type != ELF_TYPE_DYN ||
        header->machine != ELF_MACHINE_X86_64 || header->version != 1u || header->header_size != sizeof(*header) ||
        header->program_entry_size != sizeof(Elf64ProgramHeader) || header->program_count == 0 ||
        header->program_offset > image_size || (uint64_t)header->program_count * header->program_entry_size > image_size - header->program_offset)
        return 0;
    return 1;
}

static int read_program_header(const uint8_t *image, uint32_t image_size, const Elf64Header *header, uint32_t index, Elf64ProgramHeader *program) {
    if (index >= header->program_count) return 0;
    const uint64_t offset = header->program_offset + (uint64_t)index * header->program_entry_size;
    if (offset > image_size || sizeof(*program) > image_size - offset) return 0;
    copy_bytes(program, image + offset, sizeof(*program));
    return 1;
}

static int module_contains(const NtrkrnlModule *module, uint64_t address, uint64_t size) {
    uint64_t end = 0;
    if (module == 0 || !range_end(address, size, &end)) return 0;
    for (uint32_t i = 0; i < module->range_count; i++)
        if (address >= module->ranges[i].start && end <= module->ranges[i].end) return 1;
    return 0;
}

static int read_dynamic_info(const NtrkrnlModule *module, uint64_t dynamic_address, uint64_t dynamic_size, DynamicInfo *info) {
    if (module == 0 || info == 0 || dynamic_size < sizeof(Elf64Dynamic) ||
        dynamic_size / sizeof(Elf64Dynamic) > MAX_DYNAMIC_ENTRIES || !module_contains(module, dynamic_address, dynamic_size))
        return 0;
    *info = (DynamicInfo){.relaent = sizeof(Elf64Rela), .syment = sizeof(Elf64Symbol)};
    const Elf64Dynamic *entries = (const Elf64Dynamic *)(uintptr_t)dynamic_address;
    const uint64_t count = dynamic_size / sizeof(Elf64Dynamic);
    int terminated = 0;

    for (uint64_t i = 0; i < count; i++) {
        const Elf64Dynamic entry = entries[i];
        if (entry.tag == ELF_DT_NULL) {
            terminated = 1;
            break;
        }
        switch (entry.tag) {
        case ELF_DT_NEEDED:
            info->has_needed = 1;
            break;
        case ELF_DT_HASH:
            info->hash = entry.value;
            break;
        case ELF_DT_STRTAB:
            info->strtab = entry.value;
            break;
        case ELF_DT_STRSZ:
            info->strsz = entry.value;
            break;
        case ELF_DT_SYMTAB:
            info->symtab = entry.value;
            break;
        case ELF_DT_RELA:
            info->rela = entry.value;
            break;
        case ELF_DT_RELASZ:
            info->relasz = entry.value;
            break;
        case ELF_DT_RELAENT:
            info->relaent = entry.value;
            break;
        case ELF_DT_SYMENT:
            info->syment = entry.value;
            break;
        case ELF_DT_JMPREL:
            info->jmprel = entry.value;
            break;
        case ELF_DT_PLTRELSZ:
            info->pltrelsz = entry.value;
            break;
        case ELF_DT_PLTREL:
            info->uses_rela_plt = entry.value == ELF_DT_RELA;
            break;
        case ELF_DT_RELACOUNT:
            break;
        default:
            break;
        }
    }
    if (!terminated || info->has_needed || info->hash == 0 || info->strtab == 0 || info->strsz == 0 ||
        info->symtab == 0 || info->relaent != sizeof(Elf64Rela) || info->syment != sizeof(Elf64Symbol) ||
        !module_contains(module, info->hash, sizeof(uint32_t) * 2u))
        return 0;
    const uint32_t *hash_header = (const uint32_t *)(uintptr_t)info->hash;
    const uint32_t bucket_count = hash_header[0];
    info->symcount = hash_header[1];
    if (bucket_count > MAX_SYMBOLS || info->symcount == 0 || info->symcount > MAX_SYMBOLS ||
        !module_contains(module, info->hash, (uint64_t)(2u + bucket_count + info->symcount) * sizeof(uint32_t)) ||
        !module_contains(module, info->strtab, info->strsz) ||
        !module_contains(module, info->symtab, info->symcount * info->syment) ||
        info->relasz % info->relaent != 0 || info->relasz / info->relaent > MAX_RELOCATIONS ||
        info->pltrelsz % info->relaent != 0 || info->pltrelsz / info->relaent > MAX_RELOCATIONS ||
        (info->relasz != 0 && !module_contains(module, info->rela, info->relasz)) ||
        (info->pltrelsz != 0 && !module_contains(module, info->jmprel, info->pltrelsz)) ||
        (info->pltrelsz != 0 && !info->uses_rela_plt))
        return 0;
    info->has_dynamic = 1;
    return 1;
}

static int symbol_name_matches(const NtrkrnlModule *module, const Elf64Symbol *symbol, const char *name) {
    if (module == 0 || symbol == 0 || name == 0 || symbol->name >= module->strsz) return 0;
    const char *stored = (const char *)(uintptr_t)(module->dynstr + symbol->name);
    uint64_t remaining = module->strsz - symbol->name;
    uint64_t i = 0;
    while (i < remaining && name[i] != '\0') {
        if (stored[i] != name[i]) return 0;
        i++;
    }
    return i < remaining && stored[i] == '\0' && name[i] == '\0';
}

static int resolve_defined_symbol(const NtrkrnlModule *module, uint64_t index, uint64_t *value_out, int allow_weak) {
    if (module == 0 || value_out == 0 || index >= module->symcount) return 0;
    const Elf64Symbol *symbol = (const Elf64Symbol *)(uintptr_t)(module->dynsym + index * module->syment);
    if (symbol->section == ELF_SHN_UNDEF) {
        *value_out = 0;
        return allow_weak && (symbol->info >> 4) == ELF_STB_WEAK;
    }
    if (symbol->section == ELF_SHN_ABS) {
        *value_out = symbol->value;
        return 1;
    }
    if (symbol->value > UINT64_MAX - module->load_bias) return 0;
    *value_out = module->load_bias + symbol->value;
    return module_contains(module, *value_out, symbol->size == 0 ? 1u : symbol->size);
}

static int signed_add(uint64_t base, int64_t addend, uint64_t *result) {
    if (result == 0 || base > INT64_MAX) return 0;
    const int64_t value = (int64_t)base + addend;
    if (value < 0) return 0;
    *result = (uint64_t)value;
    return 1;
}

static int apply_relocation_table(NtrkrnlModule *module, const DynamicInfo *info, uint64_t table, uint64_t size) {
    if (size == 0) return 1;
    if (size % sizeof(Elf64Rela) != 0 || size / sizeof(Elf64Rela) > MAX_RELOCATIONS ||
        !module_contains(module, table, size))
        return 0;
    const Elf64Rela *relocations = (const Elf64Rela *)(uintptr_t)table;
    for (uint64_t i = 0; i < size / sizeof(Elf64Rela); i++) {
        const Elf64Rela relocation = relocations[i];
        const uint32_t type = (uint32_t)relocation.info;
        const uint64_t symbol_index = relocation.info >> 32;
        if (type == ELF_R_X86_64_NONE) continue;
        const uint64_t target = module->load_bias + relocation.offset;
        uint64_t symbol_value = 0;
        if (type != ELF_R_X86_64_RELATIVE &&
            !resolve_defined_symbol(module, symbol_index, &symbol_value, 1))
            return 0;
        if (type == ELF_R_X86_64_RELATIVE) {
            uint64_t value = 0;
            if (!signed_add(module->load_bias, relocation.addend, &value) || !module_contains(module, target, sizeof(value))) return 0;
            *(uint64_t *)(uintptr_t)target = value;
        } else if (type == ELF_R_X86_64_64 || type == ELF_R_X86_64_GLOB_DAT || type == ELF_R_X86_64_JUMP_SLOT) {
            uint64_t value = 0;
            if (!signed_add(symbol_value, relocation.addend, &value) || !module_contains(module, target, sizeof(value))) return 0;
            *(uint64_t *)(uintptr_t)target = value;
        } else if (type == ELF_R_X86_64_PC32) {
            if (!module_contains(module, target, sizeof(uint32_t))) return 0;
            const int64_t value = (int64_t)symbol_value + relocation.addend - (int64_t)target;
            if (value < INT32_MIN || value > INT32_MAX) return 0;
            *(uint32_t *)(uintptr_t)target = (uint32_t)(int32_t)value;
        } else if (type == ELF_R_X86_64_32) {
            uint64_t value = 0;
            if (!signed_add(symbol_value, relocation.addend, &value) || value > UINT32_MAX ||
                !module_contains(module, target, sizeof(uint32_t)))
                return 0;
            *(uint32_t *)(uintptr_t)target = (uint32_t)value;
        } else if (type == ELF_R_X86_64_32S) {
            if (symbol_value > INT64_MAX) return 0;
            const int64_t value = (int64_t)symbol_value + relocation.addend;
            if (value < INT32_MIN || value > INT32_MAX || !module_contains(module, target, sizeof(uint32_t))) return 0;
            *(uint32_t *)(uintptr_t)target = (uint32_t)(int32_t)value;
        } else {
            return 0;
        }
    }
    (void)info;
    return 1;
}

static int load_dynamic_metadata(NtrkrnlModule *module, const Elf64Header *header, const Elf64ProgramHeader *programs) {
    const Elf64ProgramHeader *dynamic = 0;
    for (uint32_t i = 0; i < header->program_count; i++) {
        if (programs[i].type == ELF_PT_DYNAMIC) {
            if (dynamic != 0) return 0;
            dynamic = &programs[i];
        }
    }
    if (dynamic == 0 || dynamic->virtual_address > UINT64_MAX - module->load_bias) return 0;
    DynamicInfo info;
    if (!read_dynamic_info(module, module->load_bias + dynamic->virtual_address, dynamic->memory_size, &info)) return 0;
    module->dynsym = info.symtab;
    module->dynstr = info.strtab;
    module->strsz = info.strsz;
    module->symcount = info.symcount;
    module->syment = info.syment;
    if (!apply_relocation_table(module, &info, info.rela, info.relasz)) return 0;
    if (info.jmprel != info.rela && !apply_relocation_table(module, &info, info.jmprel, info.pltrelsz)) return 0;
    return 1;
}

NtrkrnlLoadStatus ntrkrnl_module_load(uint32_t multiboot_info, NtrkrnlModule *module) {
    const uint8_t *image = 0;
    uint32_t image_size = 0;
    uint32_t source_start = 0;
    uint32_t info_size = 0;
    if (module == 0) return NTRKRNL_LOAD_BAD_BOOT_INFO;
    clear_bytes(module, sizeof(*module));
    if (!multiboot_info_size(multiboot_info, &info_size)) return NTRKRNL_LOAD_BAD_BOOT_INFO;
    if (!find_ntrkrnl_module(multiboot_info, info_size, &image, &image_size, &source_start)) return NTRKRNL_LOAD_MODULE_MISSING;
    Elf64Header header;
    if (!read_elf_header(image, image_size, &header)) return NTRKRNL_LOAD_BAD_ELF;

    Elf64ProgramHeader programs[128];
    if (header.program_count > sizeof(programs) / sizeof(programs[0])) return NTRKRNL_LOAD_BAD_ELF;
    uint64_t min_vaddr = UINT64_MAX;
    uint64_t max_vaddr = 0;
    for (uint32_t i = 0; i < header.program_count; i++) {
        if (!read_program_header(image, image_size, &header, i, &programs[i])) return NTRKRNL_LOAD_BAD_ELF;
        const Elf64ProgramHeader *program = &programs[i];
        if (program->type != ELF_PT_LOAD || program->memory_size == 0) continue;
        uint64_t segment_end = 0;
        if (program->file_size > program->memory_size || program->offset > image_size ||
            program->file_size > image_size - program->offset ||
            !range_end(program->virtual_address, program->memory_size, &segment_end) ||
            segment_end > MODULE_ADDRESS_LIMIT ||
            (program->alignment > 1u && ((program->alignment & (program->alignment - 1u)) != 0 ||
                                         (program->virtual_address - program->offset) % program->alignment != 0)) ||
            module->range_count >= NTRKRNL_MODULE_MAX_SEGMENTS)
            return NTRKRNL_LOAD_BAD_ELF;
        if (program->virtual_address < min_vaddr) min_vaddr = program->virtual_address;
        if (segment_end > max_vaddr) max_vaddr = segment_end;
        for (uint32_t j = 0; j < module->range_count; j++)
            if (ranges_overlap(program->virtual_address, segment_end, module->ranges[j].start, module->ranges[j].end))
                return NTRKRNL_LOAD_BAD_ELF;
        module->ranges[module->range_count].start = program->virtual_address;
        module->ranges[module->range_count].end = segment_end;
        module->range_count++;
    }
    if (module->range_count == 0 || min_vaddr == UINT64_MAX || (min_vaddr & ~0xFFFu) != MODULE_LOAD_BASE ||
        max_vaddr - min_vaddr > MAX_MODULE_SPAN ||
        max_vaddr <= min_vaddr || max_vaddr > MODULE_ADDRESS_LIMIT)
        return NTRKRNL_LOAD_BAD_ELF;
    module->min_vaddr = min_vaddr;
    module->max_vaddr = max_vaddr;
    module->load_bias = 0;

    for (uint32_t i = 0; i < module->range_count; i++) {
        const uint64_t start = module->ranges[i].start;
        const uint64_t end = module->ranges[i].end;
        if (ranges_overlap(start, end, source_start, (uint64_t)source_start + image_size) ||
            !memory_range_available(multiboot_info, start, end - start))
            return NTRKRNL_LOAD_MEMORY_UNAVAILABLE;
    }
    for (uint32_t i = 0; i < header.program_count; i++) {
        const Elf64ProgramHeader *program = &programs[i];
        if (program->type != ELF_PT_LOAD || program->memory_size == 0) continue;
        uint8_t *destination = (uint8_t *)(uintptr_t)program->virtual_address;
        copy_bytes(destination, image + program->offset, program->file_size);
        clear_bytes(destination + program->file_size, program->memory_size - program->file_size);
    }
    if (!load_dynamic_metadata(module, &header, programs)) return NTRKRNL_LOAD_BAD_DYNAMIC;
    return NTRKRNL_LOAD_OK;
}

void *ntrkrnl_module_symbol(const NtrkrnlModule *module, const char *name) {
    if (module == 0 || name == 0 || module->dynsym == 0 || module->dynstr == 0) return 0;
    for (uint64_t i = 0; i < module->symcount; i++) {
        const Elf64Symbol *symbol = (const Elf64Symbol *)(uintptr_t)(module->dynsym + i * module->syment);
        const uint8_t binding = symbol->info >> 4;
        const uint8_t visibility = symbol->other & 3u;
        if ((symbol->section == ELF_SHN_UNDEF) || (binding != ELF_STB_GLOBAL && binding != ELF_STB_WEAK) ||
            (visibility != ELF_STV_DEFAULT && visibility != ELF_STV_PROTECTED) ||
            !symbol_name_matches(module, symbol, name))
            continue;
        uint64_t value = 0;
        if (!resolve_defined_symbol(module, i, &value, 0)) return 0;
        return (void *)(uintptr_t)value;
    }
    return 0;
}

const char *ntrkrnl_load_status_string(NtrkrnlLoadStatus status) {
    switch (status) {
    case NTRKRNL_LOAD_OK:
        return "ok";
    case NTRKRNL_LOAD_BAD_BOOT_INFO:
        return "invalid Multiboot2 memory information";
    case NTRKRNL_LOAD_MODULE_MISSING:
        return "NTRKRNL module missing";
    case NTRKRNL_LOAD_BAD_ELF:
        return "invalid x86-64 ET_DYN module";
    case NTRKRNL_LOAD_MEMORY_UNAVAILABLE:
        return "module load range is not available RAM";
    case NTRKRNL_LOAD_BAD_DYNAMIC:
        return "invalid dynamic table or relocation";
    default:
        return "unknown loader status";
    }
}
