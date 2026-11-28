.code16
.global _start
_start:
 ljmp $0,$start
start:
 cli
 xor %ax,%ax
 mov %ax,%ds
 mov %ax,%es
 mov %ax,%ss
 mov $0x7c00,%sp
 sti
 mov %dl,drive
 mov $3,%ax
 int $0x10
 mov $0x5000,%di
 xor %ebx,%ebx
 xor %bp,%bp
map:
 mov $0xe820,%eax
 mov $0x534d4150,%edx
 mov $20,%ecx
 int $0x15
 jc done
 cmp $0x534d4150,%eax
 jne fail
 cmp $20,%cx
 jb fail
 add $20,%di
 inc %bp
 cmp $64,%bp
 jae fail
 test %ebx,%ebx
 jne map
done:
 mov %bp,0x4ffc
 test %bp,%bp
 jz fail
read:
 mov $packet,%si
 mov drive,%dl
 mov $0x42,%ah
 int $0x13
 jc fail
 addw $128,packet+6
 incl packet+8
 decw blocks
 jnz read
 cli
 in $0x92,%al
 or $2,%al
 out %al,$0x92
 lgdt gd
 mov %cr0,%eax
 or $1,%al
 mov %eax,%cr0
 ljmpl $8,$pm
fail:
 mov $errmsg,%si
 mov $7,%bx
1: lodsb
 test %al,%al
 jz 2f
 mov $14,%ah
 int $0x10
 jmp 1b
2:
 cli
 hlt
 jmp fail
.code32
pm:
 mov $16,%ax
 mov %ax,%ds
 mov %ax,%es
 mov %ax,%ss
 mov $0x90000,%esp
 cld
 mov $0x10000,%esi
 mov $0x100000,%edi
 mov $KWORDS,%ecx
 rep movsl
 mov $0x100000,%eax
 jmp *%eax
.align 8
gdt: .quad 0,0x00cf9a000000ffff,0x00cf92000000ffff
gd: .word 23
.long gdt
errmsg: .asciz "MINIXEL: BIOS read or E820 failure"
drive: .byte 0
blocks: .word KBLOCKS
.align 4
packet: .byte 16,0
.word 1,0,0x1000
.long 24,0
