# Hand-written x86-64 program for the driver tests: prints one line with puts.
	.text
	.globl	main
	.type	main, @function
main:
	pushq	%rbp
	movq	%rsp, %rbp
	leaq	message(%rip), %rdi
	call	puts@PLT
	xorl	%eax, %eax
	popq	%rbp
	ret
	.size	main, .-main

	.section	.rodata
message:
	.string	"hello from cincel"

	.section	.note.GNU-stack,"",@progbits
