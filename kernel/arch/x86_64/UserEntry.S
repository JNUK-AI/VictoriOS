.section .text

.global enterUserspace
.type enterUserspace, @function
enterUserspace:
    cli
    /* Save IA32_GS_BASE before clearing %gs zeroes the MSR on x86_64. */
    movq %rdx, %r10
    movl $0xC0000101, %ecx
    rdmsr
    movl %eax, %r8d
    movl %edx, %r9d

    movw $0x1B, %ax
    movw %ax, %ds
    movw %ax, %es
    xorw %ax, %ax
    movw %ax, %fs
    movw %ax, %gs

    /* Restore IA32_GS_BASE (kernel GS) so swapgs before iretq preserves it in IA32_KERNEL_GS_BASE. */
    movl $0xC0000101, %ecx
    movl %r8d, %eax
    movl %r9d, %edx
    wrmsr

    /* Write IA32_FS_BASE after clearing %fs so Ring-3 TLS base survives entry. */
    movl $0xC0000100, %ecx
    movl %r10d, %eax
    shrq $32, %r10
    movl %r10d, %edx
    wrmsr

    /* Hardware Ring-3 iretq frame: SS, RSP, RFLAGS, CS, RIP */
    pushq $0x1B
    pushq %rsi
    pushq $0x202
    pushq $0x23
    pushq %rdi

    xorq %rax, %rax
    xorq %rbx, %rbx
    xorq %rcx, %rcx
    xorq %rdx, %rdx
    xorq %rsi, %rsi
    xorq %rdi, %rdi
    xorq %rbp, %rbp
    xorq %r8, %r8
    xorq %r9, %r9
    xorq %r10, %r10
    xorq %r11, %r11
    xorq %r12, %r12
    xorq %r13, %r13
    xorq %r14, %r14
    xorq %r15, %r15

    swapgs
    iretq
.size enterUserspace, . - enterUserspace
