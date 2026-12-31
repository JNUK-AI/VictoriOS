.section .text

.global loadGdtAndTss
.type loadGdtAndTss, @function
loadGdtAndTss:
    lgdt (%rdi)
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    xorw %ax, %ax
    movw %ax, %fs
    movw %ax, %gs
    pushq $0x08
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    ltr %si
    ret
.size loadGdtAndTss, . - loadGdtAndTss

.global loadIdt
.type loadIdt, @function
loadIdt:
    lidt (%rdi)
    ret
.size loadIdt, . - loadIdt

.macro ISR_NOERR vec
.align 16
isr_stub_\vec:
    pushq $0
    pushq $\vec
    jmp isrCommon
.endm

.macro ISR_ERR vec
.align 16
isr_stub_\vec:
    pushq $\vec
    jmp isrCommon
.endm

isrCommon:
    testb $3, 24(%rsp)
    jz .Lring0_check_gs
    swapgs
    jmp 1f
.Lring0_check_gs:
    pushq %rax
    pushq %rcx
    pushq %rdx
    movl $0xC0000101, %ecx
    rdmsr
    testl %edx, %edx
    js .Lring0_gs_ok
    swapgs
    btsq $63, 24(%rsp)
.Lring0_gs_ok:
    popq %rdx
    popq %rcx
    popq %rax
1:
    cld
    cmpb $0, g_smapEnabled(%rip)
    je 2f
    clac
2:
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %rbp
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    movq %rsp, %rdi
    call interruptDispatch

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    cli
    testb $3, 24(%rsp)
    jz .Lring0_exit_gs
    cmpb $0, g_cpuHasMdClear(%rip)
    jz .Lirq_skip_verw
    verw kIrqVerwDataSel(%rip)
.Lirq_skip_verw:
    swapgs
    jmp 3f
.Lring0_exit_gs:
    btcq $63, 0(%rsp)
    jnc 3f
    swapgs
3:
    addq $16, %rsp
    iretq

.global sigReturnIretq
.type sigReturnIretq, @function
sigReturnIretq:
    cli
    movq %rdi, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    addq $16, %rsp
    cmpb $0, g_cpuHasMdClear(%rip)
    jz .Lsig_skip_verw
    verw kIrqVerwDataSel(%rip)
.Lsig_skip_verw:
    swapgs
    iretq
.size sigReturnIretq, . - sigReturnIretq

.section .rodata
.align 2
kIrqVerwDataSel:
    .word 0x10

.section .text
.altmacro
.macro GEN_STUB n
    .if \n == 8 || \n == 10 || \n == 11 || \n == 12 || \n == 13 || \n == 14 || \n == 17 || \n == 21 || \n == 29 || \n == 30
        ISR_ERR \n
    .else
        ISR_NOERR \n
    .endif
.endm

.set i, 0
.rept 256
    GEN_STUB %i
    .set i, i + 1
.endr

.section .rodata
.align 8
.global isrStubTable
isrStubTable:
.macro EMIT_STUB_PTR n
    .quad isr_stub_\n
.endm

.set j, 0
.rept 256
    EMIT_STUB_PTR %j
    .set j, j + 1
.endr
