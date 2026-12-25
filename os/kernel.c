/* TinyTools OS: serial port and VGA text output, then halt (see boot.S). */

typedef unsigned char u8;
typedef unsigned short u16;

#define COM1 0x3F8

static inline void outb(u16 port, u8 value)
{
	__asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline u8 inb(u16 port)
{
	u8 value;
	__asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
	return value;
}

/* 115200 baud, 8N1, no interrupts. */
static void serial_init(void)
{
	outb(COM1 + 1, 0x00);	/* interrupts off */
	outb(COM1 + 3, 0x80);	/* divisor latch on */
	outb(COM1 + 0, 0x01);	/* divisor low */
	outb(COM1 + 1, 0x00);	/* divisor high */
	outb(COM1 + 3, 0x03);	/* 8N1, latch off */
	outb(COM1 + 4, 0x03);	/* DTR, RTS */
}

static void serial_putc(u8 c)
{
	while (!(inb(COM1 + 5) & 0x20))
		;
	outb(COM1, c);
}

void kmain(void)
{
	volatile u16 *vga = (volatile u16 *)0xB8000;

	serial_init();
	for (int i = 0; i < 80 * 25; i++)
		vga[i] = 0x0720;	/* blank, grey on black */

	for (const char *p = "TinyTools OS\r\n"; *p; p++) {
		if (*p >= ' ')
			*vga++ = 0x0700 | *p;
		serial_putc(*p);
	}
}
