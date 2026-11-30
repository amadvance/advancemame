// license:BSD-3-Clause
// copyright-holders:smf
/*
 * x76f041.c
 *
 * Secure SerialFlash
 *
 * The X76F041 is a Password Access Security Supervisor, containing four 128 x 8 bit SecureFlash arrays.
 * Access can be controlled by three 64-bit programmable passwords, one for read operations, one for write
 * operations and one for device configuration.
 *
 * The data sheet has an incorrect diagrams for sequential read with password, there shouldn't be an extra address after the 0xc0 command.
 *
 */

/*
 * Differences from MAME:
 * - C interface with a fixed number of chips instead of a device.
 * - The default content is taken from the pointer given to x76f041_init(),
 *   with the same layout of the MAME NVRAM (response to reset, write, read
 *   and configuration passwords, configuration registers and data).
 */

#include "driver.h"
#include "state.h"
#include "machine/x76f041.h"

#define CR_RETRY_COUNTER_ENABLE_BIT ( 0x04 )
#define CR_RETRY_COUNTER_RESET_BIT ( 0x08 )
#define CR_UNAUTHORIZED_ACCESS_BITS ( 0xc0 )

#define CONFIG_BCR1 ( 0 )
#define CONFIG_BCR2 ( 1 )
#define CONFIG_CR ( 2 )
#define CONFIG_RR ( 3 )
#define CONFIG_RC ( 4 )

#define BCR_X ( 8 )
#define BCR_Y ( 4 )
#define BCR_Z ( 2 )
#define BCR_T ( 1 )

#define COMMAND_WRITE ( 0x00 )
#define COMMAND_READ ( 0x20 )
#define COMMAND_WRITE_USE_CONFIGURATION_PASSWORD ( 0x40 )
#define COMMAND_READ_USE_CONFIGURATION_PASSWORD ( 0x60 )
#define COMMAND_CONFIGURATION ( 0x80 )

#define CONFIGURATION_PROGRAM_WRITE_PASSWORD ( 0x00 )
#define CONFIGURATION_PROGRAM_READ_PASSWORD ( 0x10 )
#define CONFIGURATION_PROGRAM_CONFIGURATION_PASSWORD ( 0x20 )
#define CONFIGURATION_RESET_WRITE_PASSWORD ( 0x30 )
#define CONFIGURATION_RESET_READ_PASSWORD ( 0x40 )
#define CONFIGURATION_PROGRAM_CONFIGURATION_REGISTERS ( 0x50 )
#define CONFIGURATION_READ_CONFIGURATION_REGISTERS ( 0x60 )
#define CONFIGURATION_MASS_PROGRAM ( 0x70 )
#define CONFIGURATION_MASS_ERASE ( 0x80 )

enum
{
	STATE_STOP,
	STATE_RESPONSE_TO_RESET,
	STATE_LOAD_COMMAND,
	STATE_LOAD_ADDRESS,
	STATE_LOAD_PASSWORD,
	STATE_VERIFY_PASSWORD,
	STATE_READ_DATA,
	STATE_WRITE_DATA,
	STATE_CONFIGURATION_WRITE_DATA,
	STATE_READ_CONFIGURATION_REGISTERS,
	STATE_WRITE_CONFIGURATION_REGISTERS,
	STATE_PROGRAM_WRITE_PASSWORD,
	STATE_PROGRAM_READ_PASSWORD,
	STATE_PROGRAM_CONFIGURATION_PASSWORD,
	STATE_RESET_WRITE_PASSWORD,
	STATE_RESET_READ_PASSWORD,
	STATE_MASS_PROGRAM,
	STATE_MASS_ERASE
};

struct x76f041_chip
{
	int cs;
	int rst;
	int scl;
	int sdaw;
	int sdar;
	int state;
	int shift;
	int bit;
	int byte;
	int command;
	int address;
	int is_password_accepted;
	UINT8 write_buffer[ 8 ];
	UINT8 password_temp[ 16 ];
	UINT8 *rom;

	/* nvram, in this order */
	UINT8 response_to_reset[ 4 ];
	UINT8 write_password[ 8 ];
	UINT8 read_password[ 8 ];
	UINT8 configuration_password[ 8 ];
	UINT8 configuration_registers[ 8 ];
	UINT8 data[ 512 ];
};

static struct x76f041_chip x76f041[ X76F041_MAXCHIP ];

static void x76f041_load_rom( struct x76f041_chip *c )
{
	UINT8 *p = c->rom;

	memcpy( c->response_to_reset, p, sizeof( c->response_to_reset ) ); p += sizeof( c->response_to_reset );
	memcpy( c->write_password, p, sizeof( c->write_password ) ); p += sizeof( c->write_password );
	memcpy( c->read_password, p, sizeof( c->read_password ) ); p += sizeof( c->read_password );
	memcpy( c->configuration_password, p, sizeof( c->configuration_password ) ); p += sizeof( c->configuration_password );
	memcpy( c->configuration_registers, p, sizeof( c->configuration_registers ) ); p += sizeof( c->configuration_registers );
	memcpy( c->data, p, sizeof( c->data ) );
}

void x76f041_init( int chip, UINT8 *data )
{
	struct x76f041_chip *c = &x76f041[ chip ];

	memset( c, 0, sizeof( *c ) );
	c->rom = data;
	x76f041_load_rom( c );

	state_save_register_item( "x76f041", chip, c->cs );
	state_save_register_item( "x76f041", chip, c->rst );
	state_save_register_item( "x76f041", chip, c->scl );
	state_save_register_item( "x76f041", chip, c->sdaw );
	state_save_register_item( "x76f041", chip, c->sdar );
	state_save_register_item( "x76f041", chip, c->state );
	state_save_register_item( "x76f041", chip, c->shift );
	state_save_register_item( "x76f041", chip, c->bit );
	state_save_register_item( "x76f041", chip, c->byte );
	state_save_register_item( "x76f041", chip, c->command );
	state_save_register_item( "x76f041", chip, c->address );
	state_save_register_item( "x76f041", chip, c->is_password_accepted );
	state_save_register_item_array( "x76f041", chip, c->write_buffer );
	state_save_register_item_array( "x76f041", chip, c->password_temp );
	state_save_register_item_array( "x76f041", chip, c->response_to_reset );
	state_save_register_item_array( "x76f041", chip, c->write_password );
	state_save_register_item_array( "x76f041", chip, c->read_password );
	state_save_register_item_array( "x76f041", chip, c->configuration_password );
	state_save_register_item_array( "x76f041", chip, c->configuration_registers );
	state_save_register_item_array( "x76f041", chip, c->data );
}

void x76f041_reset( int chip )
{
	struct x76f041_chip *c = &x76f041[ chip ];

	memset( c->write_buffer, 0, sizeof( c->write_buffer ) );
	memset( c->password_temp, 0, sizeof( c->password_temp ) );

	c->cs = 0;
	c->rst = 0;
	c->scl = 0;
	c->sdaw = 0;
	c->sdar = 0;
	c->state = STATE_STOP;
	c->shift = 0;
	c->bit = 0;
	c->byte = 0;
	c->command = 0;
	c->address = 0;
	c->is_password_accepted = 0;
}

void x76f041_cs_write( int chip, int cs )
{
	struct x76f041_chip *c = &x76f041[ chip ];

	if( c->cs != 0 && cs == 0 )
	{
		/* enable chip */
		c->state = STATE_STOP;
	}

	if( c->cs == 0 && cs != 0 )
	{
		/* disable chip */
		c->state = STATE_STOP;
		c->sdar = 0;
	}

	c->cs = cs;
}

void x76f041_rst_write( int chip, int rst )
{
	struct x76f041_chip *c = &x76f041[ chip ];

	if( c->rst == 0 && rst != 0 && c->cs == 0 )
	{
		c->state = STATE_RESPONSE_TO_RESET;
		c->bit = 0;
		c->byte = 0;
	}

	c->rst = rst;
}

static UINT8 *x76f041_password( struct x76f041_chip *c )
{
	switch( c->command & 0xe0 )
	{
	case COMMAND_WRITE:
		return c->write_password;

	case COMMAND_READ:
		return c->read_password;

	case COMMAND_CONFIGURATION:
		if( c->address == CONFIGURATION_PROGRAM_WRITE_PASSWORD )
			return c->write_password;

		if( c->address == CONFIGURATION_PROGRAM_READ_PASSWORD )
			return c->read_password;

		return c->configuration_password;

	default:
		return c->configuration_password;
	}
}

static void x76f041_password_ok( struct x76f041_chip *c )
{
	if( c->configuration_registers[ CONFIG_CR ] & CR_RETRY_COUNTER_RESET_BIT )
		c->configuration_registers[ CONFIG_RC ] = 0;

	switch( c->command & 0xe0 )
	{
	case COMMAND_WRITE:
		c->state = STATE_WRITE_DATA;
		break;
	case COMMAND_READ:
		c->state = STATE_READ_DATA;
		break;
	case COMMAND_WRITE_USE_CONFIGURATION_PASSWORD:
		c->state = STATE_CONFIGURATION_WRITE_DATA;
		break;
	case COMMAND_READ_USE_CONFIGURATION_PASSWORD:
		c->state = STATE_READ_DATA;
		break;
	case COMMAND_CONFIGURATION:
		switch( c->address )
		{
		case CONFIGURATION_PROGRAM_WRITE_PASSWORD:
			c->state = STATE_PROGRAM_WRITE_PASSWORD;
			c->byte = 0;
			break;
		case CONFIGURATION_PROGRAM_READ_PASSWORD:
			c->state = STATE_PROGRAM_READ_PASSWORD;
			c->byte = 0;
			break;
		case CONFIGURATION_PROGRAM_CONFIGURATION_PASSWORD:
			c->state = STATE_PROGRAM_CONFIGURATION_PASSWORD;
			c->byte = 0;
			break;
		case CONFIGURATION_RESET_WRITE_PASSWORD:
			c->state = STATE_RESET_WRITE_PASSWORD;
			break;
		case CONFIGURATION_RESET_READ_PASSWORD:
			c->state = STATE_RESET_READ_PASSWORD;
			break;
		case CONFIGURATION_PROGRAM_CONFIGURATION_REGISTERS:
			c->state = STATE_WRITE_CONFIGURATION_REGISTERS;
			c->byte = 0;
			break;
		case CONFIGURATION_READ_CONFIGURATION_REGISTERS:
			c->state = STATE_READ_CONFIGURATION_REGISTERS;
			c->byte = 0;
			break;
		case CONFIGURATION_MASS_PROGRAM:
			c->state = STATE_MASS_PROGRAM;
			break;
		case CONFIGURATION_MASS_ERASE:
			c->state = STATE_MASS_ERASE;
			break;
		}
		break;
	}
}

static int x76f041_retry_limit( struct x76f041_chip *c )
{
	return ( c->configuration_registers[ CONFIG_CR ] & CR_RETRY_COUNTER_ENABLE_BIT ) != 0 &&
		c->configuration_registers[ CONFIG_RR ] == c->configuration_registers[ CONFIG_RC ];
}

static void x76f041_load_address( struct x76f041_chip *c )
{
	int bcr;

	c->address = c->shift;

	if( x76f041_retry_limit( c ) &&
		( c->configuration_registers[ CONFIG_CR ] & CR_UNAUTHORIZED_ACCESS_BITS ) == 0x80 )
	{
		/* no commands are allowed */
		c->state = STATE_STOP;
		c->sdar = 1;
		c->byte = 0;
		return;
	}

	if( ( c->command & 0xe0 ) == COMMAND_CONFIGURATION )
	{
		if( c->address == CONFIGURATION_RESET_WRITE_PASSWORD ||
			c->address == CONFIGURATION_RESET_READ_PASSWORD ||
			c->address == CONFIGURATION_MASS_PROGRAM ||
			c->address == CONFIGURATION_MASS_ERASE )
		{
			x76f041_password_ok( c );
		}
		else
		{
			c->state = STATE_LOAD_PASSWORD;
			c->byte = 0;
		}
		return;
	}

	if( x76f041_retry_limit( c ) &&
		( c->configuration_registers[ CONFIG_CR ] & CR_UNAUTHORIZED_ACCESS_BITS ) != 0x80 )
	{
		/* only configuration commands are allowed */
		c->state = STATE_STOP;
		c->sdar = 1;
		c->byte = 0;
		return;
	}

	bcr = c->configuration_registers[ ( c->command & 1 ) ? CONFIG_BCR2 : CONFIG_BCR1 ];
	if( ( c->address & 0x80 ) != 0 )
	{
		bcr >>= 4;
	}

	if( ( ( c->command & 0xe0 ) == COMMAND_READ && ( bcr & BCR_Z ) != 0 && ( bcr & BCR_T ) != 0 ) ||
		( ( c->command & 0xe0 ) == COMMAND_WRITE && ( bcr & BCR_Z ) != 0 ) )
	{
		c->state = STATE_STOP;
		c->sdar = 1;
		c->byte = 0;
	}
	else if( ( ( c->command & 0xe0 ) == COMMAND_WRITE && ( bcr & BCR_X ) == 0 ) ||
		( ( c->command & 0xe0 ) == COMMAND_READ && ( bcr & BCR_Y ) == 0 ) )
	{
		x76f041_password_ok( c );
	}
	else
	{
		c->state = STATE_LOAD_PASSWORD;
		c->byte = 0;
	}
}

static int x76f041_data_offset( struct x76f041_chip *c )
{
	int block_offset = ( ( c->command & 1 ) << 8 ) + c->address;

	return ( block_offset & 0x180 ) | ( ( block_offset + c->byte ) & 0x7f );
}

/* accept the password written twice by the program password configuration commands */
static void x76f041_program_password( struct x76f041_chip *c, UINT8 *password )
{
	c->password_temp[ c->byte++ ] = c->shift;

	if( c->byte == sizeof( c->password_temp ) )
	{
		if( memcmp( &c->password_temp[ 0 ], &c->password_temp[ 8 ], 8 ) == 0 )
		{
			memcpy( password, c->password_temp, 8 );
		}
		else
		{
			c->sdar = 1;
		}

		memset( c->password_temp, 0, sizeof( c->password_temp ) );
		c->byte = 0;
	}
}

static void x76f041_write_data( struct x76f041_chip *c )
{
	int bcr;

	c->write_buffer[ c->byte++ ] = c->shift;

	if( c->byte != sizeof( c->write_buffer ) )
		return;

	bcr = c->configuration_registers[ ( c->command & 1 ) ? CONFIG_BCR2 : CONFIG_BCR1 ];
	if( ( c->address & 0x80 ) != 0 )
	{
		bcr >>= 4;
	}

	if( ( bcr & ( BCR_Z | BCR_T ) ) == BCR_T )
	{
		/* bits can only be set, not cleared, in program only mode */
		for( c->byte = 0; c->byte < sizeof( c->write_buffer ); ++c->byte )
		{
			if( c->write_buffer[ c->byte ] < c->data[ x76f041_data_offset( c ) ] )
			{
				c->sdar = 1;
				c->byte = 0;
				return;
			}
		}
	}

	for( c->byte = 0; c->byte < sizeof( c->write_buffer ); ++c->byte )
	{
		c->data[ x76f041_data_offset( c ) ] = c->write_buffer[ c->byte ];
	}
	c->byte = 0;
}

void x76f041_scl_write( int chip, int scl )
{
	struct x76f041_chip *c = &x76f041[ chip ];

	if( c->cs == 0 )
	{
		switch( c->state )
		{
		case STATE_STOP:
			break;

		case STATE_RESPONSE_TO_RESET:
			if( c->scl != 0 && scl == 0 )
			{
				c->sdar = ( c->response_to_reset[ c->byte ] >> c->bit ) & 1;
				c->bit++;

				if( c->bit == 8 )
				{
					c->bit = 0;
					c->byte++;

					if( c->byte == sizeof( c->response_to_reset ) )
					{
						c->byte = 0;
					}
				}
			}
			break;

		case STATE_LOAD_COMMAND:
		case STATE_LOAD_ADDRESS:
		case STATE_LOAD_PASSWORD:
		case STATE_VERIFY_PASSWORD:
		case STATE_WRITE_DATA:
		case STATE_CONFIGURATION_WRITE_DATA:
		case STATE_WRITE_CONFIGURATION_REGISTERS:
		case STATE_PROGRAM_WRITE_PASSWORD:
		case STATE_PROGRAM_READ_PASSWORD:
		case STATE_PROGRAM_CONFIGURATION_PASSWORD:
		case STATE_RESET_WRITE_PASSWORD:
		case STATE_RESET_READ_PASSWORD:
		case STATE_MASS_PROGRAM:
		case STATE_MASS_ERASE:
			if( c->scl == 0 && scl != 0 )
			{
				if( c->bit < 8 )
				{
					c->shift <<= 1;

					if( c->sdaw != 0 )
					{
						c->shift |= 1;
					}

					c->bit++;
				}
				else
				{
					c->sdar = 0;

					switch( c->state )
					{
					case STATE_LOAD_COMMAND:
						c->command = c->shift;
						c->state = STATE_LOAD_ADDRESS;
						break;

					case STATE_LOAD_ADDRESS:
						x76f041_load_address( c );
						break;

					case STATE_LOAD_PASSWORD:
						c->write_buffer[ c->byte++ ] = c->shift;

						if( c->byte == sizeof( c->write_buffer ) )
						{
							c->state = STATE_VERIFY_PASSWORD;

							/* check the password once here, the verify command is repeated until it is acknowledged and would overflow the retry counter */
							c->is_password_accepted = memcmp( x76f041_password( c ), c->write_buffer, sizeof( c->write_buffer ) ) == 0;
							if( !c->is_password_accepted )
							{
								if( c->configuration_registers[ CONFIG_CR ] & CR_RETRY_COUNTER_ENABLE_BIT )
									c->configuration_registers[ CONFIG_RC ]++;
							}
						}
						break;

					case STATE_VERIFY_PASSWORD:
						if( c->shift == 0xc0 )
						{
							if( c->is_password_accepted )
							{
								x76f041_password_ok( c );
							}
							else
							{
								c->sdar = 1;
							}
						}
						break;

					case STATE_WRITE_DATA:
						x76f041_write_data( c );
						break;

					case STATE_CONFIGURATION_WRITE_DATA:
						c->data[ x76f041_data_offset( c ) ] = c->shift;
						c->byte++;
						break;

					case STATE_WRITE_CONFIGURATION_REGISTERS:
						c->configuration_registers[ c->byte++ ] = c->shift;

						if( c->byte == sizeof( c->configuration_registers ) )
						{
							c->byte = 0;
						}
						break;

					case STATE_PROGRAM_WRITE_PASSWORD:
						x76f041_program_password( c, c->write_password );
						break;

					case STATE_PROGRAM_READ_PASSWORD:
						x76f041_program_password( c, c->read_password );
						break;

					case STATE_PROGRAM_CONFIGURATION_PASSWORD:
						x76f041_program_password( c, c->configuration_password );
						break;

					case STATE_RESET_WRITE_PASSWORD:
						memset( c->write_password, 0, sizeof( c->write_password ) );
						break;

					case STATE_RESET_READ_PASSWORD:
						memset( c->read_password, 0, sizeof( c->read_password ) );
						break;

					case STATE_MASS_PROGRAM:
					case STATE_MASS_ERASE:
						{
							int fill = c->state == STATE_MASS_ERASE ? 0xff : 0;
							memset( c->data, fill, sizeof( c->data ) );
							memset( c->configuration_password, fill, sizeof( c->configuration_password ) );
							memset( c->configuration_registers, fill, sizeof( c->configuration_registers ) );
							memset( c->write_password, fill, sizeof( c->write_password ) );
							memset( c->read_password, fill, sizeof( c->read_password ) );
						}
						break;
					}

					c->bit = 0;
					c->shift = 0;
				}
			}
			break;

		case STATE_READ_DATA:
		case STATE_READ_CONFIGURATION_REGISTERS:
			if( c->scl == 0 && scl != 0 )
			{
				if( c->bit < 8 )
				{
					if( c->bit == 0 )
					{
						if( c->state == STATE_READ_DATA )
							c->shift = c->data[ x76f041_data_offset( c ) ];
						else
							c->shift = c->configuration_registers[ c->byte & 7 ];
					}

					c->sdar = ( c->shift >> 7 ) & 1;
					c->shift <<= 1;
					c->bit++;
				}
				else
				{
					c->bit = 0;
					c->sdar = 0;

					if( c->sdaw == 0 )
					{
						/* ack */
						c->byte++;
					}
				}
			}
			break;
		}
	}

	c->scl = scl;
}

void x76f041_sda_write( int chip, int sda )
{
	struct x76f041_chip *c = &x76f041[ chip ];

	if( c->cs == 0 && c->scl != 0 )
	{
		if( c->sdaw == 0 && sda != 0 )
		{
			/* stop */
			c->state = STATE_STOP;
			c->sdar = 0;
		}

		if( c->sdaw != 0 && sda == 0 )
		{
			/* start */
			switch( c->state )
			{
			case STATE_STOP:
				c->state = STATE_LOAD_COMMAND;
				break;

			case STATE_READ_DATA:
				c->state = STATE_LOAD_ADDRESS;
				break;
			}

			c->bit = 0;
			c->byte = 0;
			c->shift = 0;
			c->sdar = 0;
		}
	}

	c->sdaw = sda;
}

int x76f041_sda_read( int chip )
{
	struct x76f041_chip *c = &x76f041[ chip ];

	if( c->cs != 0 )
	{
		return 1;
	}

	return c->sdar;
}

static void x76f041_nvram( int chip, mame_file *file, int read_or_write )
{
	struct x76f041_chip *c = &x76f041[ chip ];

	if( read_or_write )
	{
		mame_fwrite( file, c->response_to_reset, sizeof( c->response_to_reset ) );
		mame_fwrite( file, c->write_password, sizeof( c->write_password ) );
		mame_fwrite( file, c->read_password, sizeof( c->read_password ) );
		mame_fwrite( file, c->configuration_password, sizeof( c->configuration_password ) );
		mame_fwrite( file, c->configuration_registers, sizeof( c->configuration_registers ) );
		mame_fwrite( file, c->data, sizeof( c->data ) );
	}
	else if( file )
	{
		mame_fread( file, c->response_to_reset, sizeof( c->response_to_reset ) );
		mame_fread( file, c->write_password, sizeof( c->write_password ) );
		mame_fread( file, c->read_password, sizeof( c->read_password ) );
		mame_fread( file, c->configuration_password, sizeof( c->configuration_password ) );
		mame_fread( file, c->configuration_registers, sizeof( c->configuration_registers ) );
		mame_fread( file, c->data, sizeof( c->data ) );
	}
	else
	{
		x76f041_load_rom( c );
	}
}

NVRAM_HANDLER( x76f041_0 )
{
	x76f041_nvram( 0, file, read_or_write );
}
