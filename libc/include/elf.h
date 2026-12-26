#ifndef _VICTORIOS_ELF_H
#define _VICTORIOS_ELF_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief 64-bit `ELF` virtual memory address type.
typedef uint64_t Elf64_Addr;
/// @brief 64-bit `ELF` file offset type.
typedef uint64_t Elf64_Off;
/// @brief 16-bit unsigned `ELF` field type.
typedef uint16_t Elf64_Half;
/// @brief 32-bit unsigned `ELF` field type.
typedef uint32_t Elf64_Word;
/// @brief 32-bit signed `ELF` field type.
typedef int32_t Elf64_Sword;
/// @brief 64-bit unsigned `ELF` field type.
typedef uint64_t Elf64_Xword;
/// @brief 64-bit signed `ELF` field type.
typedef int64_t Elf64_Sxword;

/// @brief Byte count of the `e_ident` identification array.
#define EI_NIDENT 16
/// @brief `ELF` magic byte 0.
#define ELFMAG0 0x7fU
/// @brief `ELF` magic byte 1.
#define ELFMAG1 'E'
/// @brief `ELF` magic byte 2.
#define ELFMAG2 'L'
/// @brief `ELF` magic byte 3.
#define ELFMAG3 'F'
/// @brief `ELF` class identifier for 64-bit objects.
#define ELFCLASS64 2U
/// @brief `ELF` data encoding for little-endian objects.
#define ELFDATA2LSB 1U
/// @brief Object type for fixed-address executables.
#define ET_EXEC 2U
/// @brief Object type for shared objects and `PIE` binaries.
#define ET_DYN 3U
/// @brief Machine architecture identifier for `x86_64`.
#define EM_X86_64 62U

/// @brief Program header type: unused entry.
#define PT_NULL 0U
/// @brief Program header type: loadable segment.
#define PT_LOAD 1U
/// @brief Program header type: dynamic linking metadata.
#define PT_DYNAMIC 2U
/// @brief Program header type: interpreter pathname.
#define PT_INTERP 3U
/// @brief Program header type: auxiliary note information.
#define PT_NOTE 4U
/// @brief Program header type: reserved segment type.
#define PT_SHLIB 5U
/// @brief Program header type: program header table descriptor.
#define PT_PHDR 6U
/// @brief Program header type: thread-local storage template.
#define PT_TLS 7U
/// @brief Program header type: `GNU` unwind frame index table.
#define PT_GNU_EH_FRAME 0x6474e550U
/// @brief Program header type: stack executability control.
#define PT_GNU_STACK 0x6474e551U
/// @brief Program header type: read-only after relocation region.
#define PT_GNU_RELRO 0x6474e552U

/// @brief Segment permission flag: executable.
#define PF_X 0x1U
/// @brief Segment permission flag: writable.
#define PF_W 0x2U
/// @brief Segment permission flag: readable.
#define PF_R 0x4U

/// @brief Relocation type: no relocation.
#define R_X86_64_NONE 0U
/// @brief Relocation type: direct 64-bit address.
#define R_X86_64_64 1U
/// @brief Relocation type: global offset table slot.
#define R_X86_64_GLOB_DAT 6U
/// @brief Relocation type: procedure linkage slot.
#define R_X86_64_JUMP_SLOT 7U
/// @brief Relocation type: load-bias relative address.
#define R_X86_64_RELATIVE 8U

/// @brief 64-bit `ELF` file header.
/// @satisfies VICTORIOS-CXXABI-003-03
typedef struct {
    /// @brief Identification magic, class, encoding, and padding bytes.
    unsigned char e_ident[EI_NIDENT];
    /// @brief Object file type (`ET_EXEC`, `ET_DYN`).
    Elf64_Half e_type;
    /// @brief Target machine architecture (`EM_X86_64`).
    Elf64_Half e_machine;
    /// @brief Object file format version.
    Elf64_Word e_version;
    /// @brief Entry point virtual address.
    Elf64_Addr e_entry;
    /// @brief File offset of the program header table.
    Elf64_Off e_phoff;
    /// @brief File offset of the section header table.
    Elf64_Off e_shoff;
    /// @brief Processor-specific header flags.
    Elf64_Word e_flags;
    /// @brief Byte size of this file header.
    Elf64_Half e_ehsize;
    /// @brief Byte size of one program header entry.
    Elf64_Half e_phentsize;
    /// @brief Number of program header entries.
    Elf64_Half e_phnum;
    /// @brief Byte size of one section header entry.
    Elf64_Half e_shentsize;
    /// @brief Number of section header entries.
    Elf64_Half e_shnum;
    /// @brief Section header string table index.
    Elf64_Half e_shstrndx;
} Elf64_Ehdr;

/// @brief 64-bit `ELF` program header entry.
/// @satisfies VICTORIOS-CXXABI-003-03
typedef struct {
    /// @brief Segment type (`PT_*`).
    Elf64_Word p_type;
    /// @brief Segment permission flags (`PF_*`).
    Elf64_Word p_flags;
    /// @brief Segment file byte offset.
    Elf64_Off p_offset;
    /// @brief Segment link-time virtual address.
    Elf64_Addr p_vaddr;
    /// @brief Segment physical address.
    Elf64_Addr p_paddr;
    /// @brief Segment byte count in file.
    Elf64_Xword p_filesz;
    /// @brief Segment byte count in memory.
    Elf64_Xword p_memsz;
    /// @brief Required segment alignment in bytes.
    Elf64_Xword p_align;
} Elf64_Phdr;

/// @brief 64-bit `ELF` section header entry.
/// @satisfies VICTORIOS-CXXABI-003-03
typedef struct {
    /// @brief Byte offset of section name in string table.
    Elf64_Word sh_name;
    /// @brief Section type identifier.
    Elf64_Word sh_type;
    /// @brief Section attribute flags.
    Elf64_Xword sh_flags;
    /// @brief Virtual address of section in memory.
    Elf64_Addr sh_addr;
    /// @brief File byte offset of section contents.
    Elf64_Off sh_offset;
    /// @brief Byte size of section.
    Elf64_Xword sh_size;
    /// @brief Associated section index link.
    Elf64_Word sh_link;
    /// @brief Extra section metadata word.
    Elf64_Word sh_info;
    /// @brief Required section alignment in bytes.
    Elf64_Xword sh_addralign;
    /// @brief Fixed entry size for table sections.
    Elf64_Xword sh_entsize;
} Elf64_Shdr;

/// @brief 64-bit `ELF` symbol table entry.
/// @satisfies VICTORIOS-CXXABI-003-03
typedef struct {
    /// @brief Byte offset of symbol name in string table.
    Elf64_Word st_name;
    /// @brief Packed symbol binding and type byte.
    unsigned char st_info;
    /// @brief Symbol visibility byte.
    unsigned char st_other;
    /// @brief Owning section index.
    Elf64_Half st_shndx;
    /// @brief Symbol address or relative offset.
    Elf64_Addr st_value;
    /// @brief Symbol byte size.
    Elf64_Xword st_size;
} Elf64_Sym;

/// @brief 64-bit `ELF` relocation entry with explicit addend.
/// @satisfies VICTORIOS-CXXABI-003-03
typedef struct {
    /// @brief Target offset or virtual address.
    Elf64_Addr r_offset;
    /// @brief Packed symbol index and relocation type.
    Elf64_Xword r_info;
    /// @brief Explicit signed addend value.
    Elf64_Sxword r_addend;
} Elf64_Rela;

/// @brief Value or virtual address payload inside an `ELF64` dynamic entry.
/// @satisfies VICTORIOS-CXXABI-003-03
typedef union {
    /// @brief Scalar unsigned value.
    Elf64_Xword d_val;
    /// @brief Virtual address pointer value.
    Elf64_Addr d_ptr;
} Elf64_DynVal;

/// @brief 64-bit `ELF` dynamic linking table entry.
/// @satisfies VICTORIOS-CXXABI-003-03
typedef struct {
    /// @brief Dynamic entry tag (`DT_*`).
    Elf64_Sxword d_tag;
    /// @brief Dynamic entry integer value or pointer payload.
    Elf64_DynVal d_un;
} Elf64_Dyn;

#ifdef __cplusplus
}
#endif

#endif
