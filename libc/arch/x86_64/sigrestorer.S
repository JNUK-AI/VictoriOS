.section .text
.global __victorios_sigrestorer
__victorios_sigrestorer:
	mov %rsp, %rdi
	mov $27, %rax
	xor %rsi, %rsi
	xor %rdx, %rdx
	syscall
	ud2

/* Per-signal thunks: the kernel enters here with the signal frame on the
   stack; overwrite rdi with the constant signal number and tail-call the
   common C trampoline, preserving rsi/rdx for SA_SIGINFO handlers. */
.macro SIGTHUNK n
.global __victorios_sig_thunk_\n
.type __victorios_sig_thunk_\n, @function
__victorios_sig_thunk_\n:
	mov $\n, %edi
	jmp __victorios_sig_trampoline
.endm

SIGTHUNK 1
SIGTHUNK 2
SIGTHUNK 3
SIGTHUNK 4
SIGTHUNK 5
SIGTHUNK 6
SIGTHUNK 7
SIGTHUNK 8
SIGTHUNK 9
SIGTHUNK 10
SIGTHUNK 11
SIGTHUNK 12
SIGTHUNK 13
SIGTHUNK 14
SIGTHUNK 15
SIGTHUNK 16
SIGTHUNK 17
SIGTHUNK 18
SIGTHUNK 19
SIGTHUNK 20
SIGTHUNK 21
SIGTHUNK 22
SIGTHUNK 23
SIGTHUNK 24
SIGTHUNK 25
SIGTHUNK 26
SIGTHUNK 27
SIGTHUNK 28
SIGTHUNK 29
SIGTHUNK 30
SIGTHUNK 31
SIGTHUNK 32
SIGTHUNK 33
SIGTHUNK 34
SIGTHUNK 35
SIGTHUNK 36
SIGTHUNK 37
SIGTHUNK 38
SIGTHUNK 39
SIGTHUNK 40
SIGTHUNK 41
SIGTHUNK 42
SIGTHUNK 43
SIGTHUNK 44
SIGTHUNK 45
SIGTHUNK 46
SIGTHUNK 47
SIGTHUNK 48
SIGTHUNK 49
SIGTHUNK 50
SIGTHUNK 51
SIGTHUNK 52
SIGTHUNK 53
SIGTHUNK 54
SIGTHUNK 55
SIGTHUNK 56
SIGTHUNK 57
SIGTHUNK 58
SIGTHUNK 59
SIGTHUNK 60
SIGTHUNK 61
SIGTHUNK 62
SIGTHUNK 63
SIGTHUNK 64

.section .note.GNU-stack,"",%progbits
