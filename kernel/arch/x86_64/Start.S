.section .text._start, "ax", @progbits
.global _start
.type _start, @function

_start:
    cli
    cld
    lea kernel_stack_top(%rip), %rsp
    andq $-16, %rsp
    /* System V ABI: RDI holds const victorios::boot::BootInfo* */
    call kernelMain

.Lhalt:
    cli
    hlt
    jmp .Lhalt

.size _start, . - _start

.section .bss
.align 16
kernel_stack_bottom:
    .skip 65536
kernel_stack_top:
