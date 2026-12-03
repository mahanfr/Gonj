.code64
.text
.globl KStack_SwitchAndCall
.type KStack_SwitchAndCall, @function
# rdi = new stack top, rsi = function, rdx = argument
KStack_SwitchAndCall:
    cli
    mov  %rdi, %rsp          # switch stacks (top is 16-byte aligned)
    mov  %rdx, %rdi          # first argument for fn
    xor  %ebp, %ebp          # end of the frame chain
    call *%rsi               # call pushes 8 bytes -> ABI-correct alignment inside fn
1:  cli
    hlt
    jmp  1b
.size KStack_SwitchAndCall, . - KStack_SwitchAndCall
