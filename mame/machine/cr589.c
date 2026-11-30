// license:BSD-3-Clause
// copyright-holders:smf
/*
 * Matsushita CR-589
 *
 */

/*
 * Differences from MAME:
 * - C interface with a single drive, used directly by the ATAPI emulation
 *   of the driver instead of an ATA bus device.
 * - The MMC command set is limited to the commands used by the System 573
 *   BIOS and games, and is implemented on the cdrom.c functions.
 */

#include "driver.h"
#include "state.h"
#include "cdrom.h"
#include "machine/cr589.h"

#define IDENTITY_OFFSET ( 0x3ab )
#define BUFFER_SIZE ( 65536 )

static const char download_identity[] = "MATSHITA CD98Q4 DOWNLOADGS0N";

static cdrom_file *cr589_cdrom;
static UINT8 command[ 12 ];
static UINT32 lba;
static UINT32 blocks;
static int play_err_flag;
static int download;
static UINT8 *buffer;
static int buffer_offset;

void cr589_init( cdrom_file *cdrom )
{
	cr589_cdrom = cdrom;

	buffer = auto_malloc( BUFFER_SIZE );
	memset( buffer, 0, BUFFER_SIZE );
	memcpy( &buffer[ IDENTITY_OFFSET ], "MATSHITACD-ROM CR-589   GS0N", 28 );

	state_save_register_global_array( command );
	state_save_register_global( lba );
	state_save_register_global( blocks );
	state_save_register_global( play_err_flag );
	state_save_register_global( download );
	state_save_register_global_pointer( buffer, BUFFER_SIZE );
	state_save_register_global( buffer_offset );
}

void cr589_reset( void )
{
	lba = 0;
	blocks = 0;
	play_err_flag = 0;
	download = 0;
	buffer_offset = 0;

	if( cr589_cdrom )
	{
		cdrom_stop_audio( cr589_cdrom );
	}
}

cdrom_file *cr589_get_cdrom( void )
{
	return cr589_cdrom;
}

static void cr589_stop_audio( void )
{
	if( cr589_cdrom )
	{
		cdrom_stop_audio( cr589_cdrom );
	}
}

static void cr589_play_audio( void )
{
	UINT32 track;

	if( !cr589_cdrom )
	{
		play_err_flag = 1;
		return;
	}

	/* an address of 0 is the start of the disc after the pregap */
	if( lba == 0 )
	{
		lba = 150;
	}

	track = cdrom_get_track_phys( cr589_cdrom, lba );

	if( cdrom_get_track_type( cr589_cdrom, track ) )
	{
		play_err_flag = 0;
		cdrom_start_audio( cr589_cdrom, cdrom_phys_frame_to_chd( cr589_cdrom, lba ), blocks );
	}
	else
	{
		play_err_flag = 1;
	}
}

/**
 * Execute a command packet.
 * Return the length of the data phase or -1 on error, and set dataout when the data goes to the drive.
 */
int cr589_exec_command( UINT8 *cmd, int *dataout )
{
	memcpy( command, cmd, sizeof( command ) );

	*dataout = 0;

	switch( command[ 0 ] )
	{
	case 0x00: /* TEST UNIT READY */
		return 0;

	case 0x03: /* REQUEST SENSE */
	case 0x12: /* INQUIRY */
	case 0x1a: /* MODE SENSE(6) */
		return command[ 4 ];

	case 0x15: /* MODE SELECT(6) */
		*dataout = 1;
		return command[ 4 ];

	case 0x1b: /* START STOP UNIT */
		cr589_stop_audio();
		return 0;

	case 0x1e: /* PREVENT ALLOW MEDIUM REMOVAL */
		return 0;

	case 0x25: /* READ CAPACITY */
		return 8;

	case 0x28: /* READ(10) */
		lba = ( command[ 2 ] << 24 ) | ( command[ 3 ] << 16 ) | ( command[ 4 ] << 8 ) | command[ 5 ];
		blocks = ( command[ 7 ] << 8 ) | command[ 8 ];
		cr589_stop_audio();
		return blocks * 2048;

	case 0xa8: /* READ(12) */
		lba = ( command[ 2 ] << 24 ) | ( command[ 3 ] << 16 ) | ( command[ 4 ] << 8 ) | command[ 5 ];
		blocks = ( command[ 6 ] << 24 ) | ( command[ 7 ] << 16 ) | ( command[ 8 ] << 8 ) | command[ 9 ];
		cr589_stop_audio();
		return blocks * 2048;

	case 0x42: /* READ SUB-CHANNEL */
	case 0x5a: /* MODE SENSE(10) */
		return ( command[ 7 ] << 8 ) | command[ 8 ];

	case 0x43: /* READ TOC */
		{
			int start_trk = command[ 6 ];
			int end_trk = cr589_cdrom ? cdrom_get_last_track( cr589_cdrom ) : 0;
			int length;
			int allocation_length = ( command[ 7 ] << 8 ) | command[ 8 ];

			if( start_trk == 0 )
			{
				start_trk = 1;
			}
			if( start_trk == 0xaa )
			{
				end_trk = start_trk;
			}

			length = 4 + ( 8 * ( ( end_trk - start_trk ) + 1 ) );
			if( length > allocation_length )
			{
				length = allocation_length;
			}
			else if( length < 4 )
			{
				length = 4;
			}

			cr589_stop_audio();
			return length;
		}

	case 0x45: /* PLAY AUDIO(10) */
		lba = ( command[ 2 ] << 24 ) | ( command[ 3 ] << 16 ) | ( command[ 4 ] << 8 ) | command[ 5 ];
		blocks = ( command[ 7 ] << 8 ) | command[ 8 ];
		cr589_play_audio();
		return 0;

	case 0x47: /* PLAY AUDIO MSF */
		{
			UINT32 start = ( command[ 3 ] * 60 * 75 ) + ( command[ 4 ] * 75 ) + command[ 5 ];
			UINT32 end = ( command[ 6 ] * 60 * 75 ) + ( command[ 7 ] * 75 ) + command[ 8 ];

			lba = start;
			blocks = end > start ? end - start : 0;
			cr589_play_audio();
			return 0;
		}

	case 0x48: /* PLAY AUDIO TRACK/INDEX */
		if( cr589_cdrom )
		{
			/* the command tracks start from 1 and the cdrom.c tracks from 0 */
			lba = cdrom_get_chd_start_of_track( cr589_cdrom, command[ 4 ] - 1 );
			if( command[ 4 ] > command[ 7 ] )
			{
				blocks = 0;
			}
			else
			{
				blocks = cdrom_get_chd_start_of_track( cr589_cdrom, command[ 7 ] ) - lba;
			}

			if( blocks )
			{
				cdrom_start_audio( cr589_cdrom, lba, blocks );
			}
		}
		return 0;

	case 0x4b: /* PAUSE/RESUME */
		if( cr589_cdrom )
		{
			cdrom_pause_audio( cr589_cdrom, ( command[ 8 ] & 0x01 ) ^ 0x01 );
		}
		return 0;

	case 0x4e: /* STOP PLAY/SCAN */
		cr589_stop_audio();
		return 0;

	case 0x55: /* MODE SELECT(10) */
		*dataout = 1;
		return ( command[ 7 ] << 8 ) | command[ 8 ];

	case 0xa5: /* PLAY AUDIO(12) */
		lba = ( command[ 2 ] << 24 ) | ( command[ 3 ] << 16 ) | ( command[ 4 ] << 8 ) | command[ 5 ];
		blocks = ( command[ 6 ] << 24 ) | ( command[ 7 ] << 16 ) | ( command[ 8 ] << 8 ) | command[ 9 ];
		cr589_play_audio();
		return 0;

	case 0xbb: /* SET CD SPEED */
		return 0;

	case 0x3b: /* WRITE BUFFER */
		buffer_offset = ( command[ 3 ] << 16 ) | ( command[ 4 ] << 8 ) | command[ 5 ];
		*dataout = 1;
		return ( command[ 6 ] << 16 ) | ( command[ 7 ] << 8 ) | command[ 8 ];

	case 0x3c: /* READ BUFFER */
		buffer_offset = ( command[ 3 ] << 16 ) | ( command[ 4 ] << 8 ) | command[ 5 ];
		return ( command[ 6 ] << 16 ) | ( command[ 7 ] << 8 ) | command[ 8 ];

	case 0xcc: /* FIRMWARE DOWNLOAD ENABLE */
		*dataout = 1;
		return ( command[ 7 ] << 8 ) | command[ 8 ];
	}

	logerror( "cr589: unknown command %02x\n", command[ 0 ] );
	return 0;
}

static void cr589_read_sub_channel( UINT8 *data, int length )
{
	int audio_active;
	UINT32 last_lba;
	UINT32 track;
	UINT32 track_start;

	memset( data, 0, length );

	if( !cr589_cdrom || command[ 3 ] != 1 || length < 16 )
	{
		return;
	}

	audio_active = cdrom_audio_active( cr589_cdrom );
	if( audio_active )
	{
		data[ 1 ] = cdrom_audio_paused( cr589_cdrom ) ? 0x12 : 0x11;
		last_lba = cdrom_chd_frame_to_phys( cr589_cdrom, cdrom_get_audio_lba( cr589_cdrom ) );
	}
	else
	{
		data[ 1 ] = cdrom_audio_ended( cr589_cdrom ) ? 0x13 : 0x15;
		last_lba = 0;
	}

	track = cdrom_get_track_phys( cr589_cdrom, last_lba );
	track_start = cdrom_get_phys_start_of_track( cr589_cdrom, track );

	data[ 3 ] = 12;
	data[ 4 ] = 0x01;
	data[ 5 ] = 0x10 | ( audio_active ? 0 : 4 );
	data[ 6 ] = track + 1;
	data[ 7 ] = 0;
	data[ 8 ] = last_lba >> 24;
	data[ 9 ] = last_lba >> 16;
	data[ 10 ] = last_lba >> 8;
	data[ 11 ] = last_lba;
	last_lba -= track_start;
	data[ 12 ] = last_lba >> 24;
	data[ 13 ] = last_lba >> 16;
	data[ 14 ] = last_lba >> 8;
	data[ 15 ] = last_lba;
}

static void cr589_read_toc( UINT8 *data, int length )
{
	int i;
	int start_trk;
	int end_trk;
	int len;
	int dptr;

	memset( data, 0, length );

	if( !cr589_cdrom || ( command[ 2 ] & 0x0f ) != 0 )
	{
		return;
	}

	start_trk = command[ 6 ];
	if( start_trk == 0 )
	{
		start_trk = 1;
	}

	end_trk = cdrom_get_last_track( cr589_cdrom );
	len = ( end_trk * 8 ) + 2;

	data[ 0 ] = len >> 8;
	data[ 1 ] = len;
	data[ 2 ] = 1;
	data[ 3 ] = end_trk;

	if( start_trk == 0xaa )
	{
		end_trk = 0xaa;
	}

	dptr = 4;
	for( i = start_trk; i <= end_trk && dptr + 8 <= length; ++i )
	{
		int cdrom_track = i;
		UINT32 tstart;

		if( cdrom_track != 0xaa )
		{
			--cdrom_track;
		}

		tstart = cdrom_get_track_start( cr589_cdrom, cdrom_track, ( command[ 1 ] & 2 ) >> 1 );

		data[ dptr++ ] = 0;
		data[ dptr++ ] = cdrom_get_adr_control( cr589_cdrom, cdrom_track );
		data[ dptr++ ] = i;
		data[ dptr++ ] = 0;
		data[ dptr++ ] = tstart >> 24;
		data[ dptr++ ] = tstart >> 16;
		data[ dptr++ ] = tstart >> 8;
		data[ dptr++ ] = tstart;
	}
}

void cr589_read_data( UINT8 *data, int length )
{
	UINT32 temp;

	switch( command[ 0 ] )
	{
	case 0x03: /* REQUEST SENSE */
		memset( data, 0, length );
		data[ 0 ] = 0x71;
		if( cr589_cdrom && cdrom_audio_active( cr589_cdrom ) )
		{
			/* audio play operation in progress */
			data[ 13 ] = 0x11;
		}
		else if( play_err_flag )
		{
			/* illegal mode for this track */
			play_err_flag = 0;
			data[ 12 ] = 0x64;
		}
		break;

	case 0x12: /* INQUIRY */
		memset( data, 0, length );
		data[ 0 ] = 0x05;
		data[ 1 ] = 0x80;
		data[ 2 ] = 0x00;
		data[ 3 ] = 0x21;
		data[ 4 ] = 31;
		if( length >= 36 )
		{
			if( download )
			{
				memcpy( &data[ 8 ], download_identity, 28 );
			}
			else
			{
				memcpy( &data[ 8 ], &buffer[ IDENTITY_OFFSET ], 28 );
			}
		}
		break;

	case 0x25: /* READ CAPACITY */
		temp = cr589_cdrom ? cdrom_get_track_start( cr589_cdrom, 0xaa, 0 ) - 1 : 0;
		data[ 0 ] = temp >> 24;
		data[ 1 ] = temp >> 16;
		data[ 2 ] = temp >> 8;
		data[ 3 ] = temp;
		data[ 4 ] = 0;
		data[ 5 ] = 0;
		data[ 6 ] = 2048 >> 8;
		data[ 7 ] = 2048 & 0xff;
		break;

	case 0x28: /* READ(10) */
	case 0xa8: /* READ(12) */
		while( length > 0 )
		{
			if( !cr589_cdrom || blocks == 0 ||
				!cdrom_read_data( cr589_cdrom, cdrom_phys_frame_to_chd( cr589_cdrom, lba ), 1, data, CD_TRACK_MODE1 ) )
			{
				memset( data, 0, 2048 );
			}

			++lba;
			if( blocks )
			{
				--blocks;
			}
			length -= 2048;
			data += 2048;
		}
		break;

	case 0x42: /* READ SUB-CHANNEL */
		cr589_read_sub_channel( data, length );
		break;

	case 0x43: /* READ TOC */
		cr589_read_toc( data, length );
		break;

	case 0x1a: /* MODE SENSE(6) */
	case 0x5a: /* MODE SENSE(10) */
		memset( data, 0, length );
		if( ( command[ 2 ] & 0x3f ) == 0x0e && length >= 16 )
		{
			/* CD audio control page */
			data[ 0 ] = 0x8e;
			data[ 1 ] = 0x0e;
			data[ 2 ] = 0x04;
			data[ 8 ] = 1;
			data[ 10 ] = 2;
			data[ 12 ] = 4;
			data[ 14 ] = 8;
			data[ 9 ] = data[ 11 ] = data[ 13 ] = data[ 15 ] = 0xff;
		}
		break;

	case 0x3c: /* READ BUFFER */
		if( buffer_offset + length <= BUFFER_SIZE )
		{
			memcpy( data, &buffer[ buffer_offset ], length );
		}
		else
		{
			memset( data, 0, length );
		}
		buffer_offset += length;
		break;

	default:
		memset( data, 0, length );
		break;
	}
}

void cr589_write_data( UINT8 *data, int length )
{
	switch( command[ 0 ] )
	{
	case 0x3b: /* WRITE BUFFER */
		/* the first 32 bytes are a header */
		if( length > 32 && buffer_offset + length - 32 <= BUFFER_SIZE )
		{
			memcpy( &buffer[ buffer_offset ], data + 32, length - 32 );
		}
		buffer_offset += length;
		break;

	case 0xcc: /* FIRMWARE DOWNLOAD ENABLE */
		if( length >= 28 )
		{
			if( memcmp( data, &buffer[ IDENTITY_OFFSET ], 28 ) == 0 )
			{
				download = 1;
			}
			else if( memcmp( data, download_identity, 28 ) == 0 )
			{
				download = 0;
			}
		}
		break;
	}
}
