.section .text

.global switchContext
.type switchContext, @function
switchContext:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    movq %rsp, (%rdi)
    movq %rsi, %rsp

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
.size switchContext, . - switchContext

.global kernelThreadTrampoline
.type kernelThreadTrampoline, @function
kernelThreadTrampoline:
    call finishContextSwitchAsm
    sti
    movq %r13, %rdi
    call *%r12
    movq %rax, %rdi
    call kernelThreadReturn
.Lhang:
    cli
    hlt
    jmp .Lhang
.size kernelThreadTrampoline, . - kernelThreadTrampoline
