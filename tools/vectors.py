print('.text\n.code32')
for i in range(256):
    print('v%d:'%i)
    if i not in (8,10,11,12,13,14,17): print(' pushl $0')
    print(' pushl $%d\n jmp common'%i)
print('''common:
 cld
 pushal
 mov $16,%ax
 mov %ax,%ds
 mov %ax,%es
 push %esp
 call trap
 add $4,%esp
 mov %eax,%esp
 jmp restore
.global enter
enter:
 mov 4(%esp),%esp
restore:
 mov $35,%ax
 mov %ax,%ds
 mov %ax,%es
 mov %ax,%fs
 mov %ax,%gs
 popal
 add $8,%esp
 iret
.section .rodata
.global vectors
vectors:''')
for i in range(256): print('.long v%d'%i)
