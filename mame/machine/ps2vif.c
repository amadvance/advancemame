// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 interfaces of the vector units, and of the graphics synthesizer.
 *
 * All the transfers, the microprograms and the drawing commands are completed
 * immediately. A transfer stops only if it needs an action of the main CPU.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device. It's derived from the Play! emulator.
 */

#include "ps2vu.h"

#include <stdint.h>

/*
 * Graphics interface.
 *
 * It has three paths: the VU1, the VIF1 and the main memory. Each one has its own
 * state, because a path is never interrupted by the others in the middle of a packet.
 */

#define GIF_CTRL 0x10003000
#define GIF_MODE 0x10003010
#define GIF_STAT 0x10003020

#define GIF_FIFO_SIZE 16

enum {
	GIF_PACKED,
	GIF_REGLIST,
	GIF_IMAGE
};

struct gif_path {
	UINT32 loop; /* remaining loops */
	UINT32 last; /* end of the packet after the loops */
	UINT32 format;
	UINT32 count; /* registers in a loop */
	UINT32 index; /* next register */
	UINT32 q;
	UINT64 list; /* registers, with the next one in the low bits */
	UINT64 list_start;
};

static struct {
	struct gif_path path[3];
	UINT32 mode; /* bit 0 to mask the path 3 */
	UINT32 masked; /* by the VIF */
	UINT32 single; /* if only a packet of the path 3 is allowed */
	UINT32 fifo_count;
	r5900_quad fifo[GIF_FIFO_SIZE];
} gif;

static void gif_tag(struct gif_path* p, const r5900_quad* tag)
{
	p->loop = tag->w[0] & 0x7fff;
	p->last = (tag->w[0] >> 15) & 1;
	p->format = (tag->w[1] >> 26) & 3;
	p->count = tag->w[1] >> 28;
	if (!p->count)
		p->count = 16;
	p->index = 0;
	p->list = tag->d[1];
	p->list_start = tag->d[1];
	p->q = 0x3f800000;

	if (p->format == GIF_PACKED && (tag->w[1] & 0x4000))
		ps2_gs_register(GS_REG_PRIM, (tag->w[1] >> 15) & 0x7ff);
}

static inline void gif_next(struct gif_path* p)
{
	p->list >>= 4;
	if (++p->index == p->count) {
		p->index = 0;
		p->list = p->list_start;
		--p->loop;
	}
}

static UINT32 gif_packed(struct gif_path* p, const r5900_quad* data, UINT32 qwc, int wait)
{
	UINT32 n;

	for (n = 0; n < qwc && p->loop; ++n, ++data) {
		UINT32 r = p->list & 0xf;

		switch (r) {
		case 0x0 :
			ps2_gs_register(GS_REG_PRIM, data->w[0] & 0x7ff);
			break;
		case 0x1 :
			ps2_gs_register(GS_REG_RGBAQ, (data->w[0] & 0xff) | ((data->w[1] & 0xff) << 8)
				| ((data->w[2] & 0xff) << 16) | (data->w[3] << 24) | ((UINT64)p->q << 32));
			break;
		case 0x2 :
			p->q = data->w[2];
			ps2_gs_register(GS_REG_ST, data->d[0]);
			break;
		case 0x3 :
			ps2_gs_register(GS_REG_UV, (data->w[0] & 0x3fff) | ((data->w[1] & 0x3fff) << 16));
			break;
		case 0x4 :
			ps2_gs_register((data->w[3] & 0x8000) ? GS_REG_XYZF3 : GS_REG_XYZF2,
				(data->w[0] & 0xffff) | (data->w[1] << 16)
				| ((UINT64)(((data->w[2] >> 4) & 0xffffff) | ((data->w[3] & 0xff0) << 20)) << 32));
			break;
		case 0x5 :
			ps2_gs_register((data->w[3] & 0x8000) ? GS_REG_XYZ3 : GS_REG_XYZ2,
				(data->w[0] & 0xffff) | (data->w[1] << 16) | ((UINT64)data->w[2] << 32));
			break;
		case 0xa :
			ps2_gs_register(GS_REG_FOG, (UINT64)((data->w[3] >> 4) & 0xff) << 56);
			break;
		case 0xe :
			/* the main CPU has to acknowledge the previous signal */
			if ((data->w[2] & 0x7f) == GS_REG_SIGNAL && wait && ps2_gs_signal_pending())
				return n;
			ps2_gs_register(data->w[2] & 0x7f, data->d[0]);
			break;
		case 0xf :
			break;
		default :
			ps2_gs_register(r, data->d[0]);
			break;
		}

		gif_next(p);
	}

	return n;
}

static UINT32 gif_reglist(struct gif_path* p, const r5900_quad* data, UINT32 qwc)
{
	UINT32 n;
	int half;

	for (n = 0; n < qwc && p->loop; ++n, ++data) {
		for (half = 0; half < 2 && p->loop; ++half) {
			UINT32 r = p->list & 0xf;
			/* the last two are not allowed here */
			if (r < 0xe)
				ps2_gs_register(r, data->d[half]);
			gif_next(p);
		}
	}

	return n;
}

/**
 * Process the data up to the end of a packet.
 * Return the number of quadwords processed.
 */
static UINT32 gif_process(struct gif_path* p, const r5900_quad* data, UINT32 qwc, int* end)
{
	/* the VU1 cannot be stopped */
	int wait = p != &gif.path[0];
	UINT32 n = 0;

	*end = 0;
	while (1) {
		UINT32 run;

		if (p->loop == 0) {
			if (p->last) {
				p->last = 0;
				*end = 1;
				break;
			}
			if (n == qwc)
				break;
			gif_tag(p, data + n);
			++n;
			continue;
		}
		if (n == qwc)
			break;

		switch (p->format) {
		case GIF_PACKED :
			run = gif_packed(p, data + n, qwc - n, wait);
			if (run == 0)
				return n;
			break;
		case GIF_REGLIST :
			run = gif_reglist(p, data + n, qwc - n);
			break;
		default :
			run = MIN(p->loop, qwc - n);
			ps2_gs_image_write(data + n, run);
			p->loop -= run;
			break;
		}
		n += run;
	}

	return n;
}

void ps2_gif_path1(const r5900_quad* memory, UINT32 address)
{
	struct gif_path* p = &gif.path[0];
	UINT32 qwc = ps2_vu[1].memory_mask + 1;
	int end;

	/* the data wraps, but only one time */
	gif_process(p, memory + address, qwc - address, &end);
	if (!end)
		gif_process(p, memory, address, &end);
	if (!end) {
		logerror("ps2gif: Packet without end at %04x\n", address);
		memset(p, 0, sizeof(*p));
	}
}

static UINT32 gif_path2(const r5900_quad* data, UINT32 qwc)
{
	UINT32 n = 0;
	int end;

	do {
		n += gif_process(&gif.path[1], data + n, qwc - n, &end);
	} while (end && n < qwc);

	return n;
}

int ps2_gif_parallel;

static int path3_masked(void)
{
	return gif.masked || (gif.mode & 1);
}

static UINT32 path3_process(const r5900_quad* data, UINT32 qwc)
{
	struct gif_path* p = &gif.path[2];
	UINT32 n = 0;
	int end;

	while (n < qwc) {
		/* the mask is checked only at the start of a packet */
		if (p->loop == 0 && !p->last && (path3_masked() || gif.single == 2))
			break;
		n += gif_process(p, data + n, qwc - n, &end);
		if (!end)
			break;
		if (gif.single)
			gif.single = 2;
	}

	return n;
}

static void path3_drain(void)
{
	UINT32 n;

	if (gif.fifo_count) {
		n = path3_process(gif.fifo, gif.fifo_count);
		gif.fifo_count -= n;
		memmove(gif.fifo, gif.fifo + n, gif.fifo_count * sizeof(gif.fifo[0]));
	}
}

UINT32 ps2_gif_path3(r5900_quad* data, UINT32 qwc, int from_memory, int tag)
{
	UINT32 n = 0;

	/* the DMA tag is never transferred to this device */
	if (tag)
		return qwc;

	path3_drain();
	if (!gif.fifo_count)
		n = path3_process(data, qwc);
	/* the small transfers end also if the path is stopped */
	while (n < qwc && gif.fifo_count < GIF_FIFO_SIZE)
		gif.fifo[gif.fifo_count++] = data[n++];

	return n;
}

static void path3_resume(void)
{
	path3_drain();
	ps2_dma_resume(PS2_DMA_GIF);
}

/**
 * Mask of the path 3 controlled by the VIF1. It's used to synchronize the upload of the
 * textures: when unmasked, only one packet is processed before the next command.
 */
static void path3_mask(int masked)
{
	int unmasking = gif.masked && !masked;

	gif.masked = masked;
	if (unmasking) {
		/* without a running VIF1 nothing ends the wait for the next command */
		gif.single = ps2_dma_active(PS2_DMA_VIF1);
		path3_resume();
	}
}

void ps2_gif_flush(void)
{
	if (gif.single && !gif.masked) {
		gif.single = 0;
		path3_resume();
	}
}

UINT32 ps2_gif_read(UINT32 address)
{
	UINT32 data = 0;

	if (address == GIF_STAT) {
		if (gif.mode & 1)
			data |= 0x1;
		if (gif.masked)
			data |= 0x2;
		data |= gif.mode & 0x4;
		if (gif.fifo_count) {
			data |= gif.fifo_count << 24;
			data |= 0x20; /* path 3 interrupted */
		} else if (path3_masked()) {
			/* a full FIFO is expected by some games */
			data |= 16 << 24;
		}
		if (ps2_gs_read(0x12001040) & 1)
			data |= 0x1000;
	}

	return data;
}

void ps2_gif_write(UINT32 address, UINT32 data)
{
	switch (address) {
	case GIF_CTRL :
		if (data & 1) {
			memset(gif.path, 0, sizeof(gif.path));
			gif.fifo_count = 0;
		}
		break;
	case GIF_MODE :
	{
		int masked = path3_masked();
		gif.mode = data & 5;
		if (masked && !path3_masked())
			path3_resume();
		break;
	}
	}
}

/*
 * Vector interfaces.
 */

#define STAT_VEW 0x00000004
#define STAT_VGW 0x00000008
#define STAT_MRK 0x00000040
#define STAT_DBF 0x00000080
#define STAT_VSS 0x00000100
#define STAT_VFS 0x00000200
#define STAT_VIS 0x00000400
#define STAT_INT 0x00000800
#define STAT_ER0 0x00001000
#define STAT_ER1 0x00002000
#define STAT_FDR 0x00800000
#define STAT_FQC_FULL 0x10000000
#define STAT_STOP (STAT_VSS | STAT_VFS | STAT_VIS)

/* registers, by the bits 4-8 of the address */
enum {
	VIF_STAT = 0x00,
	VIF_FBRST = 0x01,
	VIF_ERR = 0x02,
	VIF_MARK = 0x03,
	VIF_CYCLE = 0x04,
	VIF_MODE = 0x05,
	VIF_NUM = 0x06,
	VIF_MASK = 0x07,
	VIF_CODE = 0x08,
	VIF_ITOPS = 0x09,
	VIF_BASE = 0x0a,
	VIF_OFST = 0x0b,
	VIF_TOPS = 0x0c,
	VIF_ITOP = 0x0d,
	VIF_TOP = 0x0e,
	VIF_ROW = 0x10,
	VIF_COL = 0x14,
	VIF_REGISTER_MAX = 0x18
};

struct vif {
	UINT32 r[VIF_REGISTER_MAX];
	UINT32 left; /* words needed to complete the command */
	UINT32 skip; /* words already processed in the first quadword */
	UINT32 address; /* next address to write, in the unit of the command */
	UINT32 count; /* vectors still to unpack */
	UINT32 cycle; /* position in the write cycle */
	UINT32 carry_size; /* in bytes */
	r5900_quad carry[2]; /* incomplete data */
	r5900_quad last; /* last vector unpacked */
};

static struct vif vif[2];

/* size in bytes of the vectors, 0 if not valid */
static const UINT8 unpack_size[16] = {
	4, 2, 1, 0, 8, 4, 2, 0, 12, 6, 3, 0, 16, 8, 4, 2
};

#define COMMAND(v) (((v)->r[VIF_CODE] >> 24) & 0x7f)

static inline void unpack_read(UINT32 type, int zero_extend, const UINT8* data, r5900_quad* target)
{
	const UINT16* h = (const UINT16*)data;
	const UINT32* w = (const UINT32*)data;
	UINT32 n;

#define EXTEND16(x) (zero_extend ? (UINT32)(x) : (UINT32)(INT16)(x))
#define EXTEND8(x) (zero_extend ? (UINT32)(x) : (UINT32)(INT8)(x))

	switch (type) {
	case 0x0 :
		for (n = 0; n < 4; ++n)
			target->w[n] = w[0];
		break;
	case 0x1 :
		for (n = 0; n < 4; ++n)
			target->w[n] = EXTEND16(h[0]);
		break;
	case 0x2 :
		for (n = 0; n < 4; ++n)
			target->w[n] = EXTEND8(data[0]);
		break;
	case 0x4 :
		/* the missing components are not defined, but the hardware repeats the others */
		target->w[0] = target->w[2] = w[0];
		target->w[1] = target->w[3] = w[1];
		break;
	case 0x5 :
		target->w[0] = target->w[2] = EXTEND16(h[0]);
		target->w[1] = target->w[3] = EXTEND16(h[1]);
		break;
	case 0x6 :
		target->w[0] = target->w[2] = EXTEND8(data[0]);
		target->w[1] = target->w[3] = EXTEND8(data[1]);
		break;
	case 0x8 :
		for (n = 0; n < 3; ++n)
			target->w[n] = w[n];
		target->w[3] = 0;
		break;
	case 0x9 :
		for (n = 0; n < 3; ++n)
			target->w[n] = EXTEND16(h[n]);
		target->w[3] = 0;
		break;
	case 0xa :
		for (n = 0; n < 3; ++n)
			target->w[n] = EXTEND8(data[n]);
		target->w[3] = 0;
		break;
	case 0xc :
		memcpy(target, data, 16);
		break;
	case 0xd :
		for (n = 0; n < 4; ++n)
			target->w[n] = EXTEND16(h[n]);
		break;
	case 0xe :
		for (n = 0; n < 4; ++n)
			target->w[n] = EXTEND8(data[n]);
		break;
	case 0xf :
		target->w[0] = (h[0] & 0x1f) << 3;
		target->w[1] = ((h[0] >> 5) & 0x1f) << 3;
		target->w[2] = ((h[0] >> 10) & 0x1f) << 3;
		target->w[3] = (h[0] >> 15) << 7;
		break;
	}
}

/**
 * Write a vector in the memory of the VU, and move to the next one.
 */
static inline void unpack_write(struct vif* v, struct ps2_vu* vu)
{
	r5900_quad* target = (r5900_quad*)vu->memory + (v->address & vu->memory_mask);
	UINT32 cl = v->r[VIF_CYCLE] & 0xff;
	UINT32 wl = (v->r[VIF_CYCLE] >> 8) & 0xff;
	UINT32 mode = COMMAND(v) == 0x6f ? 0 : v->r[VIF_MODE] & 3;
	int masked = COMMAND(v) & 0x10;

	if (!masked && !mode) {
		*target = v->last;
	} else {
		UINT32 mask = masked ? v->r[VIF_MASK] >> (MIN(v->cycle, 3) * 8) : 0;
		int n;

		for (n = 0; n < 4; ++n, mask >>= 2) {
			switch (mask & 3) {
			case 0 :
				if (mode) {
					UINT32 value = v->last.w[n] + v->r[VIF_ROW + n];
					if (mode == 2)
						v->r[VIF_ROW + n] = value;
					target->w[n] = value;
				} else {
					target->w[n] = v->last.w[n];
				}
				break;
			case 1 :
				target->w[n] = v->r[VIF_ROW + n];
				break;
			case 2 :
				target->w[n] = v->r[VIF_COL + MIN(v->cycle, 3)];
				break;
			}
		}
	}

	++v->address;
	--v->count;
	if (++v->cycle == wl) {
		v->cycle = 0;
		if (cl > wl)
			v->address += cl - wl;
	}
}

/**
 * Write the vectors not present in the data.
 */
static inline void unpack_fill(struct vif* v, struct ps2_vu* vu)
{
	UINT32 cl = v->r[VIF_CYCLE] & 0xff;
	UINT32 wl = (v->r[VIF_CYCLE] >> 8) & 0xff;

	if (cl < wl) {
		while (v->count && v->cycle >= cl)
			unpack_write(v, vu);
	}
}

static void unpack_start(struct vif* v, int unit)
{
	UINT32 code = v->r[VIF_CODE];
	UINT32 cl = v->r[VIF_CYCLE] & 0xff;
	UINT32 wl = (v->r[VIF_CYCLE] >> 8) & 0xff;
	UINT32 needed;

	v->count = (code >> 16) & 0xff;
	if (!v->count)
		v->count = 256;
	v->cycle = 0;
	v->address = code & 0x3ff;
	if (unit && (code & 0x8000))
		v->address += v->r[VIF_TOPS];

	needed = v->count;
	if (cl < wl)
		needed = v->count / wl * cl + MIN(v->count % wl, cl);
	v->left = (needed * unpack_size[(code >> 24) & 0xf] + 3) / 4;
	if (!v->left)
		unpack_fill(v, &ps2_vu[unit]);
}

/**
 * Unpack vectors without any mask, mode or fill. The type is constant to specialize the
 * loop for each one.
 */
static inline __attribute__((always_inline)) const UINT8* unpack_run(struct vif* v, struct ps2_vu* vu, UINT32 type, int zero_extend, const UINT8* input, UINT32 count)
{
	r5900_quad* memory = (r5900_quad*)vu->memory;
	UINT32 cl = v->r[VIF_CYCLE] & 0xff;
	UINT32 wl = (v->r[VIF_CYCLE] >> 8) & 0xff;
	UINT32 address = v->address;
	UINT32 cycle = v->cycle;
	UINT32 size = unpack_size[type];

	v->count -= count;
	while (count) {
		unpack_read(type, zero_extend, input, &memory[address & vu->memory_mask]);
		input += size;
		++address;
		if (++cycle == wl) {
			cycle = 0;
			address += cl - wl;
		}
		--count;
	}
	v->address = address;
	v->cycle = cycle;

	return input;
}

static const UINT8* unpack_fast(struct vif* v, struct ps2_vu* vu, UINT32 type, int zero_extend, const UINT8* input, UINT32 count)
{
#define RUN(type) case type : return zero_extend ? unpack_run(v, vu, type, 1, input, count) : unpack_run(v, vu, type, 0, input, count);
	switch (type) {
	RUN(0x0)
	RUN(0x1)
	RUN(0x2)
	RUN(0x4)
	RUN(0x5)
	RUN(0x6)
	RUN(0x8)
	RUN(0x9)
	RUN(0xa)
	RUN(0xc)
	RUN(0xd)
	RUN(0xe)
	default :
		RUN(0xf)
	}
#undef RUN
}

static void unpack_data(struct vif* v, int unit, const UINT32* data, UINT32 words)
{
	struct ps2_vu* vu = &ps2_vu[unit];
	const UINT8* input = (const UINT8*)data;
	UINT32 available = words * 4;
	UINT32 type = COMMAND(v) & 0xf;
	UINT32 size = unpack_size[type];
	int zero_extend = v->r[VIF_CODE] & 0x4000;

	if (!v->carry_size && !(COMMAND(v) & 0x10) && (type == 0xf || !(v->r[VIF_MODE] & 3))
		&& (v->r[VIF_CYCLE] & 0xff) >= ((v->r[VIF_CYCLE] >> 8) & 0xff)) {
		const UINT8* end = unpack_fast(v, vu, type, zero_extend, input, MIN(v->count, available / size));
		available -= end - input;
		input = end;
	}

	while (v->count && v->carry_size + available >= size) {
		if (v->carry_size) {
			UINT32 missing = size - v->carry_size;
			memcpy(v->carry[0].b + v->carry_size, input, missing);
			input += missing;
			available -= missing;
			v->carry_size = 0;
			unpack_read(type, zero_extend, v->carry[0].b, &v->last);
		} else {
			unpack_read(type, zero_extend, input, &v->last);
			input += size;
			available -= size;
		}
		unpack_write(v, vu);
		unpack_fill(v, vu);
	}

	if (words == v->left) {
		/* the padding is ignored */
		v->carry_size = 0;
	} else {
		memcpy(v->carry[0].b + v->carry_size, input, available);
		v->carry_size += available;
	}
}

/**
 * Start a microprogram.
 */
static void vif_start(struct vif* v, int unit, UINT32 address)
{
	struct ps2_vu* vu = &ps2_vu[unit];

	/* it's running only if something goes wrong */
	ps2_vu_continue(unit);

	v->r[VIF_ITOP] = v->r[VIF_ITOPS];
	vu->s.itop = v->r[VIF_ITOP];
	if (unit) {
		if (ps2_gif_parallel)
			ps2_dma_resume(PS2_DMA_GIF);
		v->r[VIF_TOP] = v->r[VIF_TOPS];
		vu->s.top = v->r[VIF_TOP];
		if (v->r[VIF_STAT] & STAT_DBF)
			v->r[VIF_TOPS] = v->r[VIF_BASE];
		else
			v->r[VIF_TOPS] = (v->r[VIF_BASE] + v->r[VIF_OFST]) & 0x3ff;
		v->r[VIF_STAT] ^= STAT_DBF;
	}

	ps2_vu_start(unit, address);
}

/**
 * End of a command, with all its data.
 */
static void vif_end(struct vif* v, int unit)
{
	if (v->r[VIF_CODE] & 0x80000000) {
		if (!(v->r[VIF_ERR] & 1)) {
			v->r[VIF_STAT] |= STAT_INT;
			/* the mark doesn't stop the transfer */
			if (COMMAND(v) != 0x07)
				v->r[VIF_STAT] |= STAT_VIS;
			ps2_intc_assert(PS2_INTC_VIF0 + unit);
		}
	}
}

static void vif_command(struct vif* v, int unit, UINT32 code)
{
	UINT32 immediate = code & 0xffff;
	UINT32 number = (code >> 16) & 0xff;

	v->r[VIF_CODE] = code;
	v->r[VIF_NUM] = number;
	v->left = 0;

	switch (COMMAND(v)) {
	case 0x00 : /* NOP */
		break;
	case 0x01 : /* STCYCL */
		v->r[VIF_CYCLE] = immediate;
		break;
	case 0x02 : /* OFFSET */
		v->r[VIF_OFST] = immediate & 0x3ff;
		v->r[VIF_STAT] &= ~STAT_DBF;
		v->r[VIF_TOPS] = v->r[VIF_BASE];
		break;
	case 0x03 : /* BASE */
		v->r[VIF_BASE] = immediate & 0x3ff;
		break;
	case 0x04 : /* ITOP */
		v->r[VIF_ITOPS] = immediate & 0x3ff;
		break;
	case 0x05 : /* STMOD */
		v->r[VIF_MODE] = immediate & 3;
		break;
	case 0x06 : /* MSKPATH3 */
		if (unit)
			path3_mask(immediate & 0x8000);
		break;
	case 0x07 : /* MARK */
		v->r[VIF_MARK] = immediate;
		v->r[VIF_STAT] |= STAT_MRK;
		break;
	case 0x10 : /* FLUSHE */
	case 0x11 : /* FLUSH */
		break;
	case 0x13 : /* FLUSHA */
		if (unit)
			ps2_gif_flush();
		break;
	case 0x14 : /* MSCAL */
	case 0x15 : /* MSCALF */
		vif_start(v, unit, immediate * 8);
		break;
	case 0x17 : /* MSCNT */
		vif_start(v, unit, ps2_vu[unit].s.pc);
		break;
	case 0x20 : /* STMASK */
		v->left = 1;
		break;
	case 0x30 : /* STROW */
	case 0x31 : /* STCOL */
		v->left = 4;
		break;
	case 0x4a : /* MPG */
		ps2_vu_continue(unit);
		v->address = immediate * 8;
		v->left = (number ? number : 256) * 2;
		break;
	case 0x50 : /* DIRECT */
	case 0x51 : /* DIRECTHL */
		v->left = (immediate ? immediate : 65536) * 4;
		break;
	default :
		if (COMMAND(v) >= 0x60 && unpack_size[COMMAND(v) & 0xf]) {
			unpack_start(v, unit);
		} else {
			logerror("ps2vif: Unknown command %08x in the VIF%d\n", code, unit);
			if (!(v->r[VIF_ERR] & 4))
				v->r[VIF_STAT] |= STAT_ER1 | STAT_VIS;
		}
		break;
	}

	if (!v->left)
		vif_end(v, unit);
}

/**
 * Process the data of a command. Return the words processed, less than
 * the requested ones if the GIF is stopped.
 */
static UINT32 vif_data(struct vif* v, int unit, const UINT32* data, UINT32 words)
{
	struct ps2_vu* vu = &ps2_vu[unit];
	UINT32 command = COMMAND(v);
	UINT32 i;

	switch (command) {
	case 0x20 :
		v->r[VIF_MASK] = data[0];
		break;
	case 0x30 :
		for (i = 0; i < words; ++i)
			v->r[VIF_ROW + 4 - v->left + i] = data[i];
		break;
	case 0x31 :
		for (i = 0; i < words; ++i)
			v->r[VIF_COL + 4 - v->left + i] = data[i];
		break;
	case 0x4a :
		for (i = 0; i < words; ++i)
			*(UINT32*)(vu->micro + ((v->address + i * 4) & vu->micro_mask)) = data[i];
		ps2_vu_invalidate(unit, v->address, words * 4);
		v->address += words * 4;
		break;
	case 0x50 :
	case 0x51 :
		/* usually the data is aligned, because it follows a DMA tag */
		if (!v->carry_size && words >= 4 && ((uintptr_t)data & 15) == 0) {
			UINT32 qwc = words / 4;
			UINT32 n = gif_path2((const r5900_quad*)data, qwc);
			if (n < qwc)
				v->r[VIF_STAT] |= STAT_VGW;
			return n * 4;
		}
		for (i = 0; i < words; ++i) {
			v->carry[0].w[v->carry_size / 4] = data[i];
			if (v->carry_size == 12) {
				if (!gif_path2(&v->carry[0], 1)) {
					v->r[VIF_STAT] |= STAT_VGW;
					return i;
				}
				v->carry_size = 0;
				return i + 1;
			}
			v->carry_size += 4;
		}
		break;
	default :
		unpack_data(v, unit, data, words);
		break;
	}

	return words;
}

UINT32 ps2_vif_receive(int unit, r5900_quad* data, UINT32 qwc, int tag)
{
	struct vif* v = &vif[unit];
	const UINT32* words = data->w;
	UINT32 total = qwc * 4;
	UINT32 position = v->skip;

	/* only the upper half of the tag is transferred */
	if (tag && position < 2)
		position = 2;

	while (position < total && !(v->r[VIF_STAT] & (STAT_STOP | STAT_VGW))) {
		if (!v->left) {
			vif_command(v, unit, words[position]);
			++position;
		} else {
			UINT32 n = vif_data(v, unit, words + position, MIN(v->left, total - position));
			position += n;
			v->left -= n;
			if (!v->left)
				vif_end(v, unit);
		}
	}

	v->skip = position & 3;

	return position / 4;
}

static UINT32 vif0_dma(r5900_quad* data, UINT32 qwc, int from_memory, int tag)
{
	return ps2_vif_receive(0, data, qwc, tag);
}

static UINT32 vif1_dma(r5900_quad* data, UINT32 qwc, int from_memory, int tag)
{
	if (!from_memory) {
		ps2_gs_image_read(data, qwc);
		return qwc;
	}

	return ps2_vif_receive(1, data, qwc, tag);
}

void ps2_vif_fifo_read(r5900_quad* data)
{
	ps2_gs_image_read(data, 1);
}

static void vif_resume(int unit)
{
	vif[unit].r[VIF_STAT] &= ~STAT_VGW;
	ps2_dma_resume(PS2_DMA_VIF0 + unit);
}

void ps2_gif_signal(void)
{
	vif_resume(1);
	path3_resume();
}

UINT32 ps2_vif_read(UINT32 address)
{
	struct vif* v = &vif[(address >> 10) & 1];
	UINT32 n = (address >> 4) & 0x3f;

	if (n >= VIF_REGISTER_MAX || n == VIF_FBRST)
		return 0;
	if (n == VIF_STAT) {
		UINT32 data = v->r[VIF_STAT];
		if (v->left)
			data |= 1; /* waiting for the data */
		if (data & STAT_FDR)
			data |= STAT_FQC_FULL; /* the image read from the GS is always ready */
		return data;
	}

	return v->r[n];
}

void ps2_vif_write(UINT32 address, UINT32 data)
{
	int unit = (address >> 10) & 1;
	struct vif* v = &vif[unit];

	switch ((address >> 4) & 0x3f) {
	case VIF_STAT :
		v->r[VIF_STAT] = (v->r[VIF_STAT] & ~STAT_FDR) | (data & STAT_FDR);
		break;
	case VIF_FBRST :
		if (data & 1) {
			memset(v, 0, sizeof(*v));
			if (unit) {
				path3_mask(0);
				ps2_gif_flush();
			}
		}
		if (data & 2)
			v->r[VIF_STAT] |= STAT_VFS;
		if (data & 4)
			v->r[VIF_STAT] |= STAT_VSS;
		if (data & 8) {
			v->r[VIF_STAT] &= ~(STAT_STOP | STAT_INT | STAT_ER0 | STAT_ER1);
			vif_resume(unit);
		}
		break;
	case VIF_ERR :
		v->r[VIF_ERR] = data & 7;
		break;
	case VIF_MARK :
		v->r[VIF_MARK] = data & 0xffff;
		v->r[VIF_STAT] &= ~STAT_MRK;
		break;
	}
}

void ps2_vif_reset(void)
{
	memset(vif, 0, sizeof(vif));
	memset(&gif, 0, sizeof(gif));
	ps2_vu_reset();
}

void ps2_vif_init(void)
{
	UINT32* vif_state = (UINT32*)vif;
	UINT32* gif_state = (UINT32*)&gif;

	ps2_vu_init();
	ps2_dma_set_receive(PS2_DMA_VIF0, vif0_dma);
	ps2_dma_set_receive(PS2_DMA_VIF1, vif1_dma);
	ps2_dma_set_receive(PS2_DMA_GIF, ps2_gif_path3);

	state_save_register_item_pointer("ps2vif", 0, vif_state, sizeof(vif) / 4);
	state_save_register_item_pointer("ps2vif", 0, gif_state, sizeof(gif) / 4);
}

