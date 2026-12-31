.section .rodata
.align 2
kVerwDataSel:
    .word 0x10

.section .text

.global syscallEntry
.type syscallEntry, @function
syscallEntry:
    swapgs
    movq %rsp, %gs:8
    movq %gs:0, %rsp

    pushq %gs:8
    pushq %r11
    pushq %rcx
    pushq %rax
    pushq %r9
    pushq %r8
    pushq %r10
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    movq %rsp, %rdi
    call syscallDispatch

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %r10
    popq %r8
    popq %r9
    addq $8, %rsp

    cli
    movq 0(%rsp), %rcx
    movq %rcx, %r11
    shrq $47, %r11
    testq %r11, %r11
    jnz .Lsyscall_iret_return
    movq 8(%rsp), %r11
    andq $0x00200CD5, %r11
    orq $0x00000202, %r11
    popq %rcx
    addq $8, %rsp
    popq %rsp
    cmpb $0, g_cpuHasMdClear(%rip)
    jz .Lsys_skip_verw1
    verw kVerwDataSel(%rip)
.Lsys_skip_verw1:
    swapgs
    sysretq

.Lsyscall_iret_return:
    /* Build a canonical 5-qword Ring-3 iretq frame (SS, RSP, RFLAGS, CS, RIP=0). */
    movq 16(%rsp), %r10
    movq %r10, %r11
    shrq $47, %r11
    jz 1f
    xorq %r10, %r10
1:
    movq 8(%rsp), %r11
    andq $0x00200CD5, %r11
    orq $0x00000202, %r11
    addq $24, %rsp
    pushq $0x1B
    pushq %r10
    pushq %r11
    pushq $0x23
    pushq $0
    cmpb $0, g_cpuHasMdClear(%rip)
    jz .Lsys_skip_verw2
    verw kVerwDataSel(%rip)
.Lsys_skip_verw2:
    swapgs
    iretq
.size syscallEntry, . - syscallEntry

.global forkReturnSysret
.type forkReturnSysret, @function
forkReturnSysret:
    cli
    movq %rdi, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %r10
    popq %r8
    popq %r9
    addq $8, %rsp
    xorq %rax, %rax
    movq 0(%rsp), %rcx
    movq %rcx, %r11
    shrq $47, %r11
    testq %r11, %r11
    jnz .Lfork_iret_return
    movq 8(%rsp), %r11
    andq $0x00200CD5, %r11
    orq $0x00000202, %r11
    popq %rcx
    addq $8, %rsp
    popq %rsp
    cmpb $0, g_cpuHasMdClear(%rip)
    jz .Lfork_skip_verw1
    verw kVerwDataSel(%rip)
.Lfork_skip_verw1:
    swapgs
    sysretq

.Lfork_iret_return:
    movq 16(%rsp), %r10
    movq %r10, %r11
    shrq $47, %r11
    jz 1f
    xorq %r10, %r10
1:
    movq 8(%rsp), %r11
    andq $0x00200CD5, %r11
    orq $0x00000202, %r11
    addq $24, %rsp
    pushq $0x1B
    pushq %r10
    pushq %r11
    pushq $0x23
    pushq $0
    cmpb $0, g_cpuHasMdClear(%rip)
    jz .Lfork_skip_verw2
    verw kVerwDataSel(%rip)
.Lfork_skip_verw2:
    swapgs
    iretq
.size forkReturnSysret, . - forkReturnSysret

.global userCopyBytesAsm
.global userCopyFaultBegin
.global userCopyFaultEnd
.global userCopyFaultLanding
.type userCopyBytesAsm, @function
userCopyBytesAsm:
    /* rdi=dst, rsi=src, rdx=len, rcx=useSmap */
    movq %rcx, %r8
    cld
    testq %r8, %r8
    jz 1f
    stac
1:
userCopyFaultBegin:
    movq %rdx, %rcx
    shrq $3, %rcx
    rep movsq
    movq %rdx, %rcx
    andq $7, %rcx
    rep movsb
userCopyFaultEnd:
    testq %r8, %r8
    jz 2f
    clac
2:
    movl $1, %eax
    ret
userCopyFaultLanding:
    testq %r8, %r8
    jz 3f
    clac
3:
    xorl %eax, %eax
    ret
.size userCopyBytesAsm, . - userCopyBytesAsm

.global userLoadU32Asm
.global userLoad32FaultBegin
.global userLoad32FaultEnd
.global userLoad32FaultLanding
.type userLoadU32Asm, @function
userLoadU32Asm:
    /* rdi=userPtr, rsi=outVal, rdx=useSmap */
    testq %rdx, %rdx
    jz 1f
    stac
1:
userLoad32FaultBegin:
    movl (%rdi), %eax
userLoad32FaultEnd:
    testq %rdx, %rdx
    jz 2f
    clac
2:
    movl %eax, (%rsi)
    movl $1, %eax
    ret
userLoad32FaultLanding:
    testq %rdx, %rdx
    jz 3f
    clac
3:
    xorl %eax, %eax
    ret
.size userLoadU32Asm, . - userLoadU32Asm
