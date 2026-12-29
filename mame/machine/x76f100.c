// license:BSD-3-Clause
// copyright-holders:smf, Andrea Mazzoleni
/*
 * Secure SerialFlash
 *
 * The X76F100 is a Password Access Security Supervisor, containing one 896-bit Secure SerialFlash array.
 * Access to the memory array can be controlled by two 64-bit passwords. These passwords protect read and
 * write operations of the memory array.
 */

/*
 * Differences from MAME:
 * - C interface with a single chip instead of a device.
 * - The default content is taken from the pointer given to x76f100_init(),
 *   with the same layout of the MAME NVRAM (response to reset, write and
 *   read passwords, data), all zeros if no pointer is given.
 */

#include "driver.h"
#include "machine/x76f100.h"

#define COMMAND_WRITE (0x80)
#define COMMAND_READ (0x81)
#define COMMAND_CHANGE_WRITE_PASSWORD (0xfc)
#define COMMAND_CHANGE_READ_PASSWORD (0xfe)
#define COMMAND_ACK_PASSWORD (0x55)

enum {
	STATE_STOP,
	STATE_RESPONSE_TO_RESET,
	STATE_LOAD_COMMAND,
	STATE_LOAD_PASSWORD,
	STATE_VERIFY_PASSWORD,
	STATE_READ_DATA,
	STATE_WRITE_DATA
};

static const UINT8* x76f100_default;
static int m_cs;
static int m_rst;
static int m_scl;
static int m_sdaw;
static int m_sdar;
static int m_state;
static int m_shift;
static int m_bit;
static unsigned m_byte;
static int m_command;
static int m_password_retry_counter;
static int m_is_password_accepted;
static UINT8 m_write_buffer[ 8 ];
static UINT8 m_response_to_reset[ 4 ];
static UINT8 m_write_password[ 8 ];
static UINT8 m_read_password[ 8 ];
static UINT8 m_data[ 112 ];

void x76f100_init(const UINT8* data)
{
	x76f100_default = data;

	state_save_register_item("x76f100", 0, m_cs);
	state_save_register_item("x76f100", 0, m_rst);
	state_save_register_item("x76f100", 0, m_scl);
	state_save_register_item("x76f100", 0, m_sdaw);
	state_save_register_item("x76f100", 0, m_sdar);
	state_save_register_item("x76f100", 0, m_state);
	state_save_register_item("x76f100", 0, m_shift);
	state_save_register_item("x76f100", 0, m_bit);
	state_save_register_item("x76f100", 0, m_byte);
	state_save_register_item("x76f100", 0, m_command);
	state_save_register_item("x76f100", 0, m_password_retry_counter);
	state_save_register_item("x76f100", 0, m_is_password_accepted);
	state_save_register_item_array("x76f100", 0, m_write_buffer);
	state_save_register_item_array("x76f100", 0, m_response_to_reset);
	state_save_register_item_array("x76f100", 0, m_write_password);
	state_save_register_item_array("x76f100", 0, m_read_password);
	state_save_register_item_array("x76f100", 0, m_data);
}

void x76f100_reset(void)
{
	memset(m_write_buffer, 0, sizeof(m_write_buffer));
	m_cs = 0;
	m_rst = 0;
	m_scl = 0;
	m_sdaw = 0;
	m_sdar = 0;
	m_state = STATE_STOP;
	m_shift = 0;
	m_bit = 0;
	m_byte = 0;
	m_command = 0;
	m_password_retry_counter = 0;
	m_is_password_accepted = 0;
}

void x76f100_cs_write(int state)
{
	if (m_cs != 0 && state == 0) {
		/* enable chip */
		m_state = STATE_STOP;
	}

	if (m_cs == 0 && state != 0) {
		/* disable chip */
		m_state = STATE_STOP;
		/* high impendence? */
		m_sdar = 0;
	}

	m_cs = state;
}

void x76f100_rst_write(int state)
{
	if (m_rst == 0 && state != 0 && m_cs == 0) {
		m_state = STATE_RESPONSE_TO_RESET;
		m_bit = 0;
		m_byte = 0;
	}

	m_rst = state;
}

static UINT8* password(void)
{
	if ((m_command & 0xe1) == COMMAND_READ) {
		return m_read_password;
	}

	return m_write_password;
}

static void password_ok(void)
{
	m_password_retry_counter = 0;

	if ((m_command & 0x81) == COMMAND_READ) {
		m_state = STATE_READ_DATA;
	} else if ((m_command & 0x81) == COMMAND_WRITE) {
		m_state = STATE_WRITE_DATA;
	}
}

static int data_offset(void)
{
	int block_offset = (m_command >> 1) & 0x0f;
	int offset = (block_offset * sizeof(m_write_buffer)) + m_byte;

	/*
	 * Technically there are 4 bits assigned to sector values but since the data array is only 112 bytes,
	 * it will try reading out of bounds when the sector is 14 (= starts at 112) or 15 (= starts at 120).
	 */
	if (offset >= sizeof(m_data))
		return -1;

	return offset;
}

void x76f100_scl_write(int state)
{
	if (m_cs == 0) {
		switch (m_state) {
		case STATE_STOP :
			break;

		case STATE_RESPONSE_TO_RESET :
			if (m_scl != 0 && state == 0) {
				if (m_bit == 0) {
					m_shift = m_response_to_reset[ m_byte ];
				}

				m_sdar = m_shift & 1;
				m_shift >>= 1;
				m_bit++;

				if (m_bit == 8) {
					m_bit = 0;
					m_byte++;
					if (m_byte == sizeof(m_response_to_reset)) {
						m_byte = 0;
					}
				}
			}
			break;

		case STATE_LOAD_COMMAND :
		case STATE_LOAD_PASSWORD :
		case STATE_VERIFY_PASSWORD :
		case STATE_WRITE_DATA :
			if (m_scl == 0 && state != 0) {
				if (m_bit < 8) {
					m_shift <<= 1;

					if (m_sdaw != 0) {
						m_shift |= 1;
					}

					m_bit++;
				} else {
					m_sdar = 0;

					switch (m_state) {
					case STATE_LOAD_COMMAND :
						m_command = m_shift;
						m_state = STATE_LOAD_PASSWORD;
						break;

					case STATE_LOAD_PASSWORD :
						m_write_buffer[ m_byte++ ] = m_shift;

						if (m_byte == sizeof(m_write_buffer)) {
							m_state = STATE_VERIFY_PASSWORD;

							/*
							 * Perform the password acceptance check before verify password because
							 * password verify ack is spammed and will quickly overflow the
							 * retry counter.
							 */
							m_is_password_accepted = memcmp(password(), m_write_buffer, sizeof(m_write_buffer)) == 0;
							if (!m_is_password_accepted) {
								m_password_retry_counter++;
								if (m_password_retry_counter >= 8) {
									memset(m_read_password, 0, sizeof(m_read_password));
									memset(m_write_password, 0, sizeof(m_write_password));
									memset(m_data, 0, sizeof(m_data));
									m_password_retry_counter = 0;
								}
							}
						}
						break;

					case STATE_VERIFY_PASSWORD :
						if (m_shift == COMMAND_ACK_PASSWORD) {
							if (m_is_password_accepted) {
								password_ok();
							} else {
								m_sdar = 1;
							}
						}
						break;

					case STATE_WRITE_DATA :
						m_write_buffer[ m_byte++ ] = m_shift;

						if (m_byte == sizeof(m_write_buffer)) {
							if (m_command == COMMAND_CHANGE_WRITE_PASSWORD) {
								memcpy(m_write_password, m_write_buffer, sizeof(m_write_buffer));
							} else if (m_command == COMMAND_CHANGE_READ_PASSWORD) {
								memcpy(m_read_password, m_write_buffer, sizeof(m_write_buffer));
							} else {
								for ( m_byte = 0; m_byte < sizeof(m_write_buffer); m_byte++ ) {
									int offset = data_offset();
									if (offset == -1)
										break;
									m_data[ offset ] = m_write_buffer[ m_byte ];
								}
							}

							m_byte = 0;
						}
						break;
					}

					m_bit = 0;
					m_shift = 0;
				}
			}
			break;

		case STATE_READ_DATA :
			if (m_scl == 0 && state != 0) {
				if (m_bit < 8) {
					if (m_bit == 0) {
						int offset = data_offset();
						m_shift = offset != -1 ? m_data[ offset ] : 0;
					}

					m_sdar = (m_shift >> 7) & 1;
					m_shift <<= 1;
					m_bit++;
				} else {
					m_bit = 0;
					m_sdar = 0;

					if (m_sdaw == 0) {
						m_byte++;
					}
				}
			}
			break;
		}
	}

	m_scl = state;
}

void x76f100_sda_write(int state)
{
	if (m_cs == 0 && m_scl != 0) {
		if (m_sdaw == 0 && state != 0) {
			m_state = STATE_STOP;
			m_sdar = 0;
		}

		if (m_sdaw != 0 && state == 0) {
			if (m_state == STATE_STOP) {
				m_state = STATE_LOAD_COMMAND;
			}

			m_bit = 0;
			m_byte = 0;
			m_shift = 0;
			m_sdar = 0;
		}
	}

	m_sdaw = state;
}

int x76f100_sda_read(void)
{
	if (m_cs != 0) {
		return 1;
	}

	return m_sdar;
}

/**
 * Copy the image of the chip, with the same layout of the ROM dumps
 */
static void x76f100_set_image(const UINT8* image)
{
	memcpy(m_response_to_reset, image, sizeof(m_response_to_reset)); image += sizeof(m_response_to_reset);
	memcpy(m_write_password, image, sizeof(m_write_password)); image += sizeof(m_write_password);
	memcpy(m_read_password, image, sizeof(m_read_password)); image += sizeof(m_read_password);
	memcpy(m_data, image, sizeof(m_data));
}

void x76f100_nvram(nvram_file* file, const char* tag, int read_or_write)
{
	UINT8 buffer[sizeof(m_response_to_reset) + sizeof(m_write_password) + sizeof(m_read_password) + sizeof(m_data)];
	UINT8* pos = buffer;

	if (read_or_write) {
		memcpy(pos, m_response_to_reset, sizeof(m_response_to_reset)); pos += sizeof(m_response_to_reset);
		memcpy(pos, m_write_password, sizeof(m_write_password)); pos += sizeof(m_write_password);
		memcpy(pos, m_read_password, sizeof(m_read_password)); pos += sizeof(m_read_password);
		memcpy(pos, m_data, sizeof(m_data));
		nvram_write(file, tag, buffer, sizeof(buffer));
	} else if (nvram_read(file, tag, buffer, sizeof(buffer))) {
		x76f100_set_image(buffer);
	} else if (x76f100_default) {
		x76f100_set_image(x76f100_default);
	} else {
		static const UINT8 response_to_reset[ 4 ] = { 0x19, 0x00, 0xaa, 0x55 };

		memcpy(m_response_to_reset, response_to_reset, sizeof(m_response_to_reset));
		memset(m_write_password, 0, sizeof(m_write_password));
		memset(m_read_password, 0, sizeof(m_read_password));
		memset(m_data, 0, sizeof(m_data));
	}
}

