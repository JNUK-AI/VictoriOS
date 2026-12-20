.section .rodata
.align 16
.global userSmokeStart
.global userSmokeEnd

userSmokeStart:
    /* 1. GetTid (syscall 3) */
    movq $3, %rax
    syscall
    testq %rax, %rax
    jz .LsmokeFail

    /* 2. WriteDebug (syscall 1) */
    movq $1, %rax
    leaq .LsmokeMsg(%rip), %rdi
    movq $.LsmokeMsgLen, %rsi
    syscall
    cmpq $.LsmokeMsgLen, %rax
    jne .LsmokeFail

    /* 3. Yield (syscall 2) */
    movq $2, %rax
    syscall

    /* 4. Exit(0) (syscall 4) */
    movq $4, %rax
    xorq %rdi, %rdi
    syscall

.LsmokeFail:
    movq $4, %rax
    movq $1, %rdi
    syscall
    jmp .LsmokeFail

.LsmokeMsg:
    .ascii "[VICTORIOS] Ring-3 syscall: OK\n"
.set .LsmokeMsgLen, . - .LsmokeMsg
userSmokeEnd:
