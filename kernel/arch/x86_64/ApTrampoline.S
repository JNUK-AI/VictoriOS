.section .rodata
.align 16

.global apTrampolineStart
.global apTrampolineEnd

/*
 * Application Processor (AP) bootstrap trampoline.
 * Copied by the BSP to physical address 0x8000 (SIPI vector 0x08).
 *
 * Mailbox layout at physical address 0x8F00:
 *   0x8F00 (uint64_t): PML4 physical base address (lower 32 bits loaded in protected mode)
 *   0x8F08 (uint64_t): Initial 64-bit kernel stack top
 *   0x8F10 (uint64_t): C++ entry point address (apKernelEntry)
 *   0x8F18 (uint64_t): Logical CPU identifier passed in RDI
 */

.set AP_TRAMP_BASE,    0x8000
.set AP_MAILBOX_BASE,  0x8F00

apTrampolineStart:
.code16
    cli
    cld
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss

    lgdtl (AP_TRAMP_BASE + (apGdtDesc - apTrampolineStart))

    movl %cr0, %eax
    orl $0x00000001, %eax /* CR0.PE */
    movl %eax, %cr0

    ljmpl $0x08, $(AP_TRAMP_BASE + (apPmEntry - apTrampolineStart))

.code32
apPmEntry:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw %ax, %fs
    movw %ax, %gs

    /* Enable PAE (CR4 bit 5). */
    movl %cr4, %eax
    orl $(1 << 5), %eax
    movl %eax, %cr4

    /* Load kernel PML4 physical address from mailbox[0]. */
    movl AP_MAILBOX_BASE, %eax
    movl %eax, %cr3

    /* Enable Long Mode (EFER.LME bit 8) and No-Execute (EFER.NXE bit 11). */
    movl $0xC0000080, %ecx
    rdmsr
    orl $((1 << 8) | (1 << 11)), %eax
    wrmsr

    /* Enable Paging (CR0.PG bit 31), Write-Protect (CR0.WP bit 16), PE (bit 0). */
    movl %cr0, %eax
    orl $((1 << 31) | (1 << 16) | 1), %eax
    movl %eax, %cr0

    ljmpl $0x18, $(AP_TRAMP_BASE + (apLmEntry - apTrampolineStart))

.code64
apLmEntry:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    xorw %ax, %ax
    movw %ax, %fs
    movw %ax, %gs

    movl $AP_MAILBOX_BASE, %ebx
    movq 8(%rbx), %rsp
    andq $-16, %rsp
    movq 24(%rbx), %rdi
    movq 16(%rbx), %rax
    call *%rax

.LapHalt:
    cli
    hlt
    jmp .LapHalt

.align 16
apGdt:
    .quad 0x0000000000000000 /* 0x00: Null */
    .quad 0x00CF9B000000FFFF /* 0x08: 32-bit flat code (Accessed pre-set for W^X) */
    .quad 0x00CF93000000FFFF /* 0x10: 32/64-bit flat data (Accessed pre-set for W^X) */
    .quad 0x00AF9B000000FFFF /* 0x18: 64-bit code (Accessed pre-set for W^X) */
apGdtEnd:

apGdtDesc:
    .word (apGdtEnd - apGdt - 1)
    .long (AP_TRAMP_BASE + (apGdt - apTrampolineStart))

apTrampolineEnd:
