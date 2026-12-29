#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief x86_64 architecture descriptor tables and interrupt frame definitions.
namespace victorios::arch::x86_64 {

/// @brief Null Global Descriptor Table (GDT) selector.
inline constexpr uint16_t kSelectorNull = 0x00U;

/// @brief Kernel 64-bit code segment selector (Ring 0).
inline constexpr uint16_t kSelectorKernelCode = 0x08U;

/// @brief Kernel 64-bit data segment selector (Ring 0).
inline constexpr uint16_t kSelectorKernelData = 0x10U;

/// @brief User 64-bit data segment selector (Ring 3, ordered for future sysret).
inline constexpr uint16_t kSelectorUserData = 0x18U;

/// @brief User 64-bit code segment selector (Ring 3, ordered for future sysret).
inline constexpr uint16_t kSelectorUserCode = 0x20U;

/// @brief 64-bit Task State Segment (TSS) selector.
inline constexpr uint16_t kSelectorTss = 0x28U;

/// @brief Number of 64-bit qword slots inside GdtTable.
inline constexpr size_t kGdtSlotCount = 7U;

/// @brief Total number of vectors inside the Interrupt Descriptor Table (IDT).
inline constexpr size_t kIdtEntryCount = 256U;

/// @brief IDT gate attribute byte for a 64-bit Ring-0 interrupt gate that disables interrupts.
inline constexpr uint8_t kIdtAttrInterruptGate = 0x8EU;

/// @brief IDT gate attribute byte for a 64-bit Ring-3 callable interrupt gate (`DPL = 3`).
inline constexpr uint8_t kIdtAttrUserInterruptGate = 0xEEU;

/// @brief IDT gate attribute byte for a 64-bit Ring-0 trap gate.
inline constexpr uint8_t kIdtAttrTrapGate = 0x8FU;

/// @brief Exception vector for the debug trap (`#DB`, Interrupt Stack Table 4).
inline constexpr uint8_t kVectorDebug = 1U;

/// @brief Exception vector for a Non-Maskable Interrupt (`#NMI`, Interrupt Stack Table 2).
inline constexpr uint8_t kVectorNmi = 2U;

/// @brief Exception vector for the int3 breakpoint trap (`#BP`).
inline constexpr uint8_t kVectorBreakpoint = 3U;

/// @brief Exception vector for a double fault (`#DF`).
inline constexpr uint8_t kVectorDoubleFault = 8U;

/// @brief Exception vector for a page fault (`#PF`).
inline constexpr uint8_t kVectorPageFault = 14U;

/// @brief Exception vector for a Machine Check exception (`#MC`, Interrupt Stack Table 3).
inline constexpr uint8_t kVectorMachineCheck = 18U;

/// @brief Hardware interrupt vector assigned to the Local Advanced Programmable Interrupt Controller (APIC) timer.
inline constexpr uint8_t kVectorTimer = 32U;

/// @brief Base IDT interrupt vector assigned to Input/Output APIC (`IOAPIC`) hardware lines.
inline constexpr uint8_t kVectorIrqBase = 48U;

/// @brief Maximum count of IOAPIC Global System Interrupt (`GSI`) lines routed to userspace.
inline constexpr uint8_t kMaxIoApicIrqs = 64U;

/// @brief Inter-processor interrupt (`IPI`) vector requesting a scheduler check on a target core.
inline constexpr uint8_t kVectorIpiReschedule = 240U;

static_assert(static_cast<uint32_t>(kVectorIrqBase) + static_cast<uint32_t>(kMaxIoApicIrqs) <= kVectorIpiReschedule,
    "IOAPIC IRQ vectors must not overlap IPI vectors");

/// @brief Inter-processor interrupt (`IPI`) vector triggering a Translation Lookaside Buffer (`TLB`) flush.
inline constexpr uint8_t kVectorIpiTlbShootdown = 241U;

/// @brief Inter-processor interrupt (`IPI`) vector halting a target core.
inline constexpr uint8_t kVectorIpiHalt = 242U;

/// @brief Hardware interrupt vector assigned to Local APIC spurious interrupts.
inline constexpr uint8_t kVectorSpurious = 255U;

/// @brief 64-bit Task State Segment (TSS) layout matching the x86_64 hardware ABI.
/// @satisfies VICTORIOS-SMP-003
struct [[gnu::packed]] Tss64 {
    /// @brief Reserved field at offset 0.
    uint32_t reserved0;
    /// @brief Privilege level 0 kernel stack pointer.
    uint64_t rsp0;
    /// @brief Privilege level 1 stack pointer (unused).
    uint64_t rsp1;
    /// @brief Privilege level 2 stack pointer (unused).
    uint64_t rsp2;
    /// @brief Reserved field at offset 28.
    uint64_t reserved1;
    /// @brief Interrupt Stack Table (IST) slot 1 used for double-fault isolation.
    uint64_t ist1;
    /// @brief IST slot 2.
    uint64_t ist2;
    /// @brief IST slot 3.
    uint64_t ist3;
    /// @brief IST slot 4.
    uint64_t ist4;
    /// @brief IST slot 5.
    uint64_t ist5;
    /// @brief IST slot 6.
    uint64_t ist6;
    /// @brief IST slot 7.
    uint64_t ist7;
    /// @brief Reserved field at offset 92.
    uint64_t reserved2;
    /// @brief Reserved field at offset 100.
    uint16_t reserved3;
    /// @brief I/O permission bitmap base offset; sizeof(Tss64) disables the bitmap.
    uint16_t iomapBase;
};

static_assert(sizeof(Tss64) == 104U, "Tss64 must be 104 bytes");

/// @brief Descriptor pointer operand passed to the lgdt instruction.
/// @satisfies VICTORIOS-SMP-003
struct [[gnu::packed]] GdtDescriptor {
    /// @brief Byte limit of the GDT minus one.
    uint16_t limit;
    /// @brief Linear base address of the GDT array.
    uint64_t base;
};

static_assert(sizeof(GdtDescriptor) == 10U, "GdtDescriptor must be 10 bytes");

/// @brief Global Descriptor Table (GDT) containing null, kernel, user, and 64-bit TSS entries.
/// @satisfies VICTORIOS-SMP-003
struct GdtTable {
    /// @brief Raw 64-bit GDT segment descriptor slots.
    uint64_t entries[kGdtSlotCount] {};

    /// @brief Populate null, Ring-0/Ring-3 code/data descriptors, and the 16-byte TSS descriptor.
    /// @param tssAddress Linear virtual address of an initialised Tss64 instance.
    constexpr void initialize(uint64_t tssAddress) noexcept
    {
        entries[0] = 0x0000000000000000ULL;
        entries[1] = 0x00AF9A000000FFFFULL; // Kernel CS (0x08)
        entries[2] = 0x00CF92000000FFFFULL; // Kernel DS (0x10)
        entries[3] = 0x00CFF2000000FFFFULL; // User DS (0x18)
        entries[4] = 0x00AFFA000000FFFFULL; // User CS (0x20)

        const uint64_t limit = sizeof(Tss64) - 1U;
        const uint64_t low   = (limit & 0xFFFFULL) | ((tssAddress & 0xFFFFULL) << 16U)
            | (((tssAddress >> 16U) & 0xFFULL) << 32U) | (0x89ULL << 40U) | (((tssAddress >> 24U) & 0xFFULL) << 56U);
        const uint64_t high = (tssAddress >> 32U) & 0xFFFFFFFFULL;

        entries[5] = low;
        entries[6] = high;
    }

    /// @brief Build a GdtDescriptor pointing to this GdtTable.
    /// @return GdtDescriptor ready for lgdt.
    GdtDescriptor descriptor() const noexcept
    {
        return GdtDescriptor {
            .limit = static_cast<uint16_t>(sizeof(entries) - 1U),
            .base  = __builtin_bit_cast(uint64_t, &entries[0]),
        };
    }
};

/// @brief Single 16-byte 64-bit gate descriptor in the Interrupt Descriptor Table (IDT).
/// @satisfies VICTORIOS-SMP-003
struct [[gnu::packed]] IdtEntry {
    /// @brief Lower 16 bits [15:0] of the handler address.
    uint16_t offsetLow { 0U };
    /// @brief Code segment selector executed on interrupt entry.
    uint16_t selector { 0U };
    /// @brief IST index [2:0] and zeroed reserved bits.
    uint8_t ist { 0U };
    /// @brief Gate type, privilege level, and present bit attributes.
    uint8_t attributes { 0U };
    /// @brief Middle 16 bits [31:16] of the handler address.
    uint16_t offsetMid { 0U };
    /// @brief Upper 32 bits [63:32] of the handler address.
    uint32_t offsetHigh { 0U };
    /// @brief Reserved zero field.
    uint32_t reserved { 0U };
};

static_assert(sizeof(IdtEntry) == 16U, "IdtEntry must be 16 bytes");

/// @brief Descriptor pointer operand passed to the lidt instruction.
/// @satisfies VICTORIOS-SMP-003
struct [[gnu::packed]] IdtDescriptor {
    /// @brief Byte limit of the IDT minus one.
    uint16_t limit;
    /// @brief Linear base address of the IdtEntry array.
    uint64_t base;
};

static_assert(sizeof(IdtDescriptor) == 10U, "IdtDescriptor must be 10 bytes");

/// @brief 256-entry x86_64 Interrupt Descriptor Table (IDT).
/// @satisfies VICTORIOS-SMP-003
struct IdtTable {
    /// @brief Array of 256 hardware and software interrupt gate descriptors.
    IdtEntry entries[kIdtEntryCount] {};

    /// @brief Configure a single IDT gate descriptor.
    /// @param vector Interrupt vector index in range 0 to 255.
    /// @param handler Linear virtual address of the assembly interrupt stub.
    /// @param selector Code segment selector (typically kSelectorKernelCode).
    /// @param attributes Gate attribute byte such as kIdtAttrInterruptGate.
    /// @param ist Stack index in range 0 to 7; zero disables IST switching.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates entries[vector] via local reference
    constexpr void setGate(
        uint8_t vector, uint64_t handler, uint16_t selector, uint8_t attributes, uint8_t ist = 0U) noexcept
    {
        IdtEntry& entry  = entries[vector];
        entry.offsetLow  = static_cast<uint16_t>(handler & 0xFFFFULL);
        entry.selector   = selector;
        entry.ist        = static_cast<uint8_t>(ist & 0x7U);
        entry.attributes = attributes;
        entry.offsetMid  = static_cast<uint16_t>((handler >> 16U) & 0xFFFFULL);
        entry.offsetHigh = static_cast<uint32_t>((handler >> 32U) & 0xFFFFFFFFULL);
        entry.reserved   = 0U;
    }

    /// @brief Build an IdtDescriptor pointing to this IdtTable.
    /// @return IdtDescriptor ready for lidt.
    IdtDescriptor descriptor() const noexcept
    {
        return IdtDescriptor {
            .limit = static_cast<uint16_t>(sizeof(entries) - 1U),
            .base  = __builtin_bit_cast(uint64_t, &entries[0]),
        };
    }
};

/// @brief Saved General-Purpose Register (GPR) and hardware interrupt stack frame passed to interruptDispatch.
/// @satisfies VICTORIOS-SMP-003
struct [[gnu::packed]] InterruptFrame {
    /// @brief Saved register R15.
    uint64_t r15;
    /// @brief Saved register R14.
    uint64_t r14;
    /// @brief Saved register R13.
    uint64_t r13;
    /// @brief Saved register R12.
    uint64_t r12;
    /// @brief Saved register R11.
    uint64_t r11;
    /// @brief Saved register R10.
    uint64_t r10;
    /// @brief Saved register R9.
    uint64_t r9;
    /// @brief Saved register R8.
    uint64_t r8;
    /// @brief Saved register RBP.
    uint64_t rbp;
    /// @brief Saved register RDI.
    uint64_t rdi;
    /// @brief Saved register RSI.
    uint64_t rsi;
    /// @brief Saved register RDX.
    uint64_t rdx;
    /// @brief Saved register RCX.
    uint64_t rcx;
    /// @brief Saved register RBX.
    uint64_t rbx;
    /// @brief Saved register RAX.
    uint64_t rax;
    /// @brief Interrupt vector number pushed by the assembly stub.
    uint64_t vector;
    /// @brief Hardware error code, or zero when the CPU pushes no error code.
    uint64_t errorCode;
    /// @brief Instruction pointer pushed by the CPU on interrupt entry.
    uint64_t rip;
    /// @brief Code segment selector pushed by the CPU.
    uint64_t cs;
    /// @brief Processor flags register pushed by the CPU.
    uint64_t rflags;
    /// @brief Stack pointer pushed by the CPU.
    uint64_t rsp;
    /// @brief Stack segment selector pushed by the CPU.
    uint64_t ss;
};

static_assert(sizeof(InterruptFrame) == 176U, "InterruptFrame must be 176 bytes");

} // namespace victorios::arch::x86_64
