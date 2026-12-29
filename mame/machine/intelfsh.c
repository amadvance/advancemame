// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Flash ROM emulation
 *
 * Explicitly supports:
 * Intel 28F016S5 (byte-wide)
 * AMD/Fujitsu 29F016 (byte-wide)
 * Sharp LH28F400 (word-wide)
 *
 * Flash ROMs use a standardized command set accross manufacturers,
 * so this emulation should work even for non-Intel and non-Sharp chips
 * as long as the game doesn't query the maker ID.
 */

/*
 * Differences from MAME:
 * The legacy flash interface supports AMD 29F032 in Smashing Drive, and AMD
 * 29LV160DT in byte mode, with its commands at 0xaaa and 0x555, in dkmb.
 * A byte-wide flash can be stored as the 64-bit words of a big-endian bus,
 * so the CPU can also run code from its array; its NVRAM file keeps the
 * byte order of the chip.
 * The save states can leave out the array of a flash that the game never
 * writes.
 */

#include "driver.h"
#include "intelfsh.h"

enum {
	FM_NORMAL, /* normal read/write */
	FM_READID, /* read ID */
	FM_READSTATUS, /* read status */
	FM_WRITEPART1, /* first half of programming, awaiting second */
	FM_CLEARPART1, /* first half of clear, awaiting second */
	FM_SETMASTER, /* first half of set master lock, awaiting on/off */
	FM_READAMDID1, /* part 1 of alt ID sequence */
	FM_READAMDID2, /* part 2 of alt ID sequence */
	FM_READAMDID3, /* part 3 of alt ID sequence */
	FM_ERASEAMD1, /* part 1 of AMD erase sequence */
	FM_ERASEAMD2, /* part 2 of AMD erase sequence */
	FM_ERASEAMD3, /* part 3 of AMD erase sequence */
	FM_BYTEPROGRAM,
	FM_BUFFER_COUNT,
	FM_BUFFER_DATA,
};

struct flash_chip {
	int type;
	int size;
	int bits;
	INT32 flash_mode;
	INT32 flash_master_lock;
	int device_id;
	int maker_id;
	void* flash_memory;
	UINT16 buffer[16];
	UINT32 buffer_start;
	UINT8 buffer_count, buffer_used;
	UINT8 status;
	UINT32 byte_xor; /* address XOR of the array bytes, for the 64-bit big-endian layout */
};

static struct flash_chip chips[FLASH_CHIPS_MAX];

/**
 * The address of the first cycle of a command: 0x555, or 0xaaa in the byte
 * mode of the 16-bit AMD chips.
 */
INLINE int intelflash_amd_command(const struct flash_chip* c, UINT32 address)
{
	if (c->type == FLASH_AMD_29LV160DT)
		return (address & 0xfff) == 0xaaa;
	return (address & (c->type == FLASH_AMD_29F032 ? 0x7ff : 0xfff)) == 0x555;
}

/**
 * The address of the second unlock cycle: 0x2aa, or 0x555 in byte mode.
 */
INLINE int intelflash_amd_unlock(const struct flash_chip* c, UINT32 address)
{
	if (c->type == FLASH_AMD_29LV160DT)
		return (address & 0xfff) == 0x555;
	return (address & (c->type == FLASH_AMD_29F032 ? 0x7ff : 0xffff)) == 0x2aa;
}

void* intelflash_getmemptr(int chip)
{
	struct flash_chip* c;
	if (chip >= FLASH_CHIPS_MAX) {
		logerror("intelflash_init: invalid chip %d\n", chip);
		return 0;
	}
	c = &chips[ chip ];

	return c->flash_memory;
}

void intelflash_reset(int chip)
{
	chips[chip].flash_mode = FM_NORMAL;
	chips[chip].status = 0x80;
}

static void intelflash_setup(int chip, int type, void* data, int save_data)
{
	struct flash_chip* c;
	if (chip >= FLASH_CHIPS_MAX) {
		logerror("intelflash_init: invalid chip %d\n", chip);
		return;
	}
	c = &chips[ chip ];

	c->type = type;
	switch (c->type) {
	case FLASH_INTEL_28F016S5 :
		c->bits = 8;
		c->size = 0x200000;
		c->maker_id = 0x89;
		c->device_id = 0xaa;
		break;
	case FLASH_SHARP_LH28F400 :
		c->bits = 16;
		c->size = 0x80000;
		c->maker_id = 0xb0;
		c->device_id = 0xed;
		break;
	case FLASH_FUJITSU_29F016A :
		c->bits = 8;
		c->size = 0x200000;
		c->maker_id = 0x04;
		c->device_id = 0xad;
		break;
	case FLASH_INTEL_E28F008SA :
		c->bits = 8;
		c->size = 0x100000;
		c->maker_id = 0x89;
		c->device_id = 0xa2;
		break;
	case FLASH_INTEL_28F640J5 :
		c->bits = 16;
		c->size = 0x800000;
		c->maker_id = 0x89;
		c->device_id = 0x15;
		break;
	case FLASH_INTEL_TE28F160 :
		c->bits = 16;
		c->size = 0x200000;
		c->maker_id = 0xb0;
		c->device_id = 0xd0;
		break;
	case FLASH_AMD_29F032 :
		c->bits = 8;
		c->size = 0x400000;
		c->maker_id = 0x01;
		c->device_id = 0x41;
		break;
	case FLASH_MACRONIX_29L001MC :
		c->bits = 8;
		c->size = 0x20000;
		c->maker_id = 0xc2;
		c->device_id = 0x51;
		break;
	case FLASH_AMD_29LV160DT :
		c->bits = 8;
		c->size = 0x200000;
		c->maker_id = 0x01;
		c->device_id = 0xc4;
		break;
	}
	if (data == NULL) {
		data = auto_malloc(c->size);
		memset(data, 0xff, c->size);
	}

	intelflash_reset(chip);
	c->flash_master_lock = 0;
	c->flash_memory = data;
	c->byte_xor = 0;

	state_save_register_item("intelfsh", chip, c->flash_mode);
	state_save_register_item("intelfsh", chip, c->flash_master_lock);
	if (save_data)
		state_save_register_memory("intelfsh", chip, "flash_memory", c->flash_memory, c->bits / 8, c->size / (c->bits / 8));
	if (type == FLASH_INTEL_28F640J5) {
		state_save_register_item_array("intelfsh", chip, c->buffer);
		state_save_register_item("intelfsh", chip, c->buffer_start);
		state_save_register_item("intelfsh", chip, c->buffer_count);
		state_save_register_item("intelfsh", chip, c->buffer_used);
		state_save_register_item("intelfsh", chip, c->status);
	}
}

void intelflash_init(int chip, int type, void* data)
{
	intelflash_setup(chip, type, data, 1);
}

/**
 * Initialize a flash whose array has always the content of the ROMs, so it
 * is not stored in the save states.
 */
void intelflash_init_rom(int chip, int type, void* data)
{
	intelflash_setup(chip, type, data, 0);
}

UINT32 intelflash_read(int chip, UINT32 address)
{
	UINT32 data = 0;
	struct flash_chip* c;
	if (chip >= FLASH_CHIPS_MAX) {
		logerror("intelflash_read: invalid chip %d\n", chip);
		return 0;
	}
	c = &chips[ chip ];
	if (c->type == FLASH_INTEL_28F640J5)
		address &= 0x3fffff;

	switch (c->flash_mode) {
	default :
	case FM_NORMAL :
		switch (c->bits) {
		case 8 :
		{
			UINT8* flash_memory = c->flash_memory;
			data = flash_memory[ address ^ c->byte_xor ];
		}
		break;
		case 16 :
		{
			UINT16* flash_memory = c->flash_memory;
			data = flash_memory[ address ];
		}
		break;
		}
		break;
	case FM_BUFFER_COUNT :
		data = 0x80;
		break;
	case FM_BUFFER_DATA :
	case FM_READSTATUS :
		data = c->status;
		break;
	case FM_READAMDID3 :
		/* in byte mode A-1 is the low address bit, the device code is at 2 */
		if (c->type == FLASH_AMD_29LV160DT) {
			switch (address & 0xff) {
			case 0 : data = c->maker_id; break;
			case 2 : data = c->device_id; break;
			}
			break;
		}
		/* DDR and baseball require Intel 29F016, fishing requires 280F16 */
		switch (address) {
		case 0 : data = c->maker_id; break;
		case 1 : data = c->device_id; break;
		case 2 : data = 0; break;
		}
		break;
	case FM_READID :
		switch (address) {
		case 0 : /* maker ID */
			data = c->maker_id;
			break;
		case 1 : /* chip ID */
			data = c->device_id;
			break;
		case 2 : /* block lock config */
			data = 0; /* we don't support this yet */
			break;
		case 3 : /* master lock config */
			if (c->flash_master_lock) {
				data = 1;
			} else {
				data = 0;
			}
			break;
		}
		break;
	}

	return data;
}

/**
 * Read an eight-byte bus word from a byte-wide flash.
 */
UINT64 intelflash_read8_64le(int chip, UINT32 address, UINT64 mem_mask)
{
	const struct flash_chip* c = &chips[chip];
	UINT64 result = 0;
	unsigned lane;

	/*
	 * In array mode the bus can read all lanes at once. Command modes
	 * still go through the flash state machine for each selected byte.
	 */
	if (c->flash_mode == FM_NORMAL) {
		const UINT8* memory = c->flash_memory;
		memcpy(&result, memory + address, sizeof(result));
		return LITTLE_ENDIANIZE_INT64(result) & ~mem_mask;
	}

	for (lane = 0; lane < 8; lane++)
		if (!(mem_mask & (U64(0xff) << (lane * 8))))
			result |= (UINT64)intelflash_read(chip, address + lane) << (lane * 8);
	return result;
}

/**
 * Initialize a byte-wide flash whose array is stored as the 64-bit words of
 * a big-endian bus, as in a ROMREGION_64BIT | ROMREGION_BE region.
 */
void intelflash_init_64be(int chip, int type, void* data)
{
	intelflash_init(chip, type, data);
	chips[chip].byte_xor = BYTE8_XOR_BE(0);
}

/**
 * Read an eight-byte word of a big-endian bus from a flash initialized by
 * intelflash_init_64be.
 */
UINT64 intelflash_read8_64be(int chip, UINT32 address, UINT64 mem_mask)
{
	const struct flash_chip* c = &chips[chip];
	UINT64 result = 0;
	unsigned lane;

	/* in array mode the bus word is a host word of the array */
	if (c->flash_mode == FM_NORMAL)
		return *(const UINT64*)((const UINT8*)c->flash_memory + address);

	for (lane = 0; lane < 8; ++lane) {
		unsigned shift = 56 - lane * 8;
		if (!(mem_mask & (U64(0xff) << shift)))
			result |= (UINT64)intelflash_read(chip, address + lane) << shift;
	}
	return result;
}

/**
 * Write the selected bytes of an eight-byte word of a big-endian bus.
 */
void intelflash_write8_64be(int chip, UINT32 address, UINT64 data, UINT64 mem_mask)
{
	unsigned lane;

	for (lane = 0; lane < 8; ++lane) {
		unsigned shift = 56 - lane * 8;
		if (!(mem_mask & (U64(0xff) << shift)))
			intelflash_write(chip, address + lane, (data >> shift) & 0xff);
	}
}

void intelflash_write(int chip, UINT32 address, UINT32 data)
{
	struct flash_chip* c;
	if (chip >= FLASH_CHIPS_MAX) {
		logerror("intelflash_write: invalid chip %d\n", chip);
		return;
	}
	c = &chips[ chip ];
	if (c->type == FLASH_INTEL_28F640J5)
		address &= 0x3fffff;

	switch (c->flash_mode) {
	case FM_NORMAL :
	case FM_READSTATUS :
	case FM_READID :
	case FM_READAMDID3 :
		switch (data & 0xff) {
		case 0xf0 :
		case 0xff : /* reset chip mode */
			c->flash_mode = FM_NORMAL;
			break;
		case 0x90 : /* read ID */
			c->flash_mode = FM_READID;
			break;
		case 0x40 :
		case 0x10 : /* program */
			c->flash_mode = FM_WRITEPART1;
			break;
		case 0xe8 :
			if (c->type == FLASH_INTEL_28F640J5)
				c->flash_mode = FM_BUFFER_COUNT;
			break;
		case 0x50 : /* clear status reg */
			c->status = 0x80;
			c->flash_mode = FM_READSTATUS;
			break;
		case 0x20 : /* block erase */
			c->flash_mode = FM_CLEARPART1;
			break;
		case 0x60 : /* set master lock */
			c->flash_mode = FM_SETMASTER;
			break;
		case 0x70 : /* read status */
			c->flash_mode = FM_READSTATUS;
			break;
		case 0xaa : /* AMD ID select part 1 */
			if (intelflash_amd_command(c, address)) {
				c->flash_mode = FM_READAMDID1;
			}
			break;
		default :
			logerror("Unknown flash mode byte %x\n", data & 0xff);
			break;
		}
		break;
	case FM_READAMDID1 :
		if (intelflash_amd_unlock(c, address) && (data & 0xff) == 0x55) {
			c->flash_mode = FM_READAMDID2;
		} else {
			c->flash_mode = FM_NORMAL;
		}
		break;
	case FM_READAMDID2 :
		if (intelflash_amd_command(c, address) && (data & 0xff) == 0x90) {
			c->flash_mode = FM_READAMDID3;
		} else if (intelflash_amd_command(c, address) && (data & 0xff) == 0x80) {
			c->flash_mode = FM_ERASEAMD1;
		} else if (intelflash_amd_command(c, address) && (data & 0xff) == 0xa0) {
			c->flash_mode = FM_BYTEPROGRAM;
		} else if (intelflash_amd_command(c, address) && (data & 0xff) == 0xf0) {
			c->flash_mode = FM_NORMAL;
		} else {
			c->flash_mode = FM_NORMAL;
		}
		break;
	case FM_ERASEAMD1 :
		if (intelflash_amd_command(c, address) && (data & 0xff) == 0xaa) {
			c->flash_mode = FM_ERASEAMD2;
		}
		break;
	case FM_ERASEAMD2 :
		if (intelflash_amd_unlock(c, address) && (data & 0xff) == 0x55) {
			c->flash_mode = FM_ERASEAMD3;
		}
		break;
	case FM_ERASEAMD3 :
		if (intelflash_amd_command(c, address) && (data & 0xff) == 0x10) {
			/* chip erase */
			memset(c->flash_memory, 0xff, c->size);
			c->flash_mode = FM_NORMAL;
		} else if ((data & 0xff) == 0x30) {
			/*
			 * sector erase
			 * clear the 64k block containing the current address to all 0xffs
			 */
			switch (c->bits) {
			case 8 :
			{
				UINT8* flash_memory = c->flash_memory;
				memset(&flash_memory[ address & ~0xffff ], 0xff, 64 * 1024);
			}
			break;
			case 16 :
			{
				UINT16* flash_memory = c->flash_memory;
				memset(&flash_memory[ address & ~0x7fff ], 0xff, 64 * 1024);
			}
			break;
			}
			c->flash_mode = FM_NORMAL;
		}
		break;
	case FM_BYTEPROGRAM :
		switch (c->bits) {
		case 8 :
		{
			UINT8* flash_memory = c->flash_memory;
			if (c->type == FLASH_AMD_29F032 || c->type == FLASH_AMD_29LV160DT)
				flash_memory[address ^ c->byte_xor] &= data;
			else
				flash_memory[address] = data;
		}
		break;
		}
		c->flash_mode = FM_NORMAL;
		break;
	case FM_BUFFER_COUNT :
		c->buffer_count = MIN(data, 15) + 1;
		c->buffer_used = 0;
		c->status = 0x80;
		c->flash_mode = FM_BUFFER_DATA;
		break;
	case FM_BUFFER_DATA :
		if (c->buffer_used < c->buffer_count) {
			if (c->buffer_used == 0)
				c->buffer_start = address;
			if (address == c->buffer_start + c->buffer_used)
				c->buffer[c->buffer_used++] = data;
			else {
				c->status = 0x30;
				c->flash_mode = FM_READSTATUS;
			}
		} else {
			if ((data & 0xff) == 0xd0) {
				UINT16* mem = c->flash_memory;
				unsigned i;
				for ( i = 0; i < c->buffer_count; i++ )
					mem[c->buffer_start + i] &= c->buffer[i];
			} else
				c->status = 0x30;
			c->flash_mode = FM_READSTATUS;
		}
		break;
	case FM_WRITEPART1 :
		switch (c->bits) {
		case 8 :
		{
			UINT8* flash_memory = c->flash_memory;
			flash_memory[ address ^ c->byte_xor ] = data;
		}
		break;
		case 16 :
		{
			UINT16* flash_memory = c->flash_memory;
			if (c->type == FLASH_INTEL_28F640J5)
				flash_memory[ address ] &= data;
			else
				flash_memory[ address ] = data;
		}
		break;
		}
		c->status = 0x80;
		c->flash_mode = FM_READSTATUS;
		break;
	case FM_CLEARPART1 :
		if ((data & 0xff) == 0xd0) {
			/* clear the 64k block containing the current address to all 0xffs */
			switch (c->bits) {
			case 8 :
			{
				UINT8* flash_memory = c->flash_memory;
				memset(&flash_memory[ address & ~0xffff ], 0xff, 64 * 1024);
			}
			break;
			case 16 :
			{
				UINT16* flash_memory = c->flash_memory;
				memset(&flash_memory[ address & ~0x7fff ], 0xff, 64 * 1024);
			}
			break;
			}
			c->flash_mode = FM_READSTATUS;
			break;
		}
		break;
	case FM_SETMASTER :
		switch (data & 0xff) {
		case 0xf1 :
			c->flash_master_lock = 1;
			break;
		case 0xd0 :
			c->flash_master_lock = 0;
			break;
		}
		c->flash_mode = FM_NORMAL;
		break;
	}
}

void nvram_handler_intelflash(int chip, mame_file* file, int read_or_write)
{
	struct flash_chip* c;
	if (chip >= FLASH_CHIPS_MAX) {
		logerror("intelflash_nvram: invalid chip %d\n", chip);
		return;
	}
	c = &chips[ chip ];

	switch (c->bits) {
	case 8 :
		if (c->byte_xor) {
			/* the file keeps the byte order of the chip, independent of the host */
			UINT8* memory = c->flash_memory;
			UINT8* buffer;
			int i;

			if (!read_or_write && !file)
				break;
			buffer = malloc_or_die(c->size);
			if (read_or_write) {
				for (i = 0; i < c->size; ++i)
					buffer[i] = memory[i ^ c->byte_xor];
				mame_fwrite(file, buffer, c->size);
			} else if (mame_fread(file, buffer, c->size) == c->size) {
				for (i = 0; i < c->size; ++i)
					memory[i ^ c->byte_xor] = buffer[i];
			}
			free(buffer);
		} else if (read_or_write) {
			mame_fwrite(file, c->flash_memory, c->size);
		} else if (file) {
			mame_fread(file, c->flash_memory, c->size);
		}
		break;
	case 16 :
		if (read_or_write) {
			mame_fwrite_lsbfirst(file, c->flash_memory, c->size);
		} else if (file) {
			mame_fread_lsbfirst(file, c->flash_memory, c->size);
		}
		break;
	}
}

