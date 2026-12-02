// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
    Flash ROM emulation

    Explicitly supports:
    Intel 28F016S5 (byte-wide)
    AMD/Fujitsu 29F016 (byte-wide)
    Sharp LH28F400 (word-wide)

    Flash ROMs use a standardized command set across manufacturers,
    so this emulation should work even for non-Intel and non-Sharp chips
    as long as the game doesn't query the maker ID.
*/

/*
    Differences from MAME:

    Only the 16-bit chips with the Intel command set used by the Taito
    G-NET, see intelfsh16.h. The words are kept in host order instead of
    big endian bytes. A block erase clears the block at once and reads
    busy in the status for the time of MAME (1 second for a 64KB block,
    0.3 / 0.6 seconds for the E28F400B boot / main blocks).
*/

#include <string.h>
#include "driver.h"
#include "state.h"
#include "intelfsh16.h"

enum
{
	FM_NORMAL = 0,		/* read array */
	FM_READID,
	FM_READSTATUS,
	FM_WRITEPART1,		/* next write: the word to program */
	FM_CLEARPART1,		/* next write: the erase confirm */
	FM_SETMASTER		/* next write: the master lock confirm */
};

struct intelfsh16_chip
{
	int type;
	UINT16 *data;
	UINT32 words;
	UINT8 maker_id;
	UINT16 device_id;
	UINT8 mode;
	UINT8 status;
	UINT8 master_lock;
	mame_timer *timer;
};

static struct intelfsh16_chip chips[ INTELFSH16_CHIPS_MAX ];

static void intelfsh16_erase_done( int chip )
{
	struct intelfsh16_chip *c = &chips[ chip ];

	if( c->mode == FM_READSTATUS )
		c->status = 0x80;
}

void intelfsh16_init( int chip, int type, UINT16 *data )
{
	struct intelfsh16_chip *c = &chips[ chip ];
	UINT32 bytes;

	memset( c, 0, sizeof( *c ) );
	c->type = type;
	switch( type )
	{
	case INTELFSH16_INTEL_E28F400B:
		bytes = 0x80000;
		c->maker_id = 0x89;		/* Intel */
		c->device_id = 0x4471;
		break;

	default:
	case INTELFSH16_INTEL_TE28F160:
		bytes = 0x200000;
		c->maker_id = 0xb0;		/* Sharp */
		c->device_id = 0xd0;
		break;
	}
	c->words = bytes / 2;
	c->data = data ? data : auto_malloc( bytes );
	memset( c->data, 0xff, bytes );
	c->mode = FM_NORMAL;
	c->status = 0x80;
	c->timer = timer_alloc( intelfsh16_erase_done );

	state_save_register_item_pointer( "intelfsh16", chip, c->data, c->words );
	state_save_register_item( "intelfsh16", chip, c->mode );
	state_save_register_item( "intelfsh16", chip, c->status );
	state_save_register_item( "intelfsh16", chip, c->master_lock );
}

UINT16 *intelfsh16_data( int chip )
{
	return chips[ chip ].data;
}

UINT32 intelfsh16_size( int chip )
{
	return chips[ chip ].words * 2;
}

void intelfsh16_reset( int chip )
{
	struct intelfsh16_chip *c = &chips[ chip ];

	/* a hardware reset ends any operation and goes back to read array */
	c->mode = FM_NORMAL;
	c->status = 0x80;
	timer_adjust( c->timer, TIME_NEVER, 0, 0 );
}

UINT16 intelfsh16_read( int chip, UINT32 offset )
{
	struct intelfsh16_chip *c = &chips[ chip ];

	switch( c->mode )
	{
	default:
	case FM_NORMAL:
		return c->data[ offset % c->words ];

	case FM_READSTATUS:
		return c->status;

	case FM_READID:
		switch( offset & 0xff )
		{
		case 0: return c->maker_id;
		case 1: return c->device_id;
		case 2: return 0;	/* block lock config */
		case 3: return c->master_lock;
		}
		return 0;
	}
}

static void intelfsh16_erase( int chip, UINT32 offset )
{
	struct intelfsh16_chip *c = &chips[ chip ];
	UINT32 base, size;
	double duration;

	if( c->type == INTELFSH16_INTEL_E28F400B )
	{
		/* 16KB boot block, 2 x 8KB parameter blocks, 96KB, then 128KB blocks */
		base = ( offset & 0x3ffff ) * 2;
		if( base < 0x4000 )
		{
			base = 0;
			size = 0x4000;
			duration = TIME_IN_MSEC( 300 );
		}
		else if( base < 0x8000 )
		{
			base &= 0x6000;
			size = 0x2000;
			duration = TIME_IN_MSEC( 300 );
		}
		else if( base < 0x20000 )
		{
			base = 0x8000;
			size = 0x18000;
			duration = TIME_IN_MSEC( 600 );
		}
		else
		{
			base &= 0x60000;
			size = 0x20000;
			duration = TIME_IN_MSEC( 600 );
		}
	}
	else
	{
		base = ( ( offset % c->words ) * 2 ) & ~0xffff;
		size = 0x10000;
		duration = TIME_IN_SEC( 1 );
	}
	memset( c->data + base / 2, 0xff, size );
	timer_adjust( c->timer, duration, chip, 0 );
}

void intelfsh16_write( int chip, UINT32 offset, UINT16 data )
{
	struct intelfsh16_chip *c = &chips[ chip ];

	switch( c->mode )
	{
	case FM_NORMAL:
	case FM_READSTATUS:
	case FM_READID:
		switch( data & 0xff )
		{
		case 0xf0:
		case 0xff:	/* read array */
			c->mode = FM_NORMAL;
			break;
		case 0x90:	/* read ID */
			c->mode = FM_READID;
			break;
		case 0x40:
		case 0x10:	/* program */
			c->mode = FM_WRITEPART1;
			break;
		case 0x50:	/* clear status */
			c->status = 0x80;
			c->mode = FM_READSTATUS;
			break;
		case 0x20:	/* block erase */
			c->mode = FM_CLEARPART1;
			break;
		case 0x60:	/* set master lock */
			c->mode = FM_SETMASTER;
			break;
		case 0x70:	/* read status */
			c->mode = FM_READSTATUS;
			break;
		default:
			logerror( "intelfsh16 %d: unknown command %02x\n", chip, data & 0xff );
			break;
		}
		break;

	case FM_WRITEPART1:
		c->data[ offset % c->words ] = data;
		c->status = 0x80;
		c->mode = FM_READSTATUS;
		break;

	case FM_CLEARPART1:
		if( ( data & 0xff ) == 0xd0 )
		{
			intelfsh16_erase( chip, offset );
			/* busy until the erase time has passed */
			c->status = 0x00;
			c->mode = FM_READSTATUS;
		}
		else
			logerror( "intelfsh16 %d: unexpected %02x in block erase\n", chip, data & 0xff );
		break;

	case FM_SETMASTER:
		switch( data & 0xff )
		{
		case 0xf1:
			c->master_lock = 1;
			break;
		case 0xd0:
			c->master_lock = 0;
			break;
		default:
			logerror( "intelfsh16 %d: unexpected %02x in set master lock\n", chip, data & 0xff );
			break;
		}
		c->mode = FM_READSTATUS;
		break;
	}
}

void intelfsh16_nvram_load( int chip, mame_file *file )
{
	struct intelfsh16_chip *c = &chips[ chip ];

	mame_fread_lsbfirst( file, c->data, c->words * 2 );
}

void intelfsh16_nvram_save( int chip, mame_file *file )
{
	struct intelfsh16_chip *c = &chips[ chip ];

	mame_fwrite_lsbfirst( file, c->data, c->words * 2 );
}
