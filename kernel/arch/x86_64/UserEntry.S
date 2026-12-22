.section .text

.global enterUserspace
.type enterUserspace, @function
enterUserspace:
    cli
    movw $0x1B, %ax
    movw %ax, %ds
    movw %ax, %es
    xorw %ax, %ax
    movw %ax, %fs
    movw %ax, %gs

    /* Write IA32_FS_BASE after clearing %fs so Ring-3 TLS base survives entry. */
    movl $0xC0000100, %ecx
    movl %edx, %eax
    shrq $32, %rdx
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

    iretq
.size enterUserspace, . - enterUserspace
