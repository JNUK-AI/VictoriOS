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
    popq %rcx
    popq %r11
    popq %rsp
    swapgs
    sysretq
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
    popq %rcx
    popq %r11
    popq %rsp
    swapgs
    sysretq
.size forkReturnSysret, . - forkReturnSysret
