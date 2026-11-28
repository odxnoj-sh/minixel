#include "k.h"
void fontload(void);
void storedevice(void);
void main(void)
{
	hw();
	fontload();
	memory();
	fsinit();
	storageinit();
	storedevice();
	netinit();networkfiles();procinit();
}
