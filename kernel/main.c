void main(void){
 *(volatile unsigned short*)0xb8000=0x0723;
 asm volatile("outb %0,%1"::"a"((unsigned char)'#'),"d"((unsigned short)0x3f8));
}
