// license:BSD-3-Clause
// copyright-holders:smf
/*
 * DS2401
 *
 * Dallas Semiconductor
 * Silicon Serial Number
 *
 */

/*
 * Differences from MAME:
 * - C interface with a fixed number of chips instead of a device.
 * - The serial number is taken from the pointer given to ds2401_init().
 */

#include "driver.h"
#include "state.h"
#include "machine/ds2401.h"

struct ds2401_chip
{
	int state;
	int bit;
	int byte;
	int shift;
	int rx;
	int tx;
	UINT8 *data;
	mame_timer *timer;
	mame_timer *reset_timer;
};

#define SIZE_DATA ( 8 )

#define STATE_IDLE ( 0 )
#define STATE_RESET ( 1 )
#define STATE_RESET1 ( 2 )
#define STATE_RESET2 ( 3 )
#define STATE_COMMAND ( 4 )
#define STATE_READROM ( 5 )

#define COMMAND_READROM ( 0x33 )
#define COMMAND_READROM_COMPAT ( 0x0f )

#define T_SAMP TIME_IN_USEC( 30 )
#define T_RDV TIME_IN_USEC( 30 )
#define T_RSTL TIME_IN_USEC( 480 )
#define T_PDH TIME_IN_USEC( 30 )
#define T_PDL TIME_IN_USEC( 120 )

static struct ds2401_chip ds2401[ DS2401_MAXCHIP ];

static void ds2401_reset( int which )
{
	struct ds2401_chip *c = &ds2401[ which ];

	c->state = STATE_RESET;
	timer_adjust( c->reset_timer, TIME_NEVER, which, 0 );
}

static void ds2401_tick( int which )
{
	struct ds2401_chip *c = &ds2401[ which ];

	switch( c->state )
	{
	case STATE_RESET1:
		c->tx = 0;
		c->state = STATE_RESET2;
		timer_adjust( c->timer, T_PDL, which, 0 );
		break;
	case STATE_RESET2:
		c->tx = 1;
		c->bit = 0;
		c->shift = 0;
		c->state = STATE_COMMAND;
		break;
	case STATE_COMMAND:
		c->shift >>= 1;
		if( c->rx != 0 )
		{
			c->shift |= 0x80;
		}
		c->bit++;
		if( c->bit == 8 )
		{
			switch( c->shift )
			{
			case COMMAND_READROM:
			case COMMAND_READROM_COMPAT:
				c->bit = 0;
				c->byte = 0;
				c->state = STATE_READROM;
				break;
			default:
				logerror( "ds2401(%d) command not handled %02x\n", which, c->shift );
				c->state = STATE_IDLE;
				break;
			}
		}
		break;
	case STATE_READROM:
		c->tx = 1;
		if( c->byte == SIZE_DATA )
		{
			c->state = STATE_IDLE;
		}
		break;
	default:
		logerror( "ds2401(%d) state not handled: %d\n", which, c->state );
		break;
	}
}

void ds2401_init( int which, UINT8 *data )
{
	struct ds2401_chip *c = &ds2401[ which ];

	if( data == 0 )
	{
		data = auto_malloc( SIZE_DATA );
		memset( data, 0, SIZE_DATA );
	}

	c->state = STATE_IDLE;
	c->bit = 0;
	c->byte = 0;
	c->shift = 0;
	c->rx = 1;
	c->tx = 1;
	c->data = data;

	state_save_register_item( "ds2401", which, c->state );
	state_save_register_item( "ds2401", which, c->bit );
	state_save_register_item( "ds2401", which, c->byte );
	state_save_register_item( "ds2401", which, c->shift );
	state_save_register_item( "ds2401", which, c->rx );
	state_save_register_item( "ds2401", which, c->tx );

	c->timer = timer_alloc( ds2401_tick );
	c->reset_timer = timer_alloc( ds2401_reset );
}

void ds2401_write( int which, int data )
{
	struct ds2401_chip *c = &ds2401[ which ];

	if( data == 0 && c->rx != 0 )
	{
		switch( c->state )
		{
		case STATE_IDLE:
			break;
		case STATE_COMMAND:
			timer_adjust( c->timer, T_SAMP, which, 0 );
			break;
		case STATE_READROM:
			if( c->bit == 0 )
			{
				c->shift = c->data[ 7 - c->byte ];
			}
			c->tx = c->shift & 1;
			c->shift >>= 1;
			c->bit++;
			if( c->bit == 8 )
			{
				c->bit = 0;
				c->byte++;
			}
			timer_adjust( c->timer, T_RDV, which, 0 );
			break;
		default:
			logerror( "ds2401(%d) state not handled: %d\n", which, c->state );
			break;
		}
		timer_adjust( c->reset_timer, T_RSTL, which, 0 );
	}
	else if( data == 1 && c->rx == 0 )
	{
		switch( c->state )
		{
		case STATE_RESET:
			c->state = STATE_RESET1;
			timer_adjust( c->timer, T_PDH, which, 0 );
			break;
		}
		timer_adjust( c->reset_timer, TIME_NEVER, which, 0 );
	}
	c->rx = data;
}

int ds2401_read( int which )
{
	struct ds2401_chip *c = &ds2401[ which ];

	return c->tx & c->rx;
}
