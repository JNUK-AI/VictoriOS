.section .text
.global _start
_start:
	xor %rbp, %rbp
	mov %rsp, %rdi
	lea main(%rip), %rsi
	call __victorios_libc_start@PLT
	ud2

.section .note.GNU-stack,"",%progbits
