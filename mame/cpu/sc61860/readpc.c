// license:BSD-3-Clause
// copyright-holders:Peter Trauner
#include <stdio.h>
#include <dos.h>

/*
 * gcc -O
 * important because of inb, outb
 */

/*
 *    dumps data sent form sharp pc1401 into file
 *    at sharp the following program must be started after
 *    this dos program was started
 *    simple dos utility
 *    first arg (filename of file to be written) must be specified
 *
 *    ct eprop needed
 *    changing to parallel port should be easy
 *
 * nearly all sharp pocket pc's system roms should be readable
 * this way.
 *
 * for some early pocket pc's it would be neccessary to load
 * this program into memory.
 * (they don't have poke/peek/call instructions,
 * so this program can't be typed in)
 *
 * adapter sharp - cteprommer
 *
 * 1
 * 2 6v
 * 3 gnd                      8 bit textool gnd pin 20
 * 4 f0    data-->            8 bit textool data 0 pin 17
 * 5 f1    handshake -->      8 bit textool data 1 pin 18
 * 6 save
 * 7 load
 * 8 ib7   <--handshake       8 bit textool adress 0 pin 16
 * 9 ib9
 * 10
 * 11
 *
 * problems with the handshake in at the sharp
 * so I didn't use the handshake in the sharp side
 * but the pc side must not be interrupted with interrupt
 * (pure dos needed?)
 */

#define outb(v, adr) outportb(adr, v)
#define inb(adr)     inportb(adr)

#define PORT_BASE 0x3e0

int main(int argc, char* argv[])
{
	unsigned i, v, j, a;
	char buffer[32768];
	FILE* out = fopen(argv[1], "wb");

	asm { cli }

	outb(0x18, PORT_BASE + 3); /* VCC ON */
	outb(0xc0, PORT_BASE + 2);
	outb(7, PORT_BASE + 6); /* VPP 12.5, reset off */

	outb(0, PORT_BASE);
	for (j = 0; j < 0x8000; j++) {
		for (i = 0, v = 0; i < 4; i++) {
			for (; ((a = inb(PORT_BASE + 4)) & 2) == 0; );
			v = (v << 1) | (a & 1);
			outb(1, PORT_BASE);
			for (; ((a = inb(PORT_BASE + 4)) & 2) != 0; );
			v = (v << 1) | (a & 1);
			outb(0, PORT_BASE);
		}
		buffer[j] = v;
	}
	asm { sti }
	fwrite(buffer, 2, 0x4000, out);
	fclose(out);

	return 0;
}

