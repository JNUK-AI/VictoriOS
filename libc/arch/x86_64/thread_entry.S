.section .text
.global __victorios_thread_entry
__victorios_thread_entry:
	pop %rdi
	pop %rsi
	pop %rdx
	call __victorios_thread_trampoline
	ud2

.section .note.GNU-stack,"",%progbits
