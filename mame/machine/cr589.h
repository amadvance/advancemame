// license:BSD-3-Clause
// copyright-holders:smf
/*
 * Matsushita CR-589
 *
 */

#if !defined( CR589_H )
#define CR589_H ( 1 )

#include "cdrom.h"

extern void cr589_init( cdrom_file *cdrom );
extern void cr589_reset( void );
extern int cr589_exec_command( UINT8 *command, int *dataout );
extern void cr589_read_data( UINT8 *data, int length );
extern void cr589_write_data( UINT8 *data, int length );
extern cdrom_file *cr589_get_cdrom( void );

#endif
