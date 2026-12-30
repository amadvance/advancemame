// license:BSD-3-Clause
// copyright-holders:Phil Stroffolino, David Haywood
/*
 * Namco System 21 (later hardware with 5 TMS320C25 DSPs)
 *
 * Starblade, Solvalou, Cyber Sled and Air Combat.
 *
 * The main 68k CPUs populate a chunk of shared RAM with a display list
 * describing a scene to be rendered. The master DSP parses the display
 * list and applies high level geometry, emitting matrices and object
 * references. The IDC expands the object references to the primitive data
 * from the point ROMs, making this data available as input to the slave
 * DSPs. The slave DSPs apply the view transform, projection and clipping,
 * and output quad descriptors with a reference color and, for each vertex,
 * the tuple (screenx, screeny, z-code). A zbuffer is used while rendering
 * the quads.
 *
 * All the DSPs are Namco C67, a TMS320C25 with a Namco internal ROM: the
 * same chip is master or slave depending on a port read.
 *
 * DSP RAM is shared with the 68000 CPUs and master DSP.
 * The memory map below reflects DSP RAM as seen by the 68000 CPUs.
 *
 *     0x200000: ROM:
 *     0x200010: RAM:
 *     0x200020: PTR:
 *     0x200024: <checksum>
 *     0x200028: <checksum>
 *     0x200030: SMU: // "NO RESPONS" (DSP)
 *     0x200040: IDC: // "NO RESPONS" (DSP)
 *     0x200050: CPU: BOOTING..COMPLETE
 *     0x200060: DSP:
 *     0x200070: CRC: OK from cpu
 *     0x200080: CRC:    from dsp
 *     0x200090: ID:
 *     0x2000a0: B-M:
 *     0x2000b0: P-M:
 *     0x2000c0: S-M:
 *
 *     0x200100: status: 2=upload needed, 4=error (abort)
 *     0x200102: status
 *     0x200104: 0x0002
 *     0x200106: addr written by main cpu
 *     0x20010a: point rom checksum (starblade expects 0xed53)
 *     0x20010c: point rom checksum (starblade expects 0xd5df)
 *     0x20010e: 1: upload-code-to-dsp request trigger
 *     0x200110: status
 *     0x200112: status
 *     0x200114: master dsp code size
 *     0x200116: slave dsp code size
 *     0x200120: upload source1 addr hi
 *     0x200122: upload source1 addr lo
 *     0x200124: upload source2 addr hi
 *     0x200126: upload source2 addr lo
 *
 *     0x200200: enable
 *     0x200202: status
 *     0x200206: work page select
 *     0x200208: 0xa2c2 (air combat)
 *
 *     0x208000..0x2080ff: camera attributes for page#0
 *     0x208200..0x208fff: 3d object attribute display list for page#0
 *     0x20c000..0x20c0ff: camera attributes for page#1
 *     0x20c200..0x20cfff: 3d object attribute display list for page#1
 *
 * Point data in ROMS (signed 24 bit words) encodes the 3d primitives.
 * The first part of the Point ROMs is an address table: given an object
 * index, it provides an address into the second part of the ROM, a series
 * of display lists. Each display list is a sequence of pointers to the
 * polygon data, terminated by $ffffff. Each polygon data entry has:
 *
 *     length (1 word)
 *     quad index (1 word) - this increments with each entry
 *     vertex count (1 word) - the number of vertices encoded
 *     unknown value (1 word) - almost always 0; depth bias
 *     vertex list (n x 3 words)
 *     quad count (1 word) - the number of quads to draw
 *     quad primitives (n x 5 words) - color code and four vertex indices
 *
 * Palette:
 *     0x0000..0x1fff  sprite palettes (0x10 sets of 0x100 colors)
 *     0x2000..0x3fff  polygon palette bank0 (0x10 sets of 0x200 colors)
 *     0x4000..0x5fff  polygon palette bank1 (0x10 sets of 0x200 colors)
 *     0x6000..0x7fff  polygon palette bank2 (0x10 sets of 0x200 colors)
 *
 * The polygon-dedicated color sets within a bank typically increase in
 * intensity from very dark to full intensity. The two extra polygon palette
 * banks are for sprite blending.
 *
 * Thanks to Aaron Giles for originally making sense of the Point ROM data.
 */

/*
 * Differences from MAME:
 *
 * - The I/O MCU is the System 2 C65 (HD63705) with its external program,
 *   as in the rest of the AdvanceMAME Namco System 2/21 drivers, instead of
 *   the C68 (M37450) that has no CPU core here. The input ports keep the
 *   MAME layout, which is the order the C65 program reads them.
 * - The C67 DSPs run on the fast C71 TMS320C25 core of Namco System 22,
 *   whose memory is a page table: the DSP RAM is read directly and only
 *   the writes go through the handler that continues the IDC transfers.
 * - As in MAME, the master splits nothing across the 4 slave DSPs: a single
 *   slave DSP runs at 4 times the normal clock and the other three are not
 *   instantiated.
 * - The 3D rasterizer, the C355 sprite renderer and the sprite-polygon mix
 *   are local C functions, not shared devices. The sprites use the System 21
 *   sprite RAM and position registers of namcoic.c.
 * - The palette is updated on writes instead of being read back at every
 *   frame.
 * - An IDC or slave output overflow is logged and the data is dropped,
 *   instead of stopping the emulation with a fatal error.
 * - The Solvalou lamps layout is not supported.
 * - The right joystick of Cyber Sled is the second stick of the first player,
 *   instead of the stick of the second player, to drive with the two sticks of
 *   a single gamepad. With only one of the two joysticks the vehicle always
 *   turns.
 */

#include "driver.h"
#include "namcos2.h"
#include "namcoic.h"
#include "cpu/m6809/m6809.h"
#include "cpu/namcoc71/c71.h"
#include "sound/2151intf.h"
#include "sound/c140.h"

#define CPU_DSP_MASTER 4
#define CPU_DSP_SLAVE 5

#define FRAME_WIDTH 496
#define FRAME_HEIGHT 480
#define FRAME_SIZE (FRAME_WIDTH * FRAME_HEIGHT)

#define DSP_BUF_MAX (4096 * 12)
#define PTRAM_SIZE 0x20000

static UINT16* dspram16;
static UINT16* master_dsp_pram;
static UINT16* slave_dsp_pram;
static const INT32* ptrom24;
static UINT16* data_rom;
static UINT16* shared_ram;
static UINT8* dpram;
static UINT8* pointram;
static UINT16 video_enable;
static int num_palettes;
static int penmask;

static struct {
	UINT16 master_port_data[0x10];
	UINT32 master_source_address;
	UINT16 master_ddraw_buffer[256];
	UINT32 master_ddraw_size;
	int master_finished;

	UINT16 slave_input_buffer[DSP_BUF_MAX];
	UINT32 slave_bytes_available;
	UINT32 slave_bytes_advertised;
	UINT32 slave_input_start;
	UINT16 slave_output_buffer[DSP_BUF_MAX];
	UINT32 slave_output_size;
	int slave_active;

	int pointram_idx;
	UINT16 pointram_control;
	UINT32 pointrom_idx;
	UINT32 point_data;
	int point_data_available;
	UINT8 depthcue[2][0x400];
	int need_kickstart;
} dsp;

/* work and visible polygon framebuffers */
static UINT16* poly_pens;
static UINT16* poly_z;
static UINT16* poly_pens2;
static UINT16* poly_z2;

/* sprites rendered with their priority, and the layer mixed with the polygons */
static UINT16* sprite_render;
static UINT16* mix_layer0;

/**
 * 3D rasterizer
 */
static void swap_and_clear_poly_framebuffer(void)
{
	UINT16* t;
	int i;

	t = poly_z;
	poly_z = poly_z2;
	poly_z2 = t;
	t = poly_pens;
	poly_pens = poly_pens2;
	poly_pens2 = t;

	for (i = 0; i < FRAME_SIZE; ++i)
		poly_z[i] = 0x8000;
	memset(poly_pens, 0, FRAME_SIZE * sizeof(UINT16));
}

typedef struct {
	double x, y;
	double z;
} n21_vertex;

typedef struct {
	double x;
	double z;
} n21_edge;

static void renderscanline_flat(const n21_edge* e1, const n21_edge* e2, int sy, UINT16 color, int zsort)
{
	UINT16* dest;
	UINT16* zbuf;
	int x0, x1, x;

	if (e1->x > e2->x) {
		const n21_edge* t = e1;
		e1 = e2;
		e2 = t;
	}

	dest = poly_pens + sy * FRAME_WIDTH;
	zbuf = poly_z + sy * FRAME_WIDTH;
	x0 = (int)e1->x;
	x1 = (int)e2->x;
	if (x1 == x0)
		return;

	if (x0 < 0)
		x0 = 0;
	if (x1 > FRAME_WIDTH)
		x1 = FRAME_WIDTH;

	for (x = x0; x < x1; ++x) {
		if (zsort < zbuf[x]) {
			dest[x] = color;
			zbuf[x] = zsort;
		}
	}
}

static void render_span(n21_edge* e1, n21_edge* e2, const n21_vertex* va, const n21_vertex* vb, double dx2dy, double dz2dy, UINT16 color, int zsort)
{
	int ystart = va->y;
	int yend = vb->y;
	int dy = yend - ystart;
	double dx1dy, dz1dy;
	int crop, y;

	if (!dy)
		return;

	e1->x = va->x;
	e1->z = va->z;

	dx1dy = (vb->x - va->x) / dy;
	dz1dy = (vb->z - va->z) / dy;

	crop = -ystart;
	if (crop > 0) {
		e1->x += dx1dy * crop;
		e1->z += dz1dy * crop;
		ystart = 0;
	}
	if (yend > FRAME_HEIGHT)
		yend = FRAME_HEIGHT;

	for (y = ystart; y < yend; ++y) {
		renderscanline_flat(e1, e2, y, color, zsort);

		e2->x += dx2dy;
		e2->z += dz2dy;

		e1->x += dx1dy;
		e1->z += dz1dy;
	}
}

static void rendertri(const n21_vertex* v0, const n21_vertex* v1, const n21_vertex* v2, UINT16 color, int zsort)
{
	int ystart, dy, crop;
	n21_edge e1; /* short edge (top and bottom) */
	n21_edge e2; /* long (common) edge */
	double dx2dy, dz2dy;

	/* first, sort so that v0->y <= v1->y <= v2->y */
	for (;;) {
		const n21_vertex* t;
		if (v0->y > v1->y) {
			t = v0;
			v0 = v1;
			v1 = t;
		} else if (v1->y > v2->y) {
			t = v1;
			v1 = v2;
			v2 = t;
		} else {
			break;
		}
	}

	ystart = v0->y;
	dy = (int)v2->y - ystart;
	if (!dy)
		return;

	dx2dy = (v2->x - v0->x) / dy;
	dz2dy = (v2->z - v0->z) / dy;

	e2.x = v0->x;
	e2.z = v0->z;
	crop = -ystart;
	if (crop > 0) {
		e2.x += dx2dy * crop;
		e2.z += dz2dy * crop;
	}

	render_span(&e1, &e2, v0, v1, dx2dy, dz2dy, color, zsort);
	render_span(&e1, &e2, v1, v2, dx2dy, dz2dy, color, zsort);
}

static void blit_single_quad(int sx[4], int sy[4], int zcode[4], UINT16 color)
{
	INT64 cross1, cross2;
	UINT8 code;
	int zsort, depth, i;
	n21_vertex v[4];

	/* backface culling */
	cross1 = (INT64)(sx[1] - sx[0]) * (sy[2] - sy[0]) - (INT64)(sy[1] - sy[0]) * (sx[2] - sx[0]);
	cross2 = (INT64)(sx[3] - sx[2]) * (sy[0] - sy[2]) - (INT64)(sy[3] - sy[2]) * (sx[0] - sx[2]);
	if (cross1 >= 0 && cross2 >= 0)
		return;

	code = color >> 8;

	/* polygon colors start at 0x2000 */
	color = 0x2000 | penmask | (color & 0xff);

	/* with 0x10 palettes (each is 0x200 size), the high bit comes from color bit 9 */
	if (num_palettes == 0x10 && !(code & 2))
		color |= 0x100;

	/* add depth cue */
	zsort = 0;
	for (i = 0; i < 4; ++i)
		zsort += zcode[i];
	zsort /= 4;
	if (zsort < 0)
		zsort = 0;

	depth = (zsort >> 2) & penmask;
	color -= depth;

	for (i = 0; i < 4; ++i) {
		v[i].x = FRAME_WIDTH / 2 + sx[i];
		v[i].y = FRAME_HEIGHT / 2 + sy[i];
		v[i].z = zcode[i];
	}

	rendertri(&v[0], &v[1], &v[2], color, zsort);
	rendertri(&v[2], &v[3], &v[0], color, zsort);
}

static void draw_direct_quad(const UINT16* source, UINT16 color)
{
	int sx[4], sy[4], zcode[4];
	int i;

	for (i = 0; i < 4; ++i) {
		sx[i] = (INT16)*source++;
		sy[i] = (INT16)*source++;
		zcode[i] = (INT16)*source++;
	}

	blit_single_quad(sx, sy, zcode, color);
}

static int draw_quads(const UINT16* source, UINT32 quad_idx)
{
	const UINT32 ptram_mask = PTRAM_SIZE - 1;
	int sx[4], sy[4], zcode[4];
	int max_vi = -1;
	int count, i;

	quad_idx = (quad_idx * 6) & ptram_mask;

	for (count = 0; count < PTRAM_SIZE / 6; ++count) {
		UINT8 code = pointram[quad_idx];
		UINT16 color;

		quad_idx = (quad_idx + 1) & ptram_mask;
		color = pointram[quad_idx] | (code << 8);
		quad_idx = (quad_idx + 1) & ptram_mask;

		for (i = 0; i < 4; ++i) {
			UINT8 vi = pointram[quad_idx];
			quad_idx = (quad_idx + 1) & ptram_mask;

			sx[i] = (INT16)source[vi * 3 + 0];
			sy[i] = (INT16)source[vi * 3 + 1];
			zcode[i] = (INT16)source[vi * 3 + 2];

			if (vi > max_vi)
				max_vi = vi;
		}

		blit_single_quad(sx, sy, zcode, color & 0x7fff);

		/* end-of-quadlist marker */
		if (code & 0x80)
			break;
	}

	return (max_vi + 1) * 3;
}

/**
 * DSP board: master/slave communication through the IDC
 */
static INT32 read_pointrom_data(UINT32 offset)
{
	return ptrom24[offset & 0xfffff];
}

static void transmit_word_to_slave(UINT16 data)
{
	UINT32 offs;

	/* the slave consumes the data while the master produces it: an overflow means the DSP code is broken */
	if (dsp.slave_bytes_available >= DSP_BUF_MAX - 1) {
		logerror("IDC overflow\n");
		return;
	}

	offs = dsp.slave_input_start + dsp.slave_bytes_available++;
	dsp.slave_input_buffer[offs % DSP_BUF_MAX] = data;
	dsp.slave_active = 1;
}

static void transfer_dsp_data(int first)
{
	UINT16 addr = dsp.master_source_address;
	int mode = addr & 0x8000;

	addr &= 0x7fff;
	if (!addr)
		return;

	for (;;) {
		UINT16 old = addr;
		UINT16 code = dspram16[addr];
		int i;

		addr = (addr + 1) & 0x7fff;

		if (!mode) {
			if (code == 0xffff) {
				dsp.master_source_address = 0;
				return;
			}

			/* direct data transfer */
			transmit_word_to_slave(code);
			for (i = 0; i < code; ++i) {
				UINT16 data = dspram16[addr];
				addr = (addr + 1) & 0x7fff;
				transmit_word_to_slave(data);
			}
		} else if (code == 0xffff) {
			addr = dspram16[addr];
			dsp.master_source_address = addr;
			addr &= 0x7fff;

			/* return after goto self: the master continues the list writing the next word */
			if (old == addr)
				return;
			else
				continue;
		} else if (first) {
			transmit_word_to_slave(code + 1);
			for (i = 0; i < code; ++i) {
				UINT16 data = dspram16[addr];
				addr = (addr + 1) & 0x7fff;
				transmit_word_to_slave(data);
			}
		} else {
			INT32 master_addr = read_pointrom_data(code);
			UINT16 len = dspram16[addr];

			addr = (addr + 1) & 0x7fff;

			for (;;) {
				INT32 sub_addr = read_pointrom_data(master_addr++);
				int primwords;

				if (sub_addr == 0xffffff)
					break;

				primwords = (UINT16)read_pointrom_data(sub_addr++);
				if (primwords > 2) {
					transmit_word_to_slave(0); /* pad1 */
					transmit_word_to_slave(len + 1);
					for (i = 0; i < len; ++i)
						transmit_word_to_slave(dspram16[(addr + i) & 0x7fff]);
					transmit_word_to_slave(0); /* pad2 */
					transmit_word_to_slave(primwords + 1);
					for (i = 0; i < primwords; ++i)
						transmit_word_to_slave((UINT16)read_pointrom_data(sub_addr + i));
				}
			}
			addr += len;
		}

		first = 0;
	}
}

/**
 * Skip the polling loops of the DSP programs uploaded by the games. They wait
 * for a word that only the 68000, the other DSP or an interrupt can change,
 * so the rest of the timeslice is skipped with the same result. The program
 * RAM is uploaded after boot at a different address in each game, so the
 * loops are found by their code and searched again at every frame until all
 * are found. Without this the slave spins at 160 MHz for most of the frame.
 */
#define IDLE_ALL 0x3f

static int idle_found;

static void find_idle_loops(void)
{
	int i, n;

	for (i = 0; i < 0x4000 - 3; ++i) {
		const UINT16* p = master_dsp_pram + i;
		UINT16 pc = 0x8000 + i;

		/* lac *, sub dma, bz self: wait for the 68000 at 0x8103 */
		if (!(idle_found & 1) && p[0] == 0x2080 && (p[1] & 0xff00) == 0x1000 && p[2] == 0xf680 && p[3] == pc) {
			c71_set_idle_loop(CPU_DSP_MASTER, 0, pc, pc + 2);
			idle_found |= 1;
		}

		/* lac dma, bz/bnz self: wait for the INT0 handler */
		if (!(idle_found & 2) && (p[0] & 0xff80) == 0x2000 && (p[1] == 0xf580 || p[1] == 0xf680) && p[2] == pc) {
			c71_set_idle_loop(CPU_DSP_MASTER, 1, pc, pc + 1);
			idle_found |= 2;
		}
	}

	n = 0;
	for (i = 0; i < 0x1000 - 8; ++i) {
		const UINT16* p = slave_dsp_pram + i;
		UINT16 pc = 0x8000 + i;

		/* in port 2, lac, bz self: wait for the first word of a command */
		if (!(idle_found & 4) && (p[0] & 0xff00) == 0x8200 && (p[1] & 0xff80) == 0x2000 && (p[2] == 0xf580 || p[2] == 0xf680) && p[3] == pc) {
			c71_set_idle_loop(CPU_DSP_SLAVE, 0, pc, pc + 2);
			idle_found |= 4;
		}

		/* in port 2, lac, andk 7fff, sub dma, bgez out, banz self: wait for the other words, with a timeout */
		if (n < 3 && (p[0] & 0xff00) == 0x8200 && (p[1] & 0xff80) == 0x2000 && p[2] == 0xd004 && p[3] == 0x7fff && (p[4] & 0xff00) == 0x1000 && p[5] == 0xf480 && p[7] == 0xfb90 && p[8] == pc) {
			c71_set_idle_loop(CPU_DSP_SLAVE, 2 + n, pc, pc + 7);
			idle_found |= 8 << n;
			++n;
		}
	}
}

/**
 * The polls of port 2 by the slave advertise one more word of the master at
 * each read, and start the next frame when everything is drawn. Skip the
 * timeslice only when a poll has none of these effects, otherwise the slave
 * gets one word per timeslice and the frame is not completed. With this the
 * timeout of the loops cannot expire while the master is sending words, as
 * it never expires in the games.
 */
static int slave_idle_check(void)
{
	return dsp.slave_bytes_advertised >= dsp.slave_bytes_available
		&& !(dsp.slave_active && dsp.master_finished && dsp.master_source_address);
}

/**
 * Start a new frame: show the frame just drawn, and restart the master
 * (IRQ0) and the slave (reset), as the DSP BIOS expects at every frame.
 */
static void kickstart(void)
{
	swap_and_clear_poly_framebuffer();

	dsp.master_source_address = 0;
	dsp.slave_output_size = 0;
	dsp.master_finished = 0;
	dsp.slave_active = 0;

	if (idle_found != IDLE_ALL)
		find_idle_loops();

	cpunum_set_input_line(CPU_DSP_MASTER, C71_INT0, HOLD_LINE);
	cpunum_set_input_line(CPU_DSP_SLAVE, INPUT_LINE_RESET, PULSE_LINE);
}

static void dsp_device_reset(void)
{
	/* wipe the framebuffers */
	swap_and_clear_poly_framebuffer();
	swap_and_clear_poly_framebuffer();

	dsp.master_source_address = 0;
	dsp.slave_bytes_available = 0;
	dsp.slave_bytes_advertised = 0;
	dsp.slave_input_start = 0;
	dsp.slave_output_size = 0;
	dsp.master_ddraw_size = 0;
	dsp.master_finished = 0;
	dsp.slave_active = 0;

	dsp.pointram_idx = 0;
	dsp.pointram_control = 0;
	dsp.pointrom_idx = 0;
	dsp.point_data = 0;
	dsp.point_data_available = 0;
	dsp.need_kickstart = 1;
}

static void reset_dsps(int state)
{
	/* starblad/solvalou exiting service mode requires this, otherwise the 3d becomes non-functional */
	if (state == ASSERT_LINE)
		dsp_device_reset();

	cpunum_set_input_line(CPU_DSP_MASTER, INPUT_LINE_RESET, state);
	cpunum_set_input_line(CPU_DSP_SLAVE, INPUT_LINE_RESET, state);
}

static void reset_kickstart(void)
{
	if (!dsp.need_kickstart)
		return;
	dsp.need_kickstart = 0;

	kickstart();
}

static UINT16 read_word_from_slave_input(void)
{
	UINT16 data = 0;

	if (dsp.slave_bytes_available > 0) {
		data = dsp.slave_input_buffer[dsp.slave_input_start];

		dsp.slave_input_start = (dsp.slave_input_start + 1) % DSP_BUF_MAX;
		--dsp.slave_bytes_available;
		if (dsp.slave_bytes_advertised > 0)
			--dsp.slave_bytes_advertised;
	}

	return data;
}

static UINT16 get_input_bytes_advertised_for_slave(void)
{
	if (dsp.slave_bytes_advertised < dsp.slave_bytes_available) {
		++dsp.slave_bytes_advertised;
	} else if (dsp.slave_active && dsp.master_finished && dsp.master_source_address) {
		/* the slave has drawn everything the master sent for this frame */
		kickstart();
	}

	return dsp.slave_bytes_advertised;
}

static void dspram16_write(offs_t offset, UINT16 data)
{
	dspram16[offset] = data;

	/* writing the word after a "goto self" lets the IDC continue the transfer */
	if (dsp.master_source_address && offset == 1 + (dsp.master_source_address & 0x7fff))
		transfer_dsp_data(0);
}

static READ16_HANDLER(dspram16_r)
{
	return dspram16[offset];
}

static WRITE16_HANDLER(dspram16_w)
{
	UINT16 data16 = dspram16[offset];
	COMBINE_DATA(&data16);
	dspram16_write(offset, data16);
}

/**
 * Master DSP
 */
static UINT16 dspcuskey_r(offs_t offset)
{
	UINT16 result = 0;
	int pc = activecpu_get_pc();

	/* TODO: proper cuskey emulation; these are the replies of the protection checks of the DSP code */
	switch (namcos2_gametype) {
	case NAMCOS21_SOLVALOU :
		switch (pc) {
		case 0x805e : result = 0x0000; break;
		case 0x805f : result = 0xfeba; break;
		case 0x8067 : result = 0xffff; break;
		case 0x806e : result = 0x0145; break;
		default : logerror("unk cuskey_r; pc=0x%x\n", pc); break;
		}
		break;
	case NAMCOS21_CYBERSLED :
		switch (pc) {
		case 0x8061 : result = 0xfe95; break;
		case 0x8069 : result = 0xffff; break;
		case 0x8070 : result = 0x016a; break;
		}
		break;
	case NAMCOS21_AIRCOMBAT :
		switch (pc) {
		case 0x8062 : result = 0xfeb9; break;
		case 0x806a : result = 0xffff; break;
		case 0x8071 : result = 0x0146; break;
		}
		break;
	}
	return result;
}

static UINT16 master_data_r(offs_t offset)
{
	if (offset >= 0x2000 && offset <= 0x200f)
		return dspcuskey_r(offset - 0x2000);
	return 0;
}

static void master_data_w(offs_t offset, UINT16 data)
{
	if (offset >= 0x8000)
		dspram16_write(offset - 0x8000, data);
}

static UINT16 dsp_port0_r(offs_t offset)
{
	dsp.point_data = read_pointrom_data(dsp.pointrom_idx);
	++dsp.pointrom_idx;
	dsp.point_data_available = 1;
	return dsp.point_data & 0xffff;
}

static UINT16 dsp_port1_r(offs_t offset)
{
	if (dsp.point_data_available) {
		dsp.point_data_available = 0;
		return (dsp.point_data >> 16) & 0xff;
	}

	return 0x8000; /* IDC ack? */
}

static UINT16 dsp_zero_r(offs_t offset)
{
	return 0;
}

static UINT16 dsp_one_r(offs_t offset)
{
	return 1;
}

static void dsp_nop_w(offs_t offset, UINT16 data)
{
}

static void dsp_port2_w(offs_t offset, UINT16 data)
{
	/* IDC address init */
	dsp.master_source_address = data;
	transfer_dsp_data(1);
}

static void dsp_port3_w(offs_t offset, UINT16 data)
{
	dsp.pointrom_idx <<= 16;
	dsp.pointrom_idx |= data;
}

static void dsp_port8_w(offs_t offset, UINT16 data)
{
	if (~dsp.master_port_data[8] & data & 1)
		dsp.master_finished = 1;

	dsp.master_port_data[8] = data;
}

static void dsp_portb_w(offs_t offset, UINT16 data)
{
	/* only 0->1 transition triggers */
	if (~dsp.master_port_data[0xb] & data & 1) {
		if (dsp.master_ddraw_size == 13) {
			UINT16 color = dsp.master_ddraw_buffer[0];
			if (color & 0x8000)
				draw_direct_quad(&dsp.master_ddraw_buffer[1], color);
			else
				logerror("indirection used w/ direct draw?\n");
		} else if (dsp.master_ddraw_size) {
			logerror("unexpected master_ddraw_size=%d!\n", dsp.master_ddraw_size);
		}

		dsp.master_ddraw_size = 0;
	}

	dsp.master_port_data[0xb] = data;
}

static void dsp_portc_w(offs_t offset, UINT16 data)
{
	if (dsp.master_ddraw_size < 256)
		dsp.master_ddraw_buffer[dsp.master_ddraw_size++] = data;
	else
		logerror("portc overflow\n");
}

/**
 * Slave DSP
 */
static void render_slave_output(UINT16 data)
{
	UINT16* source;
	UINT16 count;

	if (dsp.slave_output_size >= 4096) {
		logerror("SLAVE OVERFLOW (0x%x)\n", dsp.slave_output_buffer[0]);
		dsp.slave_output_size = 0;
	}

	/* append word to slave output buffer */
	dsp.slave_output_buffer[dsp.slave_output_size++] = data;

	/* draw quads */
	source = dsp.slave_output_buffer;
	count = *source++;

	if (count && dsp.slave_output_size > count) {
		UINT16 color = *source++;
		int size;

		if (color & 0x8000) {
			draw_direct_quad(source, color);
			size = 12;
		} else {
			size = draw_quads(source, color);
		}

		if (count != size + 1)
			logerror("render_slave_output size mismatch (%d, expected %d)\n", size + 1, count);

		memset(dsp.slave_output_buffer, 0xff, dsp.slave_output_size * sizeof(UINT16));
		dsp.slave_output_size = 0;
	} else if (count == 0) {
		logerror("render_slave_output\n");
		dsp.slave_output_size = 0;
	}
}

static UINT16 slave_port0_r(offs_t offset)
{
	return read_word_from_slave_input();
}

static void slave_port0_w(offs_t offset, UINT16 data)
{
	render_slave_output(data);
}

static UINT16 slave_port2_r(offs_t offset)
{
	return get_input_bytes_advertised_for_slave();
}

static void setup_dsps(void)
{
	/* master */
	c71_set_internal_rom(CPU_DSP_MASTER, (const UINT16*)memory_region(REGION_CPU5));
	c71_map_program(CPU_DSP_MASTER, 0x8000, 0xbfff, master_dsp_pram, 1);
	/* the writes to the DSP RAM go to the handler, to continue the IDC transfers */
	c71_map_data(CPU_DSP_MASTER, 0x8000, 0xffff, dspram16, 0);
	c71_set_data_handlers(CPU_DSP_MASTER, master_data_r, master_data_w);
	c71_set_io(CPU_DSP_MASTER, 0x0, dsp_port0_r, dsp_nop_w);
	c71_set_io(CPU_DSP_MASTER, 0x1, dsp_port1_r, dsp_nop_w);
	c71_set_io(CPU_DSP_MASTER, 0x2, dsp_zero_r, dsp_port2_w); /* IDC transmit enable? */
	c71_set_io(CPU_DSP_MASTER, 0x3, dsp_zero_r, dsp_port3_w); /* IDC receive enable? */
	c71_set_io(CPU_DSP_MASTER, 0x4, 0, dsp_nop_w); /* receives $0B<<4 prior to IDC setup */
	c71_set_io(CPU_DSP_MASTER, 0x8, dsp_one_r, dsp_port8_w); /* SMU status */
	c71_set_io(CPU_DSP_MASTER, 0x9, dsp_zero_r, 0); /* render-device-busy; used for direct-draw */
	c71_set_io(CPU_DSP_MASTER, 0xa, dsp_zero_r, dsp_nop_w); /* config */
	c71_set_io(CPU_DSP_MASTER, 0xb, dsp_one_r, dsp_portb_w); /* config */
	c71_set_io(CPU_DSP_MASTER, 0xc, 0, dsp_portc_w);
	c71_set_io(CPU_DSP_MASTER, 0xf, dsp_zero_r, 0); /* informs BIOS that this is Master DSP */

	/* slave */
	c71_set_internal_rom(CPU_DSP_SLAVE, (const UINT16*)memory_region(REGION_CPU6));
	c71_map_program(CPU_DSP_SLAVE, 0x8000, 0x8fff, slave_dsp_pram, 1);
	c71_set_io(CPU_DSP_SLAVE, 0x0, slave_port0_r, slave_port0_w);
	c71_set_io(CPU_DSP_SLAVE, 0x2, slave_port2_r, 0);
	c71_set_io(CPU_DSP_SLAVE, 0x3, dsp_zero_r, dsp_nop_w); /* render-device queue size, the slave blocks until free space exists */
	c71_set_io(CPU_DSP_SLAVE, 0xf, dsp_one_r, 0); /* informs BIOS that this is Slave DSP */

	/* the slave BIOS waits for the words of the master */
	c71_set_idle_loop(CPU_DSP_SLAVE, 1, 0x048b, 0x048d);
	c71_set_idle_check(CPU_DSP_SLAVE, slave_idle_check);
}

/**
 * 68000 side of the DSP board
 */
static WRITE16_HANDLER(pointram_control_w)
{
	/* bit 0x20 is the bank of the depthcue data */
	COMBINE_DATA(&dsp.pointram_control);
	dsp.pointram_idx = 0; /* HACK */
}

static READ16_HANDLER(pointram_data_r)
{
	return pointram[dsp.pointram_idx];
}

static WRITE16_HANDLER(pointram_data_w)
{
	if (ACCESSING_LSB) {
		pointram[dsp.pointram_idx] = data;
		dsp.pointram_idx = (dsp.pointram_idx + 1) & (PTRAM_SIZE - 1);
	}
}

static READ16_HANDLER(depthcue_r)
{
	int bank = (dsp.pointram_control & 0x20) ? 1 : 0;
	return dsp.depthcue[bank][offset];
}

static WRITE16_HANDLER(depthcue_w)
{
	if (ACCESSING_LSB) {
		int bank = (dsp.pointram_control & 0x20) ? 1 : 0;
		dsp.depthcue[bank][offset] = data;
	}
}

/**
 * Sprites (C355), rendered once per frame with their priority, and drawn
 * by priority with the System 21 mix with the polygons
 */
static int sext(int value, int bits)
{
	int sign = 1 << (bits - 1);
	return ((value & ((1 << bits) - 1)) ^ sign) - sign;
}

static void sprite_zdraw(const rectangle* clip, UINT32 code, UINT32 color, int flipx, int flipy, int hpos, int vpos, UINT32 zoomx, UINT32 zoomy, int prival)
{
	const gfx_element* gfx = Machine->gfx[0];
	int sprite_screen_height = (zoomy * 16 + 0x8000) >> 16;
	int sprite_screen_width = (zoomx * 16 + 0x8000) >> 16;
	const UINT8* source_base;
	UINT16 pal;
	int dx, dy, ex, ey, x_index_base, y_index, x, y;

	if (!zoomx || !zoomy || !sprite_screen_width || !sprite_screen_height)
		return;

	pal = ((prival & 0xf) << 12) | ((color & 0xf) << 8);
	source_base = gfx->gfxdata + (code % gfx->total_elements) * gfx->char_modulo;

	/* compute sprite increment per screen pixel */
	dx = (gfx->width << 16) / sprite_screen_width;
	dy = (gfx->height << 16) / sprite_screen_height;

	ex = hpos + sprite_screen_width;
	ey = vpos + sprite_screen_height;

	if (flipx) {
		x_index_base = (sprite_screen_width - 1) * dx;
		dx = -dx;
	} else {
		x_index_base = 0;
	}

	if (flipy) {
		y_index = (sprite_screen_height - 1) * dy;
		dy = -dy;
	} else {
		y_index = 0;
	}

	if (hpos < clip->min_x) {
		int pixels = clip->min_x - hpos;
		hpos += pixels;
		x_index_base += pixels * dx;
	}
	if (vpos < clip->min_y) {
		int pixels = clip->min_y - vpos;
		vpos += pixels;
		y_index += pixels * dy;
	}
	if (ex > clip->max_x + 1)
		ex = clip->max_x + 1;
	if (ey > clip->max_y + 1)
		ey = clip->max_y + 1;

	for (y = vpos; y < ey; ++y) {
		const UINT8* source = source_base + (y_index >> 16) * gfx->line_modulo;
		UINT16* dest = sprite_render + y * FRAME_WIDTH;
		int x_index = x_index_base;
		for (x = hpos; x < ex; ++x) {
			UINT8 c = source[x_index >> 16];
			if (c != 0xff)
				dest[x] = pal | c;
			x_index += dx;
		}
		y_index += dy;
	}
}

static void render_single_sprite(int which, const rectangle* cliprect)
{
	const UINT16* source = &spriteram16[which << 3];
	const UINT16* format_table;
	const UINT16* clip_table;
	UINT16 palette = source[6];
	int linkno = source[0] & 0x7ff;
	UINT16 offset = source[1];
	int hpos = source[2];
	int vpos = source[3];
	UINT16 hsize = source[4];
	UINT16 vsize = source[5];
	int pri = (palette >> 4) & 0xf;
	int xscroll, yscroll, tile_index, num_cols, num_rows, dx, dy, flipx, flipy;
	int dx_zoomed, dy_zoomed, y, row, col;
	UINT16 format;
	UINT32 zoomx, zoomy, source_height_remaining, screen_height_remaining;
	rectangle clip;

	/* medium resolution: the 10 bits x scroll of System 21 */
	xscroll = sext(namco_spritepos16_r(1, 0), 10);
	yscroll = sext(namco_spritepos16_r(0, 0), 9) + 0x20;

	hpos -= xscroll;
	vpos -= yscroll;

	clip_table = &spriteram16[0x2400 / 2 + ((palette >> 8) & 0xf) * 4];
	clip.min_x = clip_table[0] - xscroll;
	clip.max_x = clip_table[1] - xscroll;
	clip.min_y = clip_table[2] - yscroll;
	clip.max_y = clip_table[3] - yscroll;
	if (clip.min_x < cliprect->min_x)
		clip.min_x = cliprect->min_x;
	if (clip.max_x > cliprect->max_x)
		clip.max_x = cliprect->max_x;
	if (clip.min_y < cliprect->min_y)
		clip.min_y = cliprect->min_y;
	if (clip.max_y > cliprect->max_y)
		clip.max_y = cliprect->max_y;
	if (clip.min_x > clip.max_x || clip.min_y > clip.max_y)
		return;

	hpos = sext(hpos, 11);
	vpos = sext(vpos, 11);

	format_table = &spriteram16[0x4000 / 2 + linkno * 4];
	tile_index = format_table[0];
	format = format_table[1];
	dx = format_table[2] & 0x1ff;
	dy = format_table[3] & 0x1ff;
	num_cols = (format >> 4) & 0xf;
	num_rows = format & 0xf;

	if (num_cols == 0)
		num_cols = 0x10;
	flipx = (hsize & 0x8000) != 0;
	hsize &= 0x3ff;
	if (hsize == 0)
		return;
	zoomx = (hsize << 16) / (num_cols * 16);
	dx_zoomed = ((dx & 0xff) * zoomx + 0x8000) >> 16;
	if (dx & 0x100)
		dx_zoomed = -dx_zoomed;
	if (!flipx)
		hpos -= dx_zoomed;
	else
		hpos += dx_zoomed;

	if (num_rows == 0)
		num_rows = 0x10;
	flipy = (vsize & 0x8000) != 0;
	vsize &= 0x3ff;
	if (vsize == 0)
		return;
	zoomy = (vsize << 16) / (num_rows * 16);
	dy_zoomed = ((dy & 0xff) * zoomy + 0x8000) >> 16;
	if (dy & 0x100)
		dy_zoomed = -dy_zoomed;
	if (!flipy)
		vpos -= dy_zoomed;
	else
		vpos += dy_zoomed;

	source_height_remaining = num_rows * 16;
	screen_height_remaining = vsize;
	y = vpos;
	for (row = 0; row < num_rows; ++row) {
		int tile_screen_height = 16 * screen_height_remaining / source_height_remaining;
		UINT32 source_width_remaining = num_cols * 16;
		UINT32 screen_width_remaining = hsize;
		int x = hpos;

		zoomy = (screen_height_remaining << 16) / source_height_remaining;
		if (flipy)
			y -= tile_screen_height;
		for (col = 0; col < num_cols; ++col) {
			int tile_screen_width = 16 * screen_width_remaining / source_width_remaining;
			UINT16 tile;

			zoomx = (screen_width_remaining << 16) / source_width_remaining;
			if (flipx)
				x -= tile_screen_width;
			tile = spriteram16[0x8000 / 2 + (tile_index++ & 0x7fff)];
			if ((tile & 0x8000) == 0)
				sprite_zdraw(&clip, tile + offset, palette, flipx, flipy, x, y, zoomx, zoomy, pri);
			if (!flipx)
				x += tile_screen_width;
			screen_width_remaining -= tile_screen_width;
			source_width_remaining -= 16;
		}
		if (!flipy)
			y += tile_screen_height;
		screen_height_remaining -= tile_screen_height;
		source_height_remaining -= 16;
	}
}

static void render_sprites(const rectangle* cliprect)
{
	int i, y;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		UINT16* dest = sprite_render + y * FRAME_WIDTH;
		for (i = cliprect->min_x; i <= cliprect->max_x; ++i)
			dest[i] = 0xffff;
	}

	for (i = 0; i < 256; ++i) {
		UINT16 which = spriteram16[0x2000 / 2 + i];
		render_single_sprite(which & 0xff, cliprect);
		if (which & 0x100)
			break;
	}
}

/**
 * Draw the sprites of one priority. The pens 0 and 1 over the polygons
 * select the blend palette banks 0x4000 and 0x6000 of the polygon color.
 */
static void draw_sprites(UINT16* bitmap_base, int pitch, const rectangle* cliprect, int pri)
{
	int x, y;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		const UINT16* src = sprite_render + y * FRAME_WIDTH;
		UINT16* dest = bitmap_base + y * pitch;
		for (x = cliprect->min_x; x <= cliprect->max_x; ++x) {
			UINT16 s = src[x];
			if (s != 0xffff && ((s >> 12) & 3) == pri) {
				s = (s & 0xfff) ^ 0xf00;
				switch (s & 0xff) {
				case 0x00 :
					if (dest[x] != 0xff)
						dest[x] = 0x4000 | (dest[x] & 0x1fff);
					else
						dest[x] = s & 0xf00;
					break;
				case 0x01 :
					if (dest[x] != 0xff)
						dest[x] = 0x6000 | (dest[x] & 0x1fff);
					else
						dest[x] = (s & 0xf00) | 0x01;
					break;
				default :
					dest[x] = 0x1000 | s;
					break;
				}
			}
		}
	}
}

static void copy_visible_poly_framebuffer(mame_bitmap* bitmap, const rectangle* cliprect)
{
	int x, y;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		UINT16* dest = (UINT16*)bitmap->line[y];
		const UINT16* source = poly_pens2 + FRAME_WIDTH * y;
		for (x = cliprect->min_x; x <= cliprect->max_x; ++x) {
			UINT16 pen = source[x];
			if (pen)
				dest[x] = pen;
		}
	}
}

static void mix_layer0_sprites(mame_bitmap* bitmap, const rectangle* cliprect)
{
	UINT16 pri[0x10];
	int i, x, y;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y)
		memcpy(mix_layer0 + y * FRAME_WIDTH + cliprect->min_x, (UINT16*)bitmap->line[y] + cliprect->min_x, (cliprect->max_x - cliprect->min_x + 1) * sizeof(UINT16));
	draw_sprites(mix_layer0, FRAME_WIDTH, cliprect, 0);

	/* create priority table, this is not accurate */
	pri[0] = 0x7fc0;
	for (i = 1; i < 0x10; ++i)
		pri[i] = pri[i - 1] / 1.24;

	/* mix layer 0 sprites with polygons, the priority is from the sprite high palette bits */
	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		const UINT16* z = poly_z2 + FRAME_WIDTH * y;
		const UINT16* src = mix_layer0 + FRAME_WIDTH * y;
		UINT16* dest = (UINT16*)bitmap->line[y];
		for (x = cliprect->min_x; x <= cliprect->max_x; ++x) {
			if (((src[x] & 0x5000) && pri[(src[x] >> 8) & 0xf] <= z[x]) || src[x] < 0x1000)
				dest[x] = src[x];
		}
	}
}

static VIDEO_START(namcos21_c67)
{
	namco_obj_init(0, 0, 0);

	poly_pens = auto_malloc(FRAME_SIZE * sizeof(UINT16));
	poly_z = auto_malloc(FRAME_SIZE * sizeof(UINT16));
	poly_pens2 = auto_malloc(FRAME_SIZE * sizeof(UINT16));
	poly_z2 = auto_malloc(FRAME_SIZE * sizeof(UINT16));
	sprite_render = auto_malloc(FRAME_SIZE * sizeof(UINT16));
	mix_layer0 = auto_malloc(FRAME_SIZE * sizeof(UINT16));

	swap_and_clear_poly_framebuffer();
	swap_and_clear_poly_framebuffer();

	state_save_register_global_pointer(poly_pens, FRAME_SIZE);
	state_save_register_global_pointer(poly_z, FRAME_SIZE);
	state_save_register_global_pointer(poly_pens2, FRAME_SIZE);
	state_save_register_global_pointer(poly_z2, FRAME_SIZE);
	/* the two frames are exchanged at each frame */
	state_save_register_global_ptr(poly_pens);
	state_save_register_global_ptr(poly_z);
	state_save_register_global_ptr(poly_pens2);
	state_save_register_global_ptr(poly_z2);
	state_save_register_global(video_enable);

	state_save_register_global_pointer(mix_layer0, FRAME_SIZE);

	return 0;
}

static VIDEO_UPDATE(namcos21_c67)
{
	int pri1;

	/* solvalou after POST, definitely blanks screen */
	if (!(video_enable & 0x40)) {
		fillbitmap(bitmap, get_black_pen(), cliprect);
		return;
	}

	fillbitmap(bitmap, 0xff, cliprect);

	/* draw low priority 2d sprites */
	render_sprites(cliprect);
	draw_sprites((UINT16*)bitmap->line[0], bitmap->rowpixels, cliprect, 2);

	pri1 = (paletteram16[0x10000 / 2] >> 8) & 7;
	switch (pri1) {
	case 0 : /* aircomb mission select & gameplay */
	case 2 : /* starblad/solvalou when going in service mode */
		copy_visible_poly_framebuffer(bitmap, cliprect);
		draw_sprites((UINT16*)bitmap->line[0], bitmap->rowpixels, cliprect, 0);
		break;
	default : /* 4: default gameplay for all games, aircomb attract mode */
		copy_visible_poly_framebuffer(bitmap, cliprect);
		mix_layer0_sprites(bitmap, cliprect);
		break;
	}

	/* draw high priority 2d sprites */
	draw_sprites((UINT16*)bitmap->line[0], bitmap->rowpixels, cliprect, 3);
}

/**
 * Palette: xBRG_888, with R and G in the first RAM and B in the second
 */
static WRITE16_HANDLER(namcos21_paletteram16_w)
{
	int index = offset & 0x7fff;
	UINT16 rg, b;

	COMBINE_DATA(&paletteram16[offset]);
	rg = paletteram16[index];
	b = paletteram16[0x8000 + index];
	palette_set_color(index, rg >> 8, rg & 0xff, b & 0xff);
}

static READ16_HANDLER(namcos21_paletteram16_r)
{
	return paletteram16[offset];
}

static READ16_HANDLER(video_enable_r)
{
	return video_enable;
}

/* bit 6: video enable */
static WRITE16_HANDLER(video_enable_w)
{
	COMBINE_DATA(&video_enable);
}

/* writes to the page 1 tables also update the page 0 tables */
static WRITE16_HANDLER(c355_spriteram_w)
{
	COMBINE_DATA(&spriteram16[offset]);

	if (offset >= 0x10000 / 2 && offset < 0x12000 / 2)
		COMBINE_DATA(&spriteram16[offset - 0x10000 / 2]);
	else if (offset >= 0x14000 / 2 && offset < 0x14400 / 2)
		COMBINE_DATA(&spriteram16[offset - 0x12000 / 2]);
}

/**
 * Memory handlers
 */
static READ16_HANDLER(dpram_word_r)
{
	return dpram[offset];
}

static WRITE16_HANDLER(dpram_word_w)
{
	if (ACCESSING_LSB)
		dpram[offset] = data & 0xff;
}

static READ8_HANDLER(dpram_byte_r)
{
	return dpram[offset];
}

static WRITE8_HANDLER(dpram_byte_w)
{
	dpram[offset] = data;
}

static READ16_HANDLER(shared_ram_r)
{
	return shared_ram[offset];
}

static WRITE16_HANDLER(shared_ram_w)
{
	COMBINE_DATA(&shared_ram[offset]);
}

static READ16_HANDLER(data_r)
{
	return data_rom[offset];
}

/**
 * The 1 MB edata ROM is mirrored at 0xd00000, so the offset wraps to stay
 * inside the second half of the data region.
 */
static READ16_HANDLER(edata_r)
{
	return data_rom[0x100000 / 2 + (offset & 0x7ffff)];
}

static READ16_HANDLER(sci_r)
{
	return 0;
}

static WRITE16_HANDLER(sci_w)
{
}

/**
 * The C148 of the master drives the reset of the sound CPU, whose bit 2
 * also starts the DSPs, and the reset of the other CPUs and of the DSPs.
 */
static WRITE16_HANDLER(master_C148_w)
{
	offs_t addr = ((offset * 2) + 0x1c0000) & 0x1fe000;

	namcos2_68k_master_C148_w(offset, data, mem_mask);

	if (addr == 0x1e2000 && (data & 0x04))
		reset_kickstart();
	else if (addr == 0x1e4000)
		reset_dsps((data & 0x01) ? CLEAR_LINE : ASSERT_LINE);
}

static ADDRESS_MAP_START(master_map, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0fffff) AM_READWRITE(MRA16_ROM, MWA16_ROM)
	AM_RANGE(0x100000, 0x10ffff) AM_RAM /* private work RAM */
	AM_RANGE(0x180000, 0x183fff) AM_READWRITE(NAMCOS2_68K_EEPROM_R, NAMCOS2_68K_EEPROM_W) AM_BASE(&namcos2_eeprom) AM_SIZE(&namcos2_eeprom_size)
	AM_RANGE(0x1c0000, 0x1fffff) AM_READWRITE(namcos2_68k_master_C148_r, master_C148_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(slave_map, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0fffff) AM_READWRITE(MRA16_ROM, MWA16_ROM)
	AM_RANGE(0x100000, 0x13ffff) AM_RAM /* private work RAM */
	AM_RANGE(0x1c0000, 0x1fffff) AM_READWRITE(namcos2_68k_slave_C148_r, namcos2_68k_slave_C148_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(common_map, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x200000, 0x20ffff) AM_READWRITE(dspram16_r, dspram16_w)
	AM_RANGE(0x280000, 0x280001) AM_WRITE(MWA16_NOP) /* written once on startup */
	AM_RANGE(0x400000, 0x400001) AM_WRITE(pointram_control_w)
	AM_RANGE(0x440000, 0x440001) AM_READWRITE(pointram_data_r, pointram_data_w)
	AM_RANGE(0x440002, 0x47ffff) AM_WRITE(MWA16_NOP) /* (?) Air Combat */
	AM_RANGE(0x480000, 0x4807ff) AM_READWRITE(depthcue_r, depthcue_w) /* Air Combat */
	AM_RANGE(0x700000, 0x71ffff) AM_READWRITE(namco_obj16_r, c355_spriteram_w)
	AM_RANGE(0x720000, 0x720007) AM_READWRITE(namco_spritepos16_r, namco_spritepos16_w)
	AM_RANGE(0x740000, 0x75ffff) AM_READWRITE(namcos21_paletteram16_r, namcos21_paletteram16_w)
	AM_RANGE(0x760000, 0x760001) AM_READWRITE(video_enable_r, video_enable_w)
	AM_RANGE(0x800000, 0x8fffff) AM_READ(data_r)
	AM_RANGE(0x900000, 0x90ffff) AM_READWRITE(shared_ram_r, shared_ram_w)
	AM_RANGE(0xa00000, 0xa00fff) AM_READWRITE(dpram_word_r, dpram_word_w)
	AM_RANGE(0xb00000, 0xb03fff) AM_READWRITE(sci_r, sci_w)
	AM_RANGE(0xb80000, 0xb8000f) AM_READWRITE(sci_r, sci_w)
	AM_RANGE(0xc00000, 0xdfffff) AM_READ(edata_r) /* mirrored */
ADDRESS_MAP_END

static ADDRESS_MAP_START(readmem_sound, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x3fff) AM_READ(BANKED_SOUND_ROM_R) /* banked */
	AM_RANGE(0x4000, 0x4001) AM_READ(YM2151_status_port_0_r)
	AM_RANGE(0x5000, 0x6fff) AM_READ(C140_r)
	AM_RANGE(0x7000, 0x77ff) AM_READ(dpram_byte_r)
	AM_RANGE(0x7800, 0x7fff) AM_READ(dpram_byte_r) /* mirror */
	AM_RANGE(0x8000, 0x9fff) AM_READ(MRA8_RAM)
	AM_RANGE(0xd000, 0xffff) AM_READ(MRA8_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(writemem_sound, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x3fff) AM_WRITE(MWA8_ROM)
	AM_RANGE(0x4000, 0x4000) AM_WRITE(YM2151_register_port_0_w)
	AM_RANGE(0x4001, 0x4001) AM_WRITE(YM2151_data_port_0_w)
	AM_RANGE(0x5000, 0x6fff) AM_WRITE(C140_w)
	AM_RANGE(0x7000, 0x77ff) AM_WRITE(dpram_byte_w)
	AM_RANGE(0x7800, 0x7fff) AM_WRITE(dpram_byte_w) /* mirror */
	AM_RANGE(0x8000, 0x9fff) AM_WRITE(MWA8_RAM)
	AM_RANGE(0xa000, 0xbfff) AM_WRITE(MWA8_NOP) /* amplifier enable on 1st write */
	AM_RANGE(0xc000, 0xc001) AM_WRITE(namcos2_sound_bankselect_w)
	AM_RANGE(0xc002, 0xffff) AM_WRITE(MWA8_NOP) /* watchdog at 0xd001, games write frequently to 0xe000 */
ADDRESS_MAP_END

static ADDRESS_MAP_START(readmem_mcu, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x0000) AM_READ(MRA8_NOP)
	AM_RANGE(0x0001, 0x0001) AM_READ(input_port_0_r) /* p1,p2 start */
	AM_RANGE(0x0002, 0x0002) AM_READ(input_port_1_r) /* coins */
	AM_RANGE(0x0003, 0x0003) AM_READ(namcos2_mcu_port_d_r)
	AM_RANGE(0x0007, 0x0007) AM_READ(input_port_10_r) /* fire buttons */
	AM_RANGE(0x0010, 0x0010) AM_READ(namcos2_mcu_analog_ctrl_r)
	AM_RANGE(0x0011, 0x0011) AM_READ(namcos2_mcu_analog_port_r)
	AM_RANGE(0x0008, 0x003f) AM_READ(MRA8_RAM)
	AM_RANGE(0x0040, 0x01bf) AM_READ(MRA8_RAM)
	AM_RANGE(0x01c0, 0x1fff) AM_READ(MRA8_ROM)
	AM_RANGE(0x2000, 0x2000) AM_READ(input_port_11_r) /* dipswitches */
	AM_RANGE(0x3000, 0x3000) AM_READ(input_port_12_r) /* DIAL0 */
	AM_RANGE(0x3001, 0x3001) AM_READ(input_port_13_r) /* DIAL1 */
	AM_RANGE(0x3002, 0x3002) AM_READ(input_port_14_r) /* DIAL2 */
	AM_RANGE(0x3003, 0x3003) AM_READ(input_port_15_r) /* DIAL3 */
	AM_RANGE(0x5000, 0x57ff) AM_READ(dpram_byte_r)
	AM_RANGE(0x6000, 0x6fff) AM_READ(MRA8_NOP) /* watchdog */
	AM_RANGE(0x8000, 0xffff) AM_READ(MRA8_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(writemem_mcu, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0003, 0x0003) AM_WRITE(namcos2_mcu_port_d_w)
	AM_RANGE(0x0010, 0x0010) AM_WRITE(namcos2_mcu_analog_ctrl_w)
	AM_RANGE(0x0011, 0x0011) AM_WRITE(namcos2_mcu_analog_port_w)
	AM_RANGE(0x0000, 0x003f) AM_WRITE(MWA8_RAM)
	AM_RANGE(0x0040, 0x01bf) AM_WRITE(MWA8_RAM)
	AM_RANGE(0x01c0, 0x1fff) AM_WRITE(MWA8_ROM)
	AM_RANGE(0x5000, 0x57ff) AM_WRITE(dpram_byte_w)
	AM_RANGE(0x8000, 0xffff) AM_WRITE(MWA8_ROM)
ADDRESS_MAP_END

/* the C67s go through the core's page tables: empty maps for the generic memory system */
static ADDRESS_MAP_START(c67_readmem, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x0000, 0x0001) AM_READ(MRA16_NOP)
ADDRESS_MAP_END

static ADDRESS_MAP_START(c67_writemem, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x0000, 0x0001) AM_WRITE(MWA16_NOP)
ADDRESS_MAP_END

static INPUT_PORTS_START(starblad)
	PORT_START_TAG("MCUB") /* 63B05Z0 - PORT B */
	PORT_BIT(0x3f, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START1)

	PORT_START_TAG("MCUC") /* 63B05Z0 - PORT C & SCI */
	PORT_BIT(0x0f, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_SERVICE2) PORT_NAME("Service Button") PORT_TOGGLE /* alt test mode switch */
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_SERVICE1)

	PORT_START_TAG("AN0") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 0 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN1") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 1 */
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x01, 0xff) PORT_SENSITIVITY(25) PORT_KEYDELTA(16)
	PORT_START_TAG("AN2") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 2 */
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x18, 0xe8) PORT_SENSITIVITY(25) PORT_KEYDELTA(16)
	PORT_START_TAG("AN3") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 3 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN4") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 4 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN5") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 5 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN6") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 6 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN7") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 7 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("MCUH") /* 63B05Z0 - PORT H */
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON4)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON3)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0xc0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("DSW") /* 63B05Z0 - $2000 DIP SW */
	PORT_SERVICE(0x01, IP_ACTIVE_LOW)
	PORT_DIPNAME(0x02, 0x02, "DSW2")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x04, "DSW3")
	PORT_DIPSETTING(0x04, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, "DSW4")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x10, "DSW5")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x00, "PCM ROM")
	PORT_DIPSETTING(0x20, "2M")
	PORT_DIPSETTING(0x00, "4M")
	PORT_DIPNAME(0x40, 0x40, "DSW7")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, "Screen Stop")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_START_TAG("MCUDI0") /* 63B05Z0 - $3000 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("MCUDI1") /* 63B05Z0 - $3001 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("MCUDI2") /* 63B05Z0 - $3002 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("MCUDI3") /* 63B05Z0 - $3003 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

static INPUT_PORTS_START(solvalou)
	PORT_INCLUDE(starblad)

	PORT_MODIFY("AN2")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x01, 0xff) PORT_SENSITIVITY(25) PORT_KEYDELTA(16)

	PORT_MODIFY("MCUB")
	PORT_BIT(0x3f, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_SERVICE4) PORT_NAME("Debug Freeze")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_SERVICE3) PORT_NAME("Debug Change View")
INPUT_PORTS_END

static INPUT_PORTS_START(aircomb)
	PORT_INCLUDE(starblad)

	PORT_MODIFY("AN1")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x40, 0xc0) PORT_SENSITIVITY(25) PORT_KEYDELTA(16)
	PORT_MODIFY("AN2")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x08, 0xf8) PORT_SENSITIVITY(25) PORT_KEYDELTA(16)
	PORT_MODIFY("AN3")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Z) PORT_MINMAX(0x40, 0xc0) PORT_SENSITIVITY(25) PORT_KEYDELTA(16)

	PORT_MODIFY("DSW")
	PORT_DIPNAME(0x01, 0x01, "DSW1") /* not test mode on this game */
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_MODIFY("MCUH")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON4)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON3)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON6) /* ??? */
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON2) /* prev color */
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON5) /* ??? next color */
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0xc0, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

/*
 * The default inc/dec analog keys map the 'tank' style inputs found on
 * Assault, with a familiar left/right stick mapping. The ports are limited
 * to 3f/bf because otherwise, even when calibrated, the game acts as if
 * the inputs wrap around when they hit the maximum.
 *
 * The right joystick is the second analog stick of the first player, and not
 * the stick of the second player like in MAME, to be assigned automatically to
 * the second stick of the same gamepad.
 */
static INPUT_PORTS_START(cybsled)
	PORT_INCLUDE(starblad)

	PORT_MODIFY("AN0")
	PORT_BIT(0xff, 0x7f, IPT_AD_STICK2_Y) PORT_MINMAX(0x3f, 0xbf) PORT_CODE_DEC(KEYCODE_I) PORT_CODE_INC(KEYCODE_K) PORT_SENSITIVITY(25) PORT_KEYDELTA(16) PORT_PLAYER(1) /* right joystick: vertical */
	PORT_MODIFY("AN1")
	PORT_BIT(0xff, 0x7f, IPT_AD_STICK_Y) PORT_MINMAX(0x3f, 0xbf) PORT_CODE_DEC(KEYCODE_E) PORT_CODE_INC(KEYCODE_D) PORT_SENSITIVITY(25) PORT_KEYDELTA(16) PORT_PLAYER(1) /* left joystick: vertical */
	PORT_MODIFY("AN2")
	PORT_BIT(0xff, 0x7f, IPT_AD_STICK2_X) PORT_MINMAX(0x3f, 0xbf) PORT_CODE_DEC(KEYCODE_J) PORT_CODE_INC(KEYCODE_L) PORT_SENSITIVITY(25) PORT_KEYDELTA(16) PORT_PLAYER(1) /* right joystick: horizontal */
	PORT_MODIFY("AN3")
	PORT_BIT(0xff, 0x7f, IPT_AD_STICK_X) PORT_MINMAX(0x3f, 0xbf) PORT_CODE_DEC(KEYCODE_S) PORT_CODE_INC(KEYCODE_F) PORT_SENSITIVITY(25) PORT_KEYDELTA(16) PORT_PLAYER(1) /* left joystick: horizontal */

	PORT_MODIFY("MCUH")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Viewport Change Button")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Missile Button")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Gun Button")
	PORT_BIT(0xc0, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

static const gfx_layout tile_layout =
{
	16, 16,
	RGN_FRAC(1, 4), /* number of tiles */
	8, /* bits per pixel */
	{ /* plane offsets */
		0, 1, 2, 3, 4, 5, 6, 7
	},
	{ /* x offsets */
		0 * 8, RGN_FRAC(1, 4) + 0 * 8, RGN_FRAC(2, 4) + 0 * 8, RGN_FRAC(3, 4) + 0 * 8,
		1 * 8, RGN_FRAC(1, 4) + 1 * 8, RGN_FRAC(2, 4) + 1 * 8, RGN_FRAC(3, 4) + 1 * 8,
		2 * 8, RGN_FRAC(1, 4) + 2 * 8, RGN_FRAC(2, 4) + 2 * 8, RGN_FRAC(3, 4) + 2 * 8,
		3 * 8, RGN_FRAC(1, 4) + 3 * 8, RGN_FRAC(2, 4) + 3 * 8, RGN_FRAC(3, 4) + 3 * 8
	},
	{ /* y offsets */
		0 * 32, 1 * 32, 2 * 32, 3 * 32,
		4 * 32, 5 * 32, 6 * 32, 7 * 32,
		8 * 32, 9 * 32, 10 * 32, 11 * 32,
		12 * 32, 13 * 32, 14 * 32, 15 * 32
	},
	8 * 64 /* sprite offset */
};

static const gfx_decode gfxdecodeinfo[] =
{
	{ REGION_GFX1, 0x000000, &tile_layout, 0x1000, 0x10 },
	{ -1 }
};

static struct C140interface C140_interface =
{
	C140_TYPE_SYSTEM21_A,
	REGION_SOUND1
};

static NVRAM_HANDLER(namcos21_c67)
{
	int i;

	nvram_handler_namcos2(file, read_or_write);

	/* the default settings include the calibration of the controls */
	if (!read_or_write && nvram_get_size(file, "nvram") != namcos2_eeprom_size) {
		const UINT8* defaults = memory_region(REGION_USER4);
		for (i = 0; i < 0x2000; ++i)
			namcos2_eeprom[i] = defaults[i];
	}
}

static MACHINE_RESET(namcos21_c67)
{
	machine_reset_namcos2();

	/* the C148 of the master releases the DSPs from the reset */
	reset_dsps(ASSERT_LINE);
}

static MACHINE_START(namcos21_c67)
{
	state_save_register_global(idle_found);

	namcos2_machine_state_save_register();

	return 0;
}

static MACHINE_DRIVER_START(namcos21_c67)
	MDRV_CPU_ADD(M68000, 12288000) /* Master */
	MDRV_CPU_PROGRAM_MAP(master_map, common_map)
	MDRV_CPU_VBLANK_INT(namcos2_68k_master_vblank, 1)

	MDRV_CPU_ADD(M68000, 12288000) /* Slave */
	MDRV_CPU_PROGRAM_MAP(slave_map, common_map)
	MDRV_CPU_VBLANK_INT(namcos2_68k_slave_vblank, 1)

	MDRV_CPU_ADD(M6809, 3072000) /* Sound */
	MDRV_CPU_PROGRAM_MAP(readmem_sound, writemem_sound)
	MDRV_CPU_VBLANK_INT(irq0_line_hold, 2)
	MDRV_CPU_PERIODIC_INT(irq1_line_hold, TIME_IN_HZ(120))

	MDRV_CPU_ADD(HD63705, 2048000) /* IO */
	MDRV_CPU_PROGRAM_MAP(readmem_mcu, writemem_mcu)
	MDRV_CPU_VBLANK_INT(irq0_line_hold, 1)

	MDRV_CPU_ADD(NAMCOC71, 40000000) /* master DSP (C67) */
	MDRV_CPU_PROGRAM_MAP(c67_readmem, c67_writemem)

	/* one slave DSP at 4 times the clock does the work of the four */
	MDRV_CPU_ADD(NAMCOC71, 4 * 40000000) /* slave DSP (C67) */
	MDRV_CPU_PROGRAM_MAP(c67_readmem, c67_writemem)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_REAL_60HZ_VBLANK_DURATION)
	/* as the 60 kHz quantum of MAME: with 250 slices the DSP handshake of solvalou stalls and the 3D stops */
	MDRV_INTERLEAVE(1000)

	MDRV_MACHINE_START(namcos21_c67)
	MDRV_MACHINE_RESET(namcos21_c67)
	MDRV_NVRAM_HANDLER(namcos21_c67)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_NEEDS_6BITS_PER_GUN)
	MDRV_SCREEN_SIZE(FRAME_WIDTH, FRAME_HEIGHT)
	MDRV_VISIBLE_AREA(0, FRAME_WIDTH - 1, 0, FRAME_HEIGHT - 1)

	MDRV_GFXDECODE(gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(NAMCOS21_NUM_COLORS)
	MDRV_COLORTABLE_LENGTH(NAMCOS21_NUM_COLORS)

	MDRV_VIDEO_START(namcos21_c67)
	MDRV_VIDEO_UPDATE(namcos21_c67)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(C140, 8000000 / 374)
	MDRV_SOUND_CONFIG(C140_interface)
	MDRV_SOUND_ROUTE(0, "left", 0.50)
	MDRV_SOUND_ROUTE(1, "right", 0.50)

	MDRV_SOUND_ADD(YM2151, 3579580)
	MDRV_SOUND_ROUTE(0, "left", 0.30)
	MDRV_SOUND_ROUTE(1, "right", 0.30)
MACHINE_DRIVER_END

#define C65_MCU \
	ROM_REGION(0x010000, REGION_CPU4, 0) /* I/O MCU */ \
	BIOS_LOAD("namcoc65", "sys2mcpu.bin", 0x000000, 0x002000, CRC(a342a97e) SHA1(2c420d34dba21e409bf78ddca710fc7de65a6642)) \
	ROM_LOAD("sys2c65c.bin", 0x008000, 0x008000, CRC(a5b2a4ff) SHA1(068bdfcc71a5e83706e8b23330691973c1c214dc))

#define C67_BIOS \
	ROM_REGION16_BE(0x2000, REGION_CPU5, 0) /* master DSP internal ROM */ \
	BIOS_LOAD("namcoc67", "c67.bin", 0, 0x2000, CRC(6bd8988e) SHA1(c9ec18d5f88d53976b94444eedc64d5568155958)) \
	ROM_REGION16_BE(0x2000, REGION_CPU6, 0) /* slave DSP internal ROM */ \
	BIOS_LOAD("namcoc67", "c67.bin", 0, 0x2000, CRC(6bd8988e) SHA1(c9ec18d5f88d53976b94444eedc64d5568155958))

ROM_START(starblad)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* Master */
	ROM_LOAD16_BYTE("st2_mpu.mpru", 0x000000, 0x80000, CRC(35bc9e4a) SHA1(03401fb846c1b2aee775071a554654e49fe5c47c))
	ROM_LOAD16_BYTE("st2_mpl.mprl", 0x000001, 0x80000, CRC(193e641b) SHA1(fed803167c5b0bba5b8381c26c909b7380d57efd))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* Slave */
	ROM_LOAD16_BYTE("st1-sp-u.bin", 0x000000, 0x40000, CRC(9f9a55db) SHA1(72bf5d6908cc57cc490fa2292b4993d796b2974d))
	ROM_LOAD16_BYTE("st1-sp-l.bin", 0x000001, 0x40000, CRC(acbe39c7) SHA1(ca48b7ea619b1caaf590eed33001826ce7ef36d8))

	ROM_REGION(0x030000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("st1-snd0.bin", 0x00c000, 0x004000, CRC(c0e934a3) SHA1(678ed6705c6f494d7ecb801a4ef1b123b80979a5))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	C65_MCU
	C67_BIOS

	ROM_REGION(0x200000, REGION_GFX1, ROMREGION_DISPOSE) /* sprites */
	ROM_LOAD("st1-obj0.bin", 0x000000, 0x80000, CRC(5d42c71e) SHA1(f1aa2bb31bbbcdcac8e94334b1c78238cac1a0e7))
	ROM_LOAD("st1-obj1.bin", 0x080000, 0x80000, CRC(c98011ad) SHA1(bc34c21428e0ef5887051c0eb0fdef5397823a82))
	ROM_LOAD("st1-obj2.bin", 0x100000, 0x80000, CRC(6cf5b608) SHA1(c8537fbe97677c4c8a365b1cf86c4645db7a7d6b))
	ROM_LOAD("st1-obj3.bin", 0x180000, 0x80000, CRC(cdc195bb) SHA1(91443917a6982c286b6f15381d441d061aefb138))

	ROM_REGION16_BE(0x200000, REGION_USER1, ROMREGION_ERASEFF) /* data, edata */
	ROM_LOAD16_BYTE("st1-data-u.bin", 0x000000, 0x20000, CRC(2433e911) SHA1(95f5f00d3bacda4996e055a443311fb9f9a5fe2f))
	ROM_LOAD16_BYTE("st1-data-l.bin", 0x000001, 0x20000, CRC(4a2cc252) SHA1(d9da9992bac878f8a1f5e84cc3c6d457b4705e8f))

	ROM_REGION32_BE(0x400000, REGION_USER2, ROMREGION_ERASE00) /* 24bit signed point data */
	ROM_LOAD32_BYTE("st1-pt0-h.bin", 0x000001, 0x80000, CRC(84eb355f) SHA1(89a248b8be2e0afcee29ba4c4c9cca65d5fb246a))
	ROM_LOAD32_BYTE("st1-pt0-u.bin", 0x000002, 0x80000, CRC(1956cd0a) SHA1(7d21b3a59f742694de472c545a1f30c3d92e3390))
	ROM_LOAD32_BYTE("st1-pt0-l.bin", 0x000003, 0x80000, CRC(ff577049) SHA1(1e1595174094e88d5788753d05ce296c1f7eca75))
	ROM_LOAD32_BYTE("st1-pt1-h.bin", 0x200001, 0x80000, CRC(96b1bd7d) SHA1(55da7896dda2aa4c35501a55c8605a065b02aa17))
	ROM_LOAD32_BYTE("st1-pt1-u.bin", 0x200002, 0x80000, CRC(ecf21047) SHA1(ddb13f5a2e7d192f0662fa420b49f89e1e991e66))
	ROM_LOAD32_BYTE("st1-pt1-l.bin", 0x200003, 0x80000, CRC(01cb0407) SHA1(4b58860bbc353de8b4b8e83d12b919d9386846e8))

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("st1-voi0.bin", 0x000000, 0x80000, CRC(5b3d43a9) SHA1(cdc04f19dc91dca9fa88ba0c2fca72aa195a3694))
	ROM_LOAD("st1-voi1.bin", 0x080000, 0x80000, CRC(413e6181) SHA1(e827ec11f5755606affd2635718512aeac9354da))
	ROM_LOAD("st1-voi2.bin", 0x100000, 0x80000, CRC(067d0720) SHA1(a853b2d43027a46c5e707fc677afdaae00f450c7))
	ROM_LOAD("st1-voi3.bin", 0x180000, 0x80000, CRC(8b5aa45f) SHA1(e1214e639200758ad2045bde0368a2d500c1b84a))

	ROM_REGION(0x2000, REGION_USER4, 0) /* default settings, including calibration */
	ROM_LOAD("starblad.nv", 0x0000, 0x2000, CRC(1532b04c) SHA1(b71e0940129ff028dae82a4dba7502870b656000))
ROM_END

ROM_START(starbladj)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* Master */
	ROM_LOAD16_BYTE("st1_mpu.mpru", 0x000000, 0x80000, CRC(483a311c) SHA1(dd9416b8d4b0f8b361630e312eac71c113064eae))
	ROM_LOAD16_BYTE("st1_mpl.mprl", 0x000001, 0x80000, CRC(0a4dd661) SHA1(fc2b71a255a8613693c4d1c79ddd57a6d396165a))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* Slave */
	ROM_LOAD16_BYTE("st1-sp-u.bin", 0x000000, 0x40000, CRC(9f9a55db) SHA1(72bf5d6908cc57cc490fa2292b4993d796b2974d))
	ROM_LOAD16_BYTE("st1-sp-l.bin", 0x000001, 0x40000, CRC(acbe39c7) SHA1(ca48b7ea619b1caaf590eed33001826ce7ef36d8))

	ROM_REGION(0x030000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("st1-snd0.bin", 0x00c000, 0x004000, CRC(c0e934a3) SHA1(678ed6705c6f494d7ecb801a4ef1b123b80979a5))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	C65_MCU
	C67_BIOS

	ROM_REGION(0x200000, REGION_GFX1, ROMREGION_DISPOSE) /* sprites */
	ROM_LOAD("st1-obj0.bin", 0x000000, 0x80000, CRC(5d42c71e) SHA1(f1aa2bb31bbbcdcac8e94334b1c78238cac1a0e7))
	ROM_LOAD("st1-obj1.bin", 0x080000, 0x80000, CRC(c98011ad) SHA1(bc34c21428e0ef5887051c0eb0fdef5397823a82))
	ROM_LOAD("st1-obj2.bin", 0x100000, 0x80000, CRC(6cf5b608) SHA1(c8537fbe97677c4c8a365b1cf86c4645db7a7d6b))
	ROM_LOAD("st1-obj3.bin", 0x180000, 0x80000, CRC(cdc195bb) SHA1(91443917a6982c286b6f15381d441d061aefb138))

	ROM_REGION16_BE(0x200000, REGION_USER1, ROMREGION_ERASEFF) /* data, edata */
	ROM_LOAD16_BYTE("st1-data-u.bin", 0x000000, 0x20000, CRC(2433e911) SHA1(95f5f00d3bacda4996e055a443311fb9f9a5fe2f))
	ROM_LOAD16_BYTE("st1-data-l.bin", 0x000001, 0x20000, CRC(4a2cc252) SHA1(d9da9992bac878f8a1f5e84cc3c6d457b4705e8f))

	ROM_REGION32_BE(0x400000, REGION_USER2, ROMREGION_ERASE00) /* 24bit signed point data */
	ROM_LOAD32_BYTE("st1-pt0-h.bin", 0x000001, 0x80000, CRC(84eb355f) SHA1(89a248b8be2e0afcee29ba4c4c9cca65d5fb246a))
	ROM_LOAD32_BYTE("st1-pt0-u.bin", 0x000002, 0x80000, CRC(1956cd0a) SHA1(7d21b3a59f742694de472c545a1f30c3d92e3390))
	ROM_LOAD32_BYTE("st1-pt0-l.bin", 0x000003, 0x80000, CRC(ff577049) SHA1(1e1595174094e88d5788753d05ce296c1f7eca75))
	ROM_LOAD32_BYTE("st1-pt1-h.bin", 0x200001, 0x80000, CRC(96b1bd7d) SHA1(55da7896dda2aa4c35501a55c8605a065b02aa17))
	ROM_LOAD32_BYTE("st1-pt1-u.bin", 0x200002, 0x80000, CRC(ecf21047) SHA1(ddb13f5a2e7d192f0662fa420b49f89e1e991e66))
	ROM_LOAD32_BYTE("st1-pt1-l.bin", 0x200003, 0x80000, CRC(01cb0407) SHA1(4b58860bbc353de8b4b8e83d12b919d9386846e8))

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("st1-voi0.bin", 0x000000, 0x80000, CRC(5b3d43a9) SHA1(cdc04f19dc91dca9fa88ba0c2fca72aa195a3694))
	ROM_LOAD("st1-voi1.bin", 0x080000, 0x80000, CRC(413e6181) SHA1(e827ec11f5755606affd2635718512aeac9354da))
	ROM_LOAD("st1-voi2.bin", 0x100000, 0x80000, CRC(067d0720) SHA1(a853b2d43027a46c5e707fc677afdaae00f450c7))
	ROM_LOAD("st1-voi3.bin", 0x180000, 0x80000, CRC(8b5aa45f) SHA1(e1214e639200758ad2045bde0368a2d500c1b84a))

	ROM_REGION(0x2000, REGION_USER4, 0) /* default settings, including calibration */
	ROM_LOAD("starblad.nv", 0x0000, 0x2000, CRC(1532b04c) SHA1(b71e0940129ff028dae82a4dba7502870b656000))
ROM_END

ROM_START(solvalou)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* Master */
	ROM_LOAD16_BYTE("sv1-mp-u.bin", 0x000000, 0x20000, CRC(b6f92762) SHA1(d177328b3da2ab0580e101478142bc8c373d6140))
	ROM_LOAD16_BYTE("sv1-mp-l.bin", 0x000001, 0x20000, CRC(28c54c42) SHA1(32fcca2eb4bb8ba8c2587b03d3cf59f072f7fac5))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* Slave */
	ROM_LOAD16_BYTE("sv1-sp-u.bin", 0x000000, 0x20000, CRC(ebd4bf82) SHA1(67946360d680a675abcb3c131bac0502b2455573))
	ROM_LOAD16_BYTE("sv1-sp-l.bin", 0x000001, 0x20000, CRC(7acab679) SHA1(764297c9601be99dbbffb75bbc6fe4a40ea38529))

	ROM_REGION(0x030000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("sv1-snd0.bin", 0x00c000, 0x004000, CRC(5e007864) SHA1(94da2d51544c6127056beaa251353038646da15f))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	C65_MCU
	C67_BIOS

	ROM_REGION(0x400000, REGION_GFX1, ROMREGION_DISPOSE) /* sprites */
	ROM_LOAD("sv1-obj0.bin", 0x000000, 0x80000, CRC(773798bb) SHA1(51ab76c95030bab834f1a74ae677b2f0afc18c52))
	ROM_LOAD("sv1-obj4.bin", 0x080000, 0x80000, CRC(33a008a7) SHA1(4959a0ac24ad64f1367e2d8d63d39a0273c60f3e))
	ROM_LOAD("sv1-obj1.bin", 0x100000, 0x80000, CRC(a36d9e79) SHA1(928d9995e97ee7509e23e6cc64f5e7bfb5c02d42))
	ROM_LOAD("sv1-obj5.bin", 0x180000, 0x80000, CRC(31551245) SHA1(385452ea4830c466263ad5241313ac850dfef756))
	ROM_LOAD("sv1-obj2.bin", 0x200000, 0x80000, CRC(c8672b8a) SHA1(8da037b27d2c2b178aab202781f162371458f788))
	ROM_LOAD("sv1-obj6.bin", 0x280000, 0x80000, CRC(fe319530) SHA1(8f7e46c8f0b86c7515f6d763b795ce07d11c77bc))
	ROM_LOAD("sv1-obj3.bin", 0x300000, 0x80000, CRC(293ef1c5) SHA1(f677883bfec16bbaeb0a01ac565d0e6cac679174))
	ROM_LOAD("sv1-obj7.bin", 0x380000, 0x80000, CRC(95ed6dcb) SHA1(931706ce3fea630823ce0c79febec5eec0cc623d))

	ROM_REGION16_BE(0x200000, REGION_USER1, ROMREGION_ERASEFF) /* data, edata */
	ROM_LOAD16_BYTE("sv1-data-u.bin", 0x000000, 0x80000, CRC(2e561996) SHA1(982158481e5649f21d5c2816fdc80cb725ed1419))
	ROM_LOAD16_BYTE("sv1-data-l.bin", 0x000001, 0x80000, CRC(495fb8dd) SHA1(813d1da4109652008d72b3bdb03032efc5c0c2d5))

	ROM_REGION32_BE(0x400000, REGION_USER2, ROMREGION_ERASE00) /* 24bit signed point data */
	ROM_LOAD32_BYTE("sv1-pt0-h.bin", 0x000001, 0x80000, CRC(3be21115) SHA1(c9f30353c1216f64199f87cd34e787efd728e739)) /* most significant */
	ROM_LOAD32_BYTE("sv1-pt0-u.bin", 0x000002, 0x80000, CRC(4aacfc42) SHA1(f0e179e057183b41744ca429764f44306f0ce9bf))
	ROM_LOAD32_BYTE("sv1-pt0-l.bin", 0x000003, 0x80000, CRC(6a4dddff) SHA1(9ed182d21d328c6a684ee6658a9dfcf3f3dd8646)) /* least significant */

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("sv1-voi0.bin", 0x000000, 0x80000, CRC(7f61bbcf) SHA1(b3b7e66e24d9cb16ebd139237c1e51f5d60c1585))
	ROM_LOAD("sv1-voi1.bin", 0x080000, 0x80000, CRC(c732e66c) SHA1(14e75dd9bea4055f85eb2bcbf69cf6695a3f7ec4))
	ROM_LOAD("sv1-voi2.bin", 0x100000, 0x80000, CRC(51076298) SHA1(ec52c9ae3029118f3ea3732948d6de28f5fba561))
	ROM_LOAD("sv1-voi3.bin", 0x180000, 0x80000, CRC(33085ff3) SHA1(0a30b91618c250a5e7bd896a8ceeb3d16da178a9))

	ROM_REGION(0x2000, REGION_USER4, 0) /* default settings, including calibration */
	ROM_LOAD("solvalou.nv", 0x0000, 0x2000, CRC(21ecc33a) SHA1(52d99fba450f15c639abc232f52ecff872a47438))
ROM_END

ROM_START(aircomb)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* Master */
	ROM_LOAD16_BYTE("ac2-mpr-u.3j", 0x000000, 0x80000, CRC(a7133f85) SHA1(9f1c99dd503f1fc81096170fd272e33ae8a7de2f))
	ROM_LOAD16_BYTE("ac2-mpr-l.1j", 0x000001, 0x80000, CRC(520a52e6) SHA1(74306e02abfe08aa1afbf325b74dbc0840c3ad3a))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* Slave */
	ROM_LOAD16_BYTE("ac2-spr-u.6c", 0x000000, 0x20000, CRC(42aca956) SHA1(10ea2400bb4d5b2d805e2de43ca0e0f54597f660))
	ROM_LOAD16_BYTE("ac2-spr-l.4c", 0x000001, 0x20000, CRC(3e15fa19) SHA1(65dbb33ab6b3c06c793613348ebb7b110b8bba0d))

	ROM_REGION(0x030000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("ac1-snd0.8j", 0x00c000, 0x004000, CRC(5c1fb84b) SHA1(20e4d81289dbe58ffcfc947251a6ff1cc1e36436))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	C65_MCU
	C67_BIOS

	ROM_REGION(0x400000, REGION_GFX1, ROMREGION_DISPOSE) /* sprites */
	ROM_LOAD("ac2-obj0.5s", 0x000000, 0x80000, CRC(8327ff22) SHA1(16f6022dedb7a74590898bc8ed3e8a97993c4635))
	ROM_LOAD("ac2-obj4.4s", 0x080000, 0x80000, CRC(e433e344) SHA1(98ade550cf066fcb5c09fa905f441a1464d4d625))
	ROM_LOAD("ac2-obj1.5x", 0x100000, 0x80000, CRC(43af566d) SHA1(99f0d9f005e28040f5cc10de2198893946a31d09))
	ROM_LOAD("ac2-obj5.4x", 0x180000, 0x80000, CRC(ecb19199) SHA1(8e0aa1bc1141c4b09576ab08970d0c7629560643))
	ROM_LOAD("ac2-obj2.3s", 0x200000, 0x80000, CRC(dafbf489) SHA1(c53ccb3e1b4a6a660bd28c8abe52ccc3f85d111f))
	ROM_LOAD("ac2-obj6.2s", 0x280000, 0x80000, CRC(24cc3f36) SHA1(e50af176eb3034c9cab7613ca614f5cc2c62f95e))
	ROM_LOAD("ac2-obj3.3x", 0x300000, 0x80000, CRC(bd555a1d) SHA1(96e432b30da6f5f7ccb768c516b1f7186bc0d4c9))
	ROM_LOAD("ac2-obj7.2x", 0x380000, 0x80000, CRC(d561fbe3) SHA1(a23976e10bddf74d4a6b292f044dfd0affbab101))

	ROM_REGION16_BE(0x200000, REGION_USER1, 0) /* data (collision), edata */
	ROM_LOAD16_BYTE("ac1-data-u.3a", 0x000000, 0x80000, CRC(82320c71) SHA1(2be98d46853febb46e1cc728af2735c0e00ce303))
	ROM_LOAD16_BYTE("ac1-data-l.1a", 0x000001, 0x80000, CRC(fd7947d3) SHA1(2696eeae37de6d256e626cc3f3cea7b0f6eff60e))
	ROM_LOAD16_BYTE("ac1-edata1-u.3c", 0x100000, 0x80000, CRC(a9547509) SHA1(1bc663cec03b60ad968896bbc2546f02efda135e))
	ROM_LOAD16_BYTE("ac1-edata1-l.1c", 0x100001, 0x80000, CRC(a87087dd) SHA1(cd9b83a8f07886ab44e4ded68002b44338777e8c))

	ROM_REGION32_BE(0x400000, REGION_USER2, ROMREGION_ERASE00) /* 24bit signed point data */
	ROM_LOAD32_BYTE("ac1-poi-h.2f", 0x000001, 0x80000, CRC(573bbc3b) SHA1(371be12b915db6872049f18980c1b55544cfc445)) /* most significant */
	ROM_LOAD32_BYTE("ac1-poi-lu.2k", 0x000002, 0x80000, CRC(d99084b9) SHA1(c604d60a2162af7610e5ff7c1aa4195f7df82efe))
	ROM_LOAD32_BYTE("ac1-poi-ll.2n", 0x000003, 0x80000, CRC(abb32307) SHA1(8e936ba99479215dd33a951d81ec2b04020dfd62)) /* least significant */

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("ac1-voi0.12b", 0x000000, 0x80000, CRC(f427b119) SHA1(bd45bbe41c8be26d6c997fcdc226d080b416a2cf))
	ROM_LOAD("ac1-voi1.12c", 0x080000, 0x80000, CRC(c9490667) SHA1(4b6fbe635c32469870a8e6f82742be6a9d4918c9))
	ROM_LOAD("ac1-voi2.12d", 0x100000, 0x80000, CRC(1fcb51ba) SHA1(80fc815e5fad76d20c3795ab1d89b57d9abc3efd))
	ROM_LOAD("ac1-voi3.12e", 0x180000, 0x80000, CRC(cd202e06) SHA1(72a18f5ba402caefef14b8d1304f337eaaa3eb1d))

	ROM_REGION(0x0600, REGION_PLDS, ROMREGION_DISPOSE)
	ROM_LOAD("gal16v8a-3pdsp5.17d", 0x0000, 0x0117, CRC(799c1f26) SHA1(d28ed1b9fa78180c5a0b01a7198a2870137c7349))

	ROM_REGION(0x2000, REGION_USER4, 0) /* default settings, including calibration */
	ROM_LOAD("aircomb.nv", 0x0000, 0x2000, CRC(a97ea3e0) SHA1(95684bb7369c1cb1e2fa53c743d4f94b0080c6f5))
ROM_END

ROM_START(aircombj)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* Master */
	ROM_LOAD16_BYTE("ac1-mpr-u.3j", 0x000000, 0x80000, CRC(a4dec813) SHA1(2ee8b3492d30db4c841f695151880925a5e205e0))
	ROM_LOAD16_BYTE("ac1-mpr-l.1j", 0x000001, 0x80000, CRC(8577b6a2) SHA1(32194e392fbd051754be88eb8c90688c65c65d85))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* Slave */
	ROM_LOAD16_BYTE("ac1-spr-u.6c", 0x000000, 0x20000, CRC(5810e219) SHA1(c312ffd8324670897871b12d521779570dc0f580))
	ROM_LOAD16_BYTE("ac1-spr-l.4c", 0x000001, 0x20000, CRC(175a7d6c) SHA1(9e31dde6646cd9b6dcdbdb3f2326177508559e56))

	ROM_REGION(0x030000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("ac1-snd0.8j", 0x00c000, 0x004000, CRC(5c1fb84b) SHA1(20e4d81289dbe58ffcfc947251a6ff1cc1e36436))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	C65_MCU
	C67_BIOS

	ROM_REGION(0x400000, REGION_GFX1, ROMREGION_DISPOSE) /* sprites */
	ROM_LOAD("ac1-obj0.5s", 0x000000, 0x80000, CRC(d2310c6a) SHA1(9bb8fdfc2c232574777248f4959975f9a20e3105))
	ROM_LOAD("ac1-obj4.4s", 0x080000, 0x80000, CRC(0c93b478) SHA1(a92ffbcf04b64e0eee5bcf37008e247700641b25))
	ROM_LOAD("ac1-obj1.5x", 0x100000, 0x80000, CRC(f5783a77) SHA1(0be1815ceb4ce4fa7ab75ba588e090f20ee0cac9))
	ROM_LOAD("ac1-obj5.4x", 0x180000, 0x80000, CRC(476aed15) SHA1(0e53fdf02e8ffe7852a1fa8bd2f64d0e58f3dc09))
	ROM_LOAD("ac1-obj2.3s", 0x200000, 0x80000, CRC(01343d5c) SHA1(64171fed1d1f8682b3d70d3233ea017719f4cc63))
	ROM_LOAD("ac1-obj6.2s", 0x280000, 0x80000, CRC(c67607b1) SHA1(df64ea7920cf64271fe742d3d0a57f842ee61e8d))
	ROM_LOAD("ac1-obj3.3x", 0x300000, 0x80000, CRC(7717f52e) SHA1(be1df3f4d0fdcaa5d3c81a724e5eb9d14136c6f5))
	ROM_LOAD("ac1-obj7.2x", 0x380000, 0x80000, CRC(cfa9fe5f) SHA1(0da25663b89d653c87ed32d15f7c82f3035702ab))

	ROM_REGION16_BE(0x200000, REGION_USER1, 0) /* data (collision), edata */
	ROM_LOAD16_BYTE("ac1-data-u.3a", 0x000000, 0x80000, CRC(82320c71) SHA1(2be98d46853febb46e1cc728af2735c0e00ce303))
	ROM_LOAD16_BYTE("ac1-data-l.1a", 0x000001, 0x80000, CRC(fd7947d3) SHA1(2696eeae37de6d256e626cc3f3cea7b0f6eff60e))
	ROM_LOAD16_BYTE("ac1-edata1-u.3c", 0x100000, 0x80000, CRC(a9547509) SHA1(1bc663cec03b60ad968896bbc2546f02efda135e))
	ROM_LOAD16_BYTE("ac1-edata1-l.1c", 0x100001, 0x80000, CRC(a87087dd) SHA1(cd9b83a8f07886ab44e4ded68002b44338777e8c))

	ROM_REGION32_BE(0x400000, REGION_USER2, ROMREGION_ERASE00) /* 24bit signed point data */
	ROM_LOAD32_BYTE("ac1-poi-h.2f", 0x000001, 0x80000, CRC(573bbc3b) SHA1(371be12b915db6872049f18980c1b55544cfc445)) /* most significant */
	ROM_LOAD32_BYTE("ac1-poi-lu.2k", 0x000002, 0x80000, CRC(d99084b9) SHA1(c604d60a2162af7610e5ff7c1aa4195f7df82efe))
	ROM_LOAD32_BYTE("ac1-poi-ll.2n", 0x000003, 0x80000, CRC(abb32307) SHA1(8e936ba99479215dd33a951d81ec2b04020dfd62)) /* least significant */

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("ac1-voi0.12b", 0x000000, 0x80000, CRC(f427b119) SHA1(bd45bbe41c8be26d6c997fcdc226d080b416a2cf))
	ROM_LOAD("ac1-voi1.12c", 0x080000, 0x80000, CRC(c9490667) SHA1(4b6fbe635c32469870a8e6f82742be6a9d4918c9))
	ROM_LOAD("ac1-voi2.12d", 0x100000, 0x80000, CRC(1fcb51ba) SHA1(80fc815e5fad76d20c3795ab1d89b57d9abc3efd))
	ROM_LOAD("ac1-voi3.12e", 0x180000, 0x80000, CRC(cd202e06) SHA1(72a18f5ba402caefef14b8d1304f337eaaa3eb1d))

	ROM_REGION(0x0600, REGION_PLDS, ROMREGION_DISPOSE)
	ROM_LOAD("gal16v8a-3pdsp5.17d", 0x0000, 0x0117, CRC(799c1f26) SHA1(d28ed1b9fa78180c5a0b01a7198a2870137c7349))

	ROM_REGION(0x2000, REGION_USER4, 0) /* default settings, including calibration */
	ROM_LOAD("aircombj.nv", 0x0000, 0x2000, CRC(56c71c83) SHA1(83dfcf4e3232f78e3807e9d3e862aa5446444165))
ROM_END

ROM_START(cybsled)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* Master */
	ROM_LOAD16_BYTE("cy2-mpr-u.3j", 0x000000, 0x80000, CRC(b35a72bc) SHA1(d9bc5b8f0bc30510fca8fc57eeb67e5ca0e4c67f))
	ROM_LOAD16_BYTE("cy2-mpr-l.1j", 0x000001, 0x80000, CRC(c4a25919) SHA1(52f6947102001376e37730ace16283141b13fee7))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* Slave */
	ROM_LOAD16_BYTE("cy2-spr-u.6c", 0x000000, 0x80000, CRC(575a422d) SHA1(cad97742da1e2baf47ac110fadef5544b3a30cc7))
	ROM_LOAD16_BYTE("cy2-spr-l.4c", 0x000001, 0x80000, CRC(4066291a) SHA1(6ebbc11a68f66ec1e6d2e6ee857e8c599691e289))

	ROM_REGION(0x030000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("cy1-snd0.8j", 0x00c000, 0x004000, CRC(3dddf83b) SHA1(e16119cbef176b6f8f8ace773fcbc201e987823f))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	C65_MCU
	C67_BIOS

	ROM_REGION(0x400000, REGION_GFX1, ROMREGION_DISPOSE) /* sprites */
	ROM_LOAD("cy1-obj0.5s", 0x000000, 0x80000, CRC(5ae542d5) SHA1(99b1a3ed476da4a97cb864538909d7b831f0fd3b))
	ROM_LOAD("cy1-obj4.4s", 0x080000, 0x80000, CRC(57904076) SHA1(b1dc0d99543bc4b9584b37ffc12c6ebc59e30e3b))
	ROM_LOAD("cy1-obj1.5x", 0x100000, 0x80000, CRC(4aae3eff) SHA1(c80240bd2f4228a0261a14adb6b10560b31b5aa0))
	ROM_LOAD("cy1-obj5.4x", 0x180000, 0x80000, CRC(0e11ca47) SHA1(076a9a4cfddbee2d8aaa06110333090d8fdbefeb))
	ROM_LOAD("cy1-obj2.3s", 0x200000, 0x80000, CRC(d64ec4c3) SHA1(0bed1cafc21ed8cef3850fb81e30076977086eb0))
	ROM_LOAD("cy1-obj6.2s", 0x280000, 0x80000, CRC(7748b485) SHA1(adb4da419a6cdbefd0fef182d866a3479be379af))
	ROM_LOAD("cy1-obj3.3x", 0x300000, 0x80000, CRC(3d1f7168) SHA1(392dddcc79fe61dcc6514a91ac27b5e36825d8b7))
	ROM_LOAD("cy1-obj7.2x", 0x380000, 0x80000, CRC(b6eb6ad2) SHA1(85a660c5e44012491be7d4e783cce6ba12c135cb))

	ROM_REGION16_BE(0x200000, REGION_USER1, 0) /* data, edata */
	ROM_LOAD16_BYTE("cy1-data-u.3a", 0x000000, 0x80000, CRC(570da15d) SHA1(9ebe756f10756c079a92fb522332e9e52ff715c3))
	ROM_LOAD16_BYTE("cy1-data-l.1a", 0x000001, 0x80000, CRC(9cf96f9e) SHA1(91783f48b93e03c778c6641ca8fb419c13b0d3c5))
	ROM_LOAD16_BYTE("cy1-edata0-u.3b", 0x100000, 0x80000, CRC(77452533) SHA1(48fc199bcc1beb23c714eebd9b09b153c980170b))
	ROM_LOAD16_BYTE("cy1-edata0-l.1b", 0x100001, 0x80000, CRC(e812e290) SHA1(719e0a026ae8ef63d0d0269b67669ea9b4d950dd))

	ROM_REGION32_BE(0x400000, REGION_USER2, ROMREGION_ERASE00) /* 24bit signed point data */
	ROM_LOAD32_BYTE("cy1-poi-h1.2f", 0x000001, 0x80000, CRC(eaf8bac3) SHA1(7a2caf6672af158b4a23ce4626342d1f17d1a4e4)) /* most significant */
	ROM_LOAD32_BYTE("cy1-poi-lu1.2k", 0x000002, 0x80000, CRC(c544a8dc) SHA1(4cce5f2ab3519b4aa7edbdd15b2d79a7fdcade3c))
	ROM_LOAD32_BYTE("cy1-poi-ll1.2n", 0x000003, 0x80000, CRC(30acb99b) SHA1(a28dcb3e5405f166644f6353a903c1143ee268f1)) /* least significant */
	ROM_LOAD32_BYTE("cy1-poi-h2.2j", 0x200001, 0x80000, CRC(4079f342) SHA1(fa36aed1abbda54a42f29b183007474580870319))
	ROM_LOAD32_BYTE("cy1-poi-lu2.2l", 0x200002, 0x80000, CRC(61d816d4) SHA1(7991957b910d32530151abc7f469fcf1de62d8f3))
	ROM_LOAD32_BYTE("cy1-poi-ll2.2p", 0x200003, 0x80000, CRC(faf09158) SHA1(b56ebed6012362b1d599c396a43e90a1e4d9dc38))

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("cy1-voi0.12b", 0x000000, 0x80000, CRC(99d7ce46) SHA1(b75f4055c3ce847daabfacda22df14e3f80c4fb9))
	ROM_LOAD("cy1-voi1.12c", 0x080000, 0x80000, CRC(2b335f06) SHA1(2b2cd407c34388b56496f84a414daa153780b098))
	ROM_LOAD("cy1-voi2.12d", 0x100000, 0x80000, CRC(10cd15f0) SHA1(9b721654ed97a13287373c1b2854ac9aeddc271f))
	ROM_LOAD("cy1-voi3.12e", 0x180000, 0x80000, CRC(c902b4a4) SHA1(816357ec1a02a7ebf817ac1182e9c50ce5ca71f6))

	ROM_REGION(0x2000, REGION_USER4, 0) /* default settings, including calibration */
	ROM_LOAD("cybsled.nv", 0x0000, 0x2000, CRC(aa18bf9e) SHA1(3712d4d20e5f5f1c920e3f1f6a00101e874662d0))
ROM_END

ROM_START(cybsleda)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* Master */
	ROM_LOAD16_BYTE("cy1-mpr-u.3j", 0x000000, 0x80000, CRC(cc5a2e83) SHA1(b794051b2c351e9ca43351603845e4e563f6740f))
	ROM_LOAD16_BYTE("cy1-mpr-l.1j", 0x000001, 0x80000, CRC(f7ee8b48) SHA1(6d36eb3dba9cf7f5f5e1a26c156e77a2dad3f257))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* Slave */
	ROM_LOAD16_BYTE("cy1-spr-u.6c", 0x000000, 0x80000, CRC(28dd707b) SHA1(11297ceae4fe78d170785a5cf9ad77833bbe7fff))
	ROM_LOAD16_BYTE("cy1-spr-l.4c", 0x000001, 0x80000, CRC(437029de) SHA1(3d275a2b0ce6909e77e657c371bd22597ea9d398))

	ROM_REGION(0x030000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("cy1-snd0.8j", 0x00c000, 0x004000, CRC(3dddf83b) SHA1(e16119cbef176b6f8f8ace773fcbc201e987823f))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	C65_MCU
	C67_BIOS

	ROM_REGION(0x400000, REGION_GFX1, ROMREGION_DISPOSE) /* sprites */
	ROM_LOAD("cy1-obj0.5s", 0x000000, 0x80000, CRC(5ae542d5) SHA1(99b1a3ed476da4a97cb864538909d7b831f0fd3b))
	ROM_LOAD("cy1-obj4.4s", 0x080000, 0x80000, CRC(57904076) SHA1(b1dc0d99543bc4b9584b37ffc12c6ebc59e30e3b))
	ROM_LOAD("cy1-obj1.5x", 0x100000, 0x80000, CRC(4aae3eff) SHA1(c80240bd2f4228a0261a14adb6b10560b31b5aa0))
	ROM_LOAD("cy1-obj5.4x", 0x180000, 0x80000, CRC(0e11ca47) SHA1(076a9a4cfddbee2d8aaa06110333090d8fdbefeb))
	ROM_LOAD("cy1-obj2.3s", 0x200000, 0x80000, CRC(d64ec4c3) SHA1(0bed1cafc21ed8cef3850fb81e30076977086eb0))
	ROM_LOAD("cy1-obj6.2s", 0x280000, 0x80000, CRC(7748b485) SHA1(adb4da419a6cdbefd0fef182d866a3479be379af))
	ROM_LOAD("cy1-obj3.3x", 0x300000, 0x80000, CRC(3d1f7168) SHA1(392dddcc79fe61dcc6514a91ac27b5e36825d8b7))
	ROM_LOAD("cy1-obj7.2x", 0x380000, 0x80000, CRC(b6eb6ad2) SHA1(85a660c5e44012491be7d4e783cce6ba12c135cb))

	ROM_REGION16_BE(0x200000, REGION_USER1, 0) /* data, edata */
	ROM_LOAD16_BYTE("cy1-data-u.3a", 0x000000, 0x80000, CRC(570da15d) SHA1(9ebe756f10756c079a92fb522332e9e52ff715c3))
	ROM_LOAD16_BYTE("cy1-data-l.1a", 0x000001, 0x80000, CRC(9cf96f9e) SHA1(91783f48b93e03c778c6641ca8fb419c13b0d3c5))
	ROM_LOAD16_BYTE("cy1-edata0-u.3b", 0x100000, 0x80000, CRC(77452533) SHA1(48fc199bcc1beb23c714eebd9b09b153c980170b))
	ROM_LOAD16_BYTE("cy1-edata0-l.1b", 0x100001, 0x80000, CRC(e812e290) SHA1(719e0a026ae8ef63d0d0269b67669ea9b4d950dd))

	ROM_REGION32_BE(0x400000, REGION_USER2, ROMREGION_ERASE00) /* 24bit signed point data */
	ROM_LOAD32_BYTE("cy1-poi-h1.2f", 0x000001, 0x80000, CRC(eaf8bac3) SHA1(7a2caf6672af158b4a23ce4626342d1f17d1a4e4)) /* most significant */
	ROM_LOAD32_BYTE("cy1-poi-lu1.2k", 0x000002, 0x80000, CRC(c544a8dc) SHA1(4cce5f2ab3519b4aa7edbdd15b2d79a7fdcade3c))
	ROM_LOAD32_BYTE("cy1-poi-ll1.2n", 0x000003, 0x80000, CRC(30acb99b) SHA1(a28dcb3e5405f166644f6353a903c1143ee268f1)) /* least significant */
	ROM_LOAD32_BYTE("cy1-poi-h2.2j", 0x200001, 0x80000, CRC(4079f342) SHA1(fa36aed1abbda54a42f29b183007474580870319))
	ROM_LOAD32_BYTE("cy1-poi-lu2.2l", 0x200002, 0x80000, CRC(61d816d4) SHA1(7991957b910d32530151abc7f469fcf1de62d8f3))
	ROM_LOAD32_BYTE("cy1-poi-ll2.2p", 0x200003, 0x80000, CRC(faf09158) SHA1(b56ebed6012362b1d599c396a43e90a1e4d9dc38))

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("cy1-voi0.12b", 0x000000, 0x80000, CRC(99d7ce46) SHA1(b75f4055c3ce847daabfacda22df14e3f80c4fb9))
	ROM_LOAD("cy1-voi1.12c", 0x080000, 0x80000, CRC(2b335f06) SHA1(2b2cd407c34388b56496f84a414daa153780b098))
	ROM_LOAD("cy1-voi2.12d", 0x100000, 0x80000, CRC(10cd15f0) SHA1(9b721654ed97a13287373c1b2854ac9aeddc271f))
	ROM_LOAD("cy1-voi3.12e", 0x180000, 0x80000, CRC(c902b4a4) SHA1(816357ec1a02a7ebf817ac1182e9c50ce5ca71f6))

	ROM_REGION(0x2000, REGION_USER4, 0) /* default settings, including calibration */
	ROM_LOAD("cybsleda.nv", 0x0000, 0x2000, CRC(a73bb03e) SHA1(e074bfeae14178c867070e06f6690ed13115f5fa))
ROM_END

static void namcos21_c67_init(int game_type, int palettes)
{
	namcos2_gametype = game_type;
	num_palettes = palettes;
	penmask = (palettes == 0x20) ? 0x1f00 : 0x1e00;

	data_rom = (UINT16*)memory_region(REGION_USER1);
	ptrom24 = (const INT32*)memory_region(REGION_USER2);

	/* the RAM shared by the two 68000 is accessed by handlers, a RAM range would be private to each CPU */
	dspram16 = auto_malloc(0x10000);
	memset(dspram16, 0, 0x10000);
	paletteram16 = auto_malloc(0x20000);
	memset(paletteram16, 0, 0x20000);
	shared_ram = auto_malloc(0x10000);
	memset(shared_ram, 0, 0x10000);
	dpram = auto_malloc(0x800);
	memset(dpram, 0, 0x800);
	pointram = auto_malloc(PTRAM_SIZE);
	memset(pointram, 0, PTRAM_SIZE);
	master_dsp_pram = auto_malloc(0x4000 * sizeof(UINT16));
	memset(master_dsp_pram, 0, 0x4000 * sizeof(UINT16));
	slave_dsp_pram = auto_malloc(0x1000 * sizeof(UINT16));
	memset(slave_dsp_pram, 0, 0x1000 * sizeof(UINT16));
	memset(&dsp, 0, sizeof(dsp));
	memset(dsp.slave_output_buffer, 0xff, sizeof(dsp.slave_output_buffer));
	video_enable = 0;

	setup_dsps();

	state_save_register_global_pointer(dspram16, 0x10000 / 2);
	state_save_register_global_pointer(paletteram16, 0x20000 / 2);
	state_save_register_global_pointer(shared_ram, 0x10000 / 2);
	state_save_register_global_pointer(dpram, 0x800);
	state_save_register_global_pointer(pointram, PTRAM_SIZE);
	state_save_register_global_pointer(master_dsp_pram, 0x4000);
	state_save_register_global_pointer(slave_dsp_pram, 0x1000);
	state_save_register_global_array(dsp.master_port_data);
	state_save_register_global(dsp.master_source_address);
	state_save_register_global_array(dsp.master_ddraw_buffer);
	state_save_register_global(dsp.master_ddraw_size);
	state_save_register_global(dsp.master_finished);
	state_save_register_global_array(dsp.slave_input_buffer);
	state_save_register_global(dsp.slave_bytes_available);
	state_save_register_global(dsp.slave_bytes_advertised);
	state_save_register_global(dsp.slave_input_start);
	state_save_register_global_array(dsp.slave_output_buffer);
	state_save_register_global(dsp.slave_output_size);
	state_save_register_global(dsp.slave_active);
	state_save_register_global(dsp.pointram_idx);
	state_save_register_global(dsp.pointram_control);
	state_save_register_global(dsp.pointrom_idx);
	state_save_register_global(dsp.point_data);
	state_save_register_global(dsp.point_data_available);
	state_save_register_global_array(dsp.depthcue[0]);
	state_save_register_global_array(dsp.depthcue[1]);
	state_save_register_global(dsp.need_kickstart);
}

static DRIVER_INIT(starblad)
{
	namcos21_c67_init(NAMCOS21_STARBLADE, 0x10);
}

static DRIVER_INIT(solvalou)
{
	UINT16* mem = (UINT16*)memory_region(REGION_CPU1);

	namcos21_c67_init(NAMCOS21_SOLVALOU, 0x20);

	/* TODO: remove the ROM hack, the code waits forever on $200128 */
	mem[0x20ce4 / 2 + 1] = 0x0000;
}

static DRIVER_INIT(aircomb)
{
	namcos21_c67_init(NAMCOS21_AIRCOMBAT, 0x10);
}

static DRIVER_INIT(cybsled)
{
	namcos21_c67_init(NAMCOS21_CYBERSLED, 0x10);
}

/* YEAR, NAME, PARENT, MACHINE, INPUT, INIT, MONITOR, COMPANY, FULLNAME, FLAGS */
GAME(1991, starblad, 0, namcos21_c67, starblad, starblad, ROT0, "Namco", "Starblade (ST2, World)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1991, starbladj, starblad, namcos21_c67, starblad, starblad, ROT0, "Namco", "Starblade (ST1, Japan)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1991, solvalou, 0, namcos21_c67, solvalou, solvalou, ROT0, "Namco", "Solvalou (SV1, Japan)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1992, aircomb, 0, namcos21_c67, aircomb, aircomb, ROT0, "Namco", "Air Combat (AC2, US)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1992, aircombj, aircomb, namcos21_c67, aircomb, aircomb, ROT0, "Namco", "Air Combat (AC1, Japan)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1993, cybsled, 0, namcos21_c67, cybsled, cybsled, ROT0, "Namco", "Cyber Sled (CY2, World)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1993, cybsleda, cybsled, namcos21_c67, cybsled, cybsled, ROT0, "Namco", "Cyber Sled (CY1, World?)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)

