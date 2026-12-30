// license:BSD-3-Clause
// copyright-holders:Angelo Salese
/**
 * CR-560-B CD-ROM drive with Panasonic MKE interface.
 */
/*
 * Differences from MAME:
 * Use the legacy CHD-backed CD-ROM and CDDA interfaces, with explicit
 * physical-to-CHD sector translation and legacy timers for drive signals.
 */
#include "includes/3do.h"
#include "cdrom.h"
#include "sound/cdda.h"
enum { STATUS_DOOR_CLOSED = 0x80 };
enum { STATUS_MEDIA = 0x40 };
enum { STATUS_MOTOR = 0x20 };
enum { STATUS_ERROR = 0x10 };
enum { STATUS_SUCCESS = 0x08 };
enum { STATUS_PLAYING = 0x04 };
enum { STATUS_DOUBLE_SPEED = 0x02 };
enum { STATUS_READY = 0x01 };

enum { AUDIO_STATUS_INVALID = 0x00 };
enum { AUDIO_STATUS_PLAY = 0x11 };
enum { AUDIO_STATUS_PAUSED = 0x12 };
enum { AUDIO_STATUS_COMPLETED = 0x13 };
enum { AUDIO_STATUS_ERROR = 0x14 };
enum { AUDIO_STATUS_NO_STATUS = 0x15 };

static mame_timer* m_frame_timer;
static mame_timer* m_stch_timer;
static mame_timer* m_sten_timer;
static uint8_t m_input_fifo[16];
static uint8_t m_input_fifo_pos;
static uint8_t m_output_fifo[16];
static uint8_t m_output_fifo_pos;
static uint8_t m_output_fifo_length;
static uint8_t m_status;
static uint16_t m_sector_size;
static uint32_t m_transfer_lba;
static uint16_t m_transfer_sectors;
static uint32_t m_transfer_length;
static uint8_t m_transfer_buffer[2352];
static uint16_t m_transfer_buffer_pos;
static bool m_enabled;
static bool m_cmd;
static bool m_status_ready;
static bool m_data_ready;
static uint8_t m_cdrom_speed;

static uint32_t lba_to_msf(int32_t lba);
static int32_t msf_to_lba(uint32_t msf);
static int size_to_track_type();
static void frame_cb(int param);
static void stch(int param);
static void status_change(uint8_t status);
static void sten(int param);
static void status_enable(uint8_t output_length);
static void audio_end_cb(int state);
static void cmd_seek();
static void cmd_read_status();
static void cmd_motor_on();
static void cmd_motor_off();
static void cmd_set_mode();
static void cmd_play_msf();
static void cmd_play_track();
static void cmd_read();
static void cmd_data_path_check();
static void cmd_read_error();
static void cmd_version();
static void cmd_read_capacity();
static void cmd_read_disc_info();
static void cmd_read_toc();
static void cmd_read_session_info();
static cdrom_file* cd;
static void sten_line(int state) { clio_xbus_int(!state); }
static int get_last_track(void) { return cd ? cdrom_get_last_track(cd) : 0; }
static u32 get_track_start(int track) { return cd ? cdrom_get_phys_start_of_track(cd, track == 0xaa ? cdrom_get_last_track(cd) : track) : 0; }
static u8 get_adr_control(int track) { return cd ? cdrom_get_adr_control(cd, track) : 0; }
static void read_sector(u32 lba, u8* data, int type)
{
	int rc = cd ? cdrom_read_data(cd, cdrom_phys_frame_to_chd(cd, lba), 1, data, type) : 0;

	if (!rc) memset(data, 0, m_sector_size);
}

static void start_audio(u32 lba, u32 blocks) { if (cd) cdrom_start_audio(cd, cdrom_phys_frame_to_chd(cd, lba), blocks); }
static void stop_audio(void) { if (cd) cdrom_stop_audio(cd); }
static void close_cd(void)
{
	if (cd)
		cdrom_close(cd);
	cd = 0;
}

void cr560b_start(void)
{
	m_frame_timer = timer_alloc(frame_cb);
	m_stch_timer = timer_alloc(stch);
	m_sten_timer = timer_alloc(sten);
	memset(m_input_fifo, 0, sizeof(m_input_fifo));
	memset(m_output_fifo, 0, sizeof(m_output_fifo));
	memset(m_transfer_buffer, 0xff, sizeof(m_transfer_buffer));
	cd = get_disk_handle(0) ? cdrom_open(get_disk_handle(0)) : 0;

	if (cd) {
		CDDA_set_cdrom(0, cd);
		add_exit_callback(close_cd);
	}
}

void cr560b_reset(void)
{
	m_input_fifo_pos = m_output_fifo_pos = m_output_fifo_length = 0;
	m_sector_size = 2048;
	m_transfer_lba = m_transfer_sectors = m_transfer_length = m_transfer_buffer_pos = 0;
	m_status_ready = m_data_ready = false;
	m_cdrom_speed = 1;
	m_status = STATUS_DOOR_CLOSED;
	if (cd) m_status |= STATUS_MEDIA | STATUS_READY;
	sten_line(1);
	if (cd) {
		clio_xbus_media(1);
		clio_xbus_media(0);
	}
}

u8 cr560b_dma_read(void)
{
	cr560b_enable_w(0);
	cr560b_cmd_w(1);
	u8 data = cr560b_read();
	cr560b_cmd_w(0);
	return data;
}

static uint32_t lba_to_msf(int32_t lba)
{
	uint32_t msf = 0;

	lba += 2 * 75;

	msf |= ((lba / (60 * 75)) & 0xff) << 16;
	msf |= (((lba / 75) % 60) & 0xff) << 8;
	msf |= ((lba % 75) & 0xff) << 0;

	return msf;
}

static int32_t msf_to_lba(uint32_t msf)
{
	int32_t lba = 0;

	lba += ((msf >> 16) & 0xff) * 60 * 75;
	lba += ((msf >> 8) & 0xff) * 75;
	lba += ((msf >> 0) & 0xff);

	lba -= 2 * 75;

	if (lba < 0)
		return 0;

	return lba;
}

static int size_to_track_type()
{
	switch (m_sector_size) {
	case 2048 : return CD_TRACK_MODE1;

	case 2352 : return CD_TRACK_AUDIO;
	}

	fatalerror("Unknown sector mode: %d\n", m_sector_size);
}

static void frame_cb(int param)
{
	if (m_transfer_sectors > 0) {
		if (m_data_ready)
			return;

		read_sector(m_transfer_lba, m_transfer_buffer, size_to_track_type());

		m_transfer_lba++;
		m_transfer_sectors--;
		m_transfer_buffer_pos = 0;

		m_data_ready = true;
		clio_xbus_wr(1);
	} else if (m_status & STATUS_PLAYING) {
		if (cd && cdrom_audio_ended(cd)) audio_end_cb(1);
	}
}

static void stch(int param)
{
}

static void status_change(uint8_t status)
{
	if (m_status != status) {
		m_status = status;

		if (m_status & STATUS_MOTOR) {
			timer_adjust(m_frame_timer, TIME_IN_HZ(75 * m_cdrom_speed), 0, TIME_IN_HZ(75 * m_cdrom_speed));
		} else
			timer_adjust(m_frame_timer, TIME_NEVER, 0, 0);

		timer_adjust(m_stch_timer, TIME_IN_USEC(64 * 3), 0, 0);
	}
}

static void sten(int param)
{
	m_status_ready = true;

	sten_line(0);
}

static void status_enable(uint8_t output_length)
{
	m_input_fifo_pos = 0;
	m_output_fifo_pos = 0;
	m_output_fifo_length = output_length;

	if (m_output_fifo_length > 0) {
		timer_adjust(m_sten_timer, TIME_IN_USEC(64 * 4), 0, 0);
	}
}

static void audio_end_cb(int state)
{
	if (!state)
		return;

	status_change(m_status & ~STATUS_PLAYING);
}

uint8_t cr560b_read(void)
{
	uint8_t data = 0xff;

	if (!m_enabled) {
		return data;
	}

	if (m_cmd) {
		if (m_status_ready) {
			data = m_output_fifo[m_output_fifo_pos];

			m_output_fifo[m_output_fifo_pos++] = 0x00;

			if (m_output_fifo_pos < m_output_fifo_length) {
				sten_line(0);
			} else {
				m_status_ready = false;
				sten_line(1);
			}
		}
	} else {
		if (m_data_ready) {
			data = m_transfer_buffer[m_transfer_buffer_pos];
			m_transfer_length--;

			if (++m_transfer_buffer_pos == m_sector_size) {
				m_data_ready = false;
				clio_xbus_wr(0);

				if (m_transfer_sectors == 0) {
					status_change(m_status | STATUS_SUCCESS);

					m_output_fifo[0] = 0x10;
					m_output_fifo[1] = m_status;
					status_enable(2);
				}
			}
		} else
			logerror("cr560b.cpp: read data while not ready");
	}

	return data;
}

void cr560b_write(uint8_t data)
{
	if (!m_enabled || !m_cmd) {
		return;
	}

	m_input_fifo[m_input_fifo_pos++] = data;

	if (m_input_fifo_pos == 1 && m_input_fifo[0] == 0x08) {
		status_enable(0);
		return;
	}

	if (m_input_fifo_pos != 7)
		return;

	switch (m_input_fifo[0]) {
	case 0x01 : cmd_seek(); break;
	case 0x02 : cmd_motor_on(); break;
	case 0x03 : cmd_motor_off(); break;

	case 0x05 : cmd_read_status(); break;

	case 0x09 : cmd_set_mode(); break;

	case 0x0e : cmd_play_msf(); break;
	case 0x0f : cmd_play_track(); break;
	case 0x10 : cmd_read(); break;

	case 0x80 : cmd_data_path_check(); break;

	case 0x82 : cmd_read_error(); break;
	case 0x83 : cmd_version(); break;

	case 0x85 : cmd_read_capacity(); break;

	case 0x8b : cmd_read_disc_info(); break;
	case 0x8c : cmd_read_toc(); break;
	case 0x8d : cmd_read_session_info(); break;

	default :
	{
		logerror("cr560b.cpp: unknown command %02x", m_input_fifo[0]);

		m_output_fifo[0] = m_input_fifo[0];
		m_output_fifo[1] = m_status | STATUS_ERROR;
		status_enable(2);
		break;
	}
	}
}

void cr560b_cmd_w(int state)
{
	m_cmd = !(bool)(state);
}

void cr560b_enable_w(int state)
{
	m_enabled = !(bool)(state);
}

static void cmd_seek()
{
	const u8 seek_mode = m_input_fifo[1];
	const u32 param = (m_input_fifo[2] << 16) | (m_input_fifo[3] << 8) | (m_input_fifo[4]);

	switch (seek_mode) {
	case 0x00 :

		break;
	case 0x02 :

		break;
	default :

		break;
	}

	u8 status = m_status;
	status |= STATUS_MOTOR;
	m_output_fifo[0] = 0x01;
	m_output_fifo[1] = status;

	status_change(status);
	status_enable(2);
}

static void cmd_read_status()
{
	u8 status = m_status;
	status &= ~STATUS_SUCCESS;
	m_output_fifo[0] = 0x05;
	m_output_fifo[1] = status;

	status_change(status);
	status_enable(2);
}

static void cmd_motor_on()
{
	u8 status = m_status;
	status |= STATUS_MOTOR | STATUS_SUCCESS;
	m_output_fifo[0] = 0x02;
	m_output_fifo[1] = status;

	status_change(status);
	status_enable(2);
}

static void cmd_motor_off()
{
	u8 status = m_status;
	status &= ~STATUS_MOTOR;
	m_output_fifo[0] = 0x03;
	m_output_fifo[1] = status;

	status_change(status);
	status_enable(2);
}

static void cmd_set_mode()
{
	u8 status = m_status;

	switch (m_input_fifo[1]) {
	case 0x00 :

		m_sector_size = (m_input_fifo[3] << 8) | m_input_fifo[4];

		break;
	case 0x01 :

		break;
	case 0x02 :

		break;
	case 0x03 :
		m_cdrom_speed = BIT(m_input_fifo[2], 7) + 1;

		if (m_cdrom_speed == 2)
			status |= STATUS_DOUBLE_SPEED;
		else
			status &= ~STATUS_DOUBLE_SPEED;
		break;
	case 0x04 :

		break;

	default :

		break;
	}

	status |= STATUS_SUCCESS;
	m_output_fifo[0] = 0x09;
	m_output_fifo[1] = status;

	status_change(status);
	status_enable(2);
}

static void cmd_play_msf()
{
	uint8_t status = m_status;

	uint32_t start = (m_input_fifo[1] << 16) | (m_input_fifo[2] << 8) | (m_input_fifo[3] << 0);
	uint32_t end = (m_input_fifo[4] << 16) | (m_input_fifo[5] << 8) | (m_input_fifo[6] << 0);

	int32_t start_lba = msf_to_lba(start);
	int32_t end_lba = msf_to_lba(end);

	if (end == 0xffffff)
		end_lba = get_track_start(0xaa) - 1;

	if (start == 0 && end == 0) {
		if (cd && cdrom_audio_active(cd))
			status |= STATUS_SUCCESS;

		stop_audio();

		status &= ~STATUS_PLAYING;
		status &= ~STATUS_MOTOR;
	} else if (start_lba < end_lba) {
		start_audio(start_lba, end_lba - start_lba);

		status |= STATUS_PLAYING;
		status |= STATUS_MOTOR;
	} else {
		status |= STATUS_ERROR;
	}

	m_output_fifo[0] = 0x0e;
	m_output_fifo[1] = status;
	status_change(status);
	status_enable(2);
}

static void cmd_play_track()
{
	uint8_t start_track = m_input_fifo[1];
	uint8_t start_index = m_input_fifo[2];
	uint8_t end_track = m_input_fifo[3];
	uint8_t end_index = m_input_fifo[4];

	uint32_t start_lba = get_track_start(start_track - 1);
	uint32_t end_lba = get_track_start(end_track - 1) - 1;

	start_audio(start_lba, end_lba - start_lba);

	u8 status = m_status;
	status |= STATUS_PLAYING;
	status |= STATUS_MOTOR;

	m_output_fifo[0] = 0x0f;
	m_output_fifo[1] = status;

	status_change(status);
	status_enable(2);
}

static void cmd_read()
{
	u8 read_mode = m_input_fifo[4];

	if (read_mode & 0xfe)
		fatalerror("Unknown read mode %02x", read_mode);

	u32 start_sector = (m_input_fifo[1] << 16) | (m_input_fifo[2] << 8) | (m_input_fifo[3] << 0);

	if (read_mode == 0) {
		start_sector = msf_to_lba(start_sector);
	}

	m_transfer_lba = start_sector;
	m_transfer_sectors = (m_input_fifo[5] << 8) | (m_input_fifo[6] << 0);
	m_transfer_length = m_transfer_sectors * m_sector_size;

	stop_audio();

	uint8_t status = m_status;

	status &= ~STATUS_PLAYING;
	status |= STATUS_MOTOR;

	status_change(status);
	m_input_fifo_pos = 0;
}

static void cmd_data_path_check()
{
	m_output_fifo[0] = 0x80;
	m_output_fifo[1] = 0xaa;
	m_output_fifo[2] = 0x55;
	m_output_fifo[3] = m_status;

	status_enable(4);
}

static void cmd_read_error()
{
	uint8_t status = m_status;

	m_output_fifo[0] = 0x82;
	m_output_fifo[1] = 0x00;
	m_output_fifo[2] = 0x00;
	m_output_fifo[3] = 0x00;
	m_output_fifo[4] = 0x00;
	m_output_fifo[5] = 0x00;
	m_output_fifo[6] = 0x00;
	m_output_fifo[7] = 0x00;
	m_output_fifo[8] = 0x00;
	m_output_fifo[9] = status;

	status_change(status);
	status_enable(10);
}

static void cmd_version()
{
	m_output_fifo[0] = 0x83;
	m_output_fifo[1] = 0x00;
	m_output_fifo[2] = 0x10;
	m_output_fifo[3] = 0x00;
	m_output_fifo[4] = 0x01;
	m_output_fifo[5] = 0x00;
	m_output_fifo[6] = 0x00;
	m_output_fifo[7] = 0x00;
	m_output_fifo[8] = 0x00;
	m_output_fifo[9] = 0x00;
	m_output_fifo[10] = 0x00;
	m_output_fifo[11] = m_status;

	status_enable(12);
}

static void cmd_read_capacity()
{
	u8 status = m_status;

	m_output_fifo[0] = 0x85;
	if ((cd != 0)) {
		uint32_t track_start = get_track_start(0xaa);

		track_start = lba_to_msf(track_start);

		status |= STATUS_READY;

		m_output_fifo[1] = 0;
		m_output_fifo[2] = track_start >> 16;
		m_output_fifo[3] = track_start >> 8;
		m_output_fifo[4] = track_start >> 0;
		m_output_fifo[5] = 0;
		m_output_fifo[6] = 0;
		m_output_fifo[7] = status;

		status_enable(8);
	} else {
		status &= ~STATUS_READY;
		status |= STATUS_ERROR;
		m_output_fifo[1] = status;
	}

	status_change(status);
}

static void cmd_read_disc_info()
{
	uint8_t status = m_status;

	m_output_fifo[0] = 0x8b;

	if ((cd != 0)) {
		uint8_t last_track = get_last_track();
		uint32_t last_lba = get_track_start(0xaa);
		uint32_t last_msf = lba_to_msf(last_lba);

		status |= STATUS_MOTOR | STATUS_SUCCESS;
		status |= STATUS_READY;

		m_output_fifo[1] = 0x00;
		m_output_fifo[2] = 1;
		m_output_fifo[3] = last_track;
		m_output_fifo[4] = last_msf >> 16;
		m_output_fifo[5] = last_msf >> 8;
		m_output_fifo[6] = last_msf >> 0;
		m_output_fifo[7] = status;
		status_change(status);
		status_enable(8);
	} else {
		status &= ~STATUS_READY;
		status |= STATUS_ERROR;
		m_output_fifo[1] = status;
		status_change(status);
		status_enable(2);
	}
}

static void cmd_read_toc()
{
	uint8_t track = m_input_fifo[2];

	uint8_t status = m_status;

	status |= STATUS_MOTOR;

	m_output_fifo[0] = 0x8c;
	if (track > get_last_track() || !(cd != 0)) {
		status &= ~STATUS_READY;
		status |= STATUS_ERROR;
		m_output_fifo[1] = status;
		status_enable(2);
	} else if (track == 0) {
		uint32_t track_start = get_track_start(0xaa);

		track_start = lba_to_msf(track_start);

		status |= STATUS_READY;

		m_output_fifo[1] = 0;
		m_output_fifo[2] = get_adr_control(0xaa);
		m_output_fifo[3] = 1;
		m_output_fifo[4] = get_last_track();
		m_output_fifo[5] = track_start >> 16;
		m_output_fifo[6] = track_start >> 8;
		m_output_fifo[7] = track_start >> 0;
		m_output_fifo[8] = 0;
		m_output_fifo[9] = status;

		status_enable(10);
	} else {
		uint32_t track_start = get_track_start(track - 1);

		status |= STATUS_READY;

		track_start = lba_to_msf(track_start);

		const u8 adr = get_adr_control(track - 1);

		m_output_fifo[1] = 0;
		m_output_fifo[2] = adr;
		m_output_fifo[3] = track;
		m_output_fifo[4] = 0;
		m_output_fifo[5] = track_start >> 16;
		m_output_fifo[6] = track_start >> 8;
		m_output_fifo[7] = track_start >> 0;
		m_output_fifo[8] = 0;
		m_output_fifo[9] = status;

		status_enable(10);
	}

	status_change(status);
}

static void cmd_read_session_info()
{
	u8 status = m_status;

	m_output_fifo[0] = 0x8d;
	if ((cd != 0)) {
		uint32_t track_start = get_track_start(0xaa);

		track_start = lba_to_msf(track_start);

		status |= STATUS_READY;

		m_output_fifo[1] = 0;
		m_output_fifo[2] = track_start >> 16;
		m_output_fifo[3] = track_start >> 8;
		m_output_fifo[4] = track_start >> 0;
		m_output_fifo[5] = 0;
		m_output_fifo[6] = 0;
		m_output_fifo[7] = status;

		status_enable(8);
	} else {
		status |= STATUS_ERROR;
		m_output_fifo[1] = status;
	}

	status_change(status);
}

/**
 * Register the state of the machine
 */
void m3do_cdrom_machine_state_save_register(void)
{
	state_save_register_item_array("3do_cdrom", 0, m_input_fifo);
	state_save_register_item("3do_cdrom", 0, m_input_fifo_pos);
	state_save_register_item_array("3do_cdrom", 0, m_output_fifo);
	state_save_register_item("3do_cdrom", 0, m_output_fifo_pos);
	state_save_register_item("3do_cdrom", 0, m_output_fifo_length);
	state_save_register_item("3do_cdrom", 0, m_status);
	state_save_register_item("3do_cdrom", 0, m_sector_size);
	state_save_register_item("3do_cdrom", 0, m_transfer_lba);
	state_save_register_item("3do_cdrom", 0, m_transfer_sectors);
	state_save_register_item("3do_cdrom", 0, m_transfer_length);
	state_save_register_item_array("3do_cdrom", 0, m_transfer_buffer);
	state_save_register_item("3do_cdrom", 0, m_transfer_buffer_pos);
	state_save_register_item("3do_cdrom", 0, m_cdrom_speed);
	state_save_register_memory("3do_cdrom", 0, "m_enabled", &m_enabled, sizeof(m_enabled), 1);
	state_save_register_memory("3do_cdrom", 0, "m_cmd", &m_cmd, sizeof(m_cmd), 1);
	state_save_register_memory("3do_cdrom", 0, "m_status_ready", &m_status_ready, sizeof(m_status_ready), 1);
	state_save_register_memory("3do_cdrom", 0, "m_data_ready", &m_data_ready, sizeof(m_data_ready), 1);
}

