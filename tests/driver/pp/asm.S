#define SYSCALL_EXIT 60
# this is a comment line
    movl $SYSCALL_EXIT, %eax   # it's a comment
    call foo@PLT
