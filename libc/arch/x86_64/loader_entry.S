.section .text
.global _start
_start:
	xor %rbp, %rbp
	mov %rsp, %rdi
	call loaderStart
	ud2

.global loaderTransfer
loaderTransfer:
	mov %rsi, %rsp
	jmp *%rdi

.section .note.GNU-stack,"",%progbits
