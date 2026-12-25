// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 files and disc access, for the IOP and the EE.
 *
 * It has the libraries of the IOP for the files, for the disc, and for the hard
 * disk and the additional memory of the arcade board, with the servers that make
 * them available to the EE.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this system. It's derived from the Play! emulator,
 * converted to C. The memory cards are read only, because the games save in the
 * memory of the arcade board.
 */

#include "driver.h"
#include "ps2iop.h"
#include "ps2disc.h"

#include <time.h>

#define SECTOR_SIZE PS2_DISC_SECTOR_SIZE

#define ERROR_NOT_FOUND (-2)
#define ERROR_FILE (-1)

#define DISC_READ_BASE 100 /* us */
#define DISC_READ_SECTOR 500
#define DISC_SEEK 500
#define FRAME_USEC 16666

/*
 * Times of the drive read with the ATA commands. The seek is faster than the real one, but
 * it's at least a frame, because Zoids Infinity frees the memory of the display lists of
 * the current frame, and it reads a file there.
 */
#define ATA_SEEK 16666 /* us */
#define ATA_READ_BASE 100
#define ATA_READ_BYTES 20 /* for each us */

/* status of the drive */
#define STATUS_READING 6
#define STATUS_PAUSED 10
#define STATUS_SEEK 18

#define CALLBACK_READ 1
#define CALLBACK_SEEK 4
#define CALLBACK_STANDBY 5

#define EXT_RAM_BASE 0x40000000

#define SERVER_FILEIO 0x80000001
#define SERVER_PAD 0x80000100
#define SERVER_MC 0x80000400
#define SERVER_CDVD 0x80000592
#define SERVER_CDVD_NCMD 0x80000595
#define SERVER_ACCDVD 0x76500002

#define FILE_MAX 32
#define FILE_BASE 3 /* the first ones are for the console */
#define PFS_MAX 4

enum {
	FILE_FREE,
	FILE_NULL, /* always empty */
	FILE_CARD,
	FILE_DISC,
	FILE_ROM,
	FILE_PFS,
	FILE_CARD_DIR,
	FILE_HDD_DIR,
	FILE_PFS_DIR
};

struct ps2_io_file {
	UINT32 type;
	UINT32 base; /* sector, cluster, offset or mount */
	UINT32 position;
	UINT32 position_high;
	UINT32 size;
	UINT32 size_high;
	struct ps2_pfs_inode inode;
};

static struct {
	struct ps2_io_file file[FILE_MAX];
	struct ps2_hdd_partition mount[PFS_MAX];
	UINT32 result[2]; /* addresses of the answers of the newer file servers */
	UINT32 pending; /* size of the pending answer */
	UINT32 pending_file;
	UINT32 pending_data[8];
	UINT32 busy; /* operation of the disc in progress */
	UINT32 status;
	UINT32 callback;
	UINT32 stream; /* sector */
	UINT32 stream_size;
	UINT32 streaming;
	UINT32 command; /* command of the EE in progress */
	UINT32 command_sector;
	UINT32 command_count;
	UINT32 command_address;
	UINT32 card_known;
	UINT32 card_index; /* next entry of the directory */
	UINT32 ata_next; /* sector after the last one read */
} io;

static mame_timer* disc_timer;
static mame_timer* command_timer;
static mame_timer* card_timer;

static void* ee_ptr(UINT32 address)
{
	return ps2_ram + (address & (ps2_ram_size - 1));
}

/*
 * Files
 */

static const char* device_path(const char* path, const char* device, UINT32* unit)
{
	UINT32 n = strlen(device);

	if (mame_strnicmp(path, device, n) != 0)
		return 0;
	path += n;
	*unit = 0;
	while (isdigit((unsigned char)*path))
		*unit = *unit * 10 + *path++ - '0';
	return *path == ':' ? path + 1 : 0;
}

/**
 * Find a file in the ROM of the BIOS.
 */
static int rom_find(const char* name, UINT32* base, UINT32* size)
{
	const UINT8* rom = memory_region(REGION_USER1);
	UINT32 length = memory_region_length(REGION_USER1);
	UINT32 directory, offset, i;

	for (directory = 0; directory + 16 < length; directory += 16) {
		if (memcmp(rom + directory, "RESET\0\0\0\0\0", 10) == 0)
			break;
	}

	offset = 0;
	for (i = directory; i + 16 < length && rom[i]; i += 16) {
		UINT32 n = rom[i + 12] | (rom[i + 13] << 8) | (rom[i + 14] << 16);
		if (strlen(name) <= 10 && strncmp((const char*)rom + i, name, 10) == 0) {
			*base = offset;
			*size = n;
			return offset + n <= length;
		}
		offset += (n + 15) & ~15;
	}

	return 0;
}

static int file_alloc(void)
{
	int i;

	for (i = 0; i < FILE_MAX; ++i) {
		if (io.file[i].type == FILE_FREE) {
			memset(&io.file[i], 0, sizeof(io.file[i]));
			return i;
		}
	}

	logerror("ps2io: Too many files\n");
	return -1;
}

static struct ps2_io_file* file_get(int fd)
{
	fd -= FILE_BASE;
	if (fd < 0 || fd >= FILE_MAX || io.file[fd].type == FILE_FREE)
		return 0;
	return &io.file[fd];
}

static UINT64 file_position(const struct ps2_io_file* f)
{
	return ((UINT64)f->position_high << 32) | f->position;
}

static UINT64 file_size(const struct ps2_io_file* f)
{
	return ((UINT64)f->size_high << 32) | f->size;
}

int ps2_io_open(const char* path, UINT32 flags)
{
	struct ps2_io_file* f;
	struct ps2_mc_file card;
	const char* name;
	char trimmed[256];
	UINT32 unit;
	int i;

	/* some games have spaces at the end */
	trimmed[0] = 0;
	strncat(trimmed, path, sizeof(trimmed) - 1);
	i = strlen(trimmed);
	while (i > 0 && trimmed[i - 1] == ' ')
		trimmed[--i] = 0;
	path = trimmed;

	i = file_alloc();
	if (i < 0)
		return ERROR_FILE;
	f = &io.file[i];

	if ((name = device_path(path, "mc", &unit)) != 0 || (name = device_path(path, "ac", &unit)) != 0) {
		if (unit == 0 && !(flags & 2) && ps2_mc_find(name, &card)) {
			f->type = FILE_CARD;
			f->base = card.cluster;
			f->size = card.size;
		}
	} else if (device_path(path, "cdrom", &unit) || device_path(path, "cdfs", &unit)) {
		if (ps2_disc_find(path, &f->base, &f->size))
			f->type = FILE_DISC;
	} else if ((name = device_path(path, "rom", &unit)) != 0) {
		if (unit == 0 && rom_find(name, &f->base, &f->size))
			f->type = FILE_ROM;
	} else if ((name = device_path(path, "pfs", &unit)) != 0) {
		if (unit < PFS_MAX && ps2_pfs_find(&io.mount[unit], name, &f->inode)) {
			f->type = FILE_PFS;
			f->base = unit;
			f->size = f->inode.size_low;
			f->size_high = f->inode.size_high;
		}
	} else if (device_path(path, "hdd", &unit)) {
		/* only to check that the partition exists */
		struct ps2_hdd_partition partition;
		if (ps2_pfs_mount(path, &partition))
			f->type = FILE_NULL;
	} else if (device_path(path, "tty", &unit)) {
		f->type = FILE_NULL;
	}

	if (f->type == FILE_FREE) {
		logerror("ps2io: Open %s flags %x not found\n", path, flags);
		return ERROR_NOT_FOUND;
	}

	logerror("ps2io: Open %s flags %x size %x handle %d\n", path, flags, f->size, i + FILE_BASE);
	return i + FILE_BASE;
}

int ps2_io_close(int fd)
{
	struct ps2_io_file* f = file_get(fd);

	if (!f)
		return ERROR_FILE;
	f->type = FILE_FREE;
	return fd;
}

static void disc_read_bytes(UINT32 sector, UINT32 offset, void* data, UINT32 size)
{
	UINT8* target = data;

	sector += offset / SECTOR_SIZE;
	offset %= SECTOR_SIZE;
	while (size) {
		UINT32 run;
		if (offset == 0 && size >= SECTOR_SIZE) {
			run = size / SECTOR_SIZE;
			ps2_disc_read(sector, run, target);
			sector += run;
			run *= SECTOR_SIZE;
		} else {
			UINT8 buffer[SECTOR_SIZE];
			run = MIN(size, SECTOR_SIZE - offset);
			ps2_disc_read(sector++, 1, buffer);
			memcpy(target, buffer + offset, run);
			offset = 0;
		}
		target += run;
		size -= run;
	}
}

int ps2_io_read(int fd, void* data, UINT32 size)
{
	struct ps2_io_file* f = file_get(fd);
	struct ps2_mc_file card;
	UINT64 position;

	if (!f)
		return ERROR_FILE;

	position = file_position(f);
	if (position >= file_size(f))
		return 0;
	size = MIN(size, file_size(f) - position);

	switch (f->type) {
	case FILE_CARD :
		memset(&card, 0, sizeof(card));
		card.cluster = f->base;
		card.size = f->size;
		size = ps2_mc_read(&card, position, data, size);
		break;
	case FILE_DISC :
		disc_read_bytes(f->base, position, data, size);
		break;
	case FILE_ROM :
		memcpy(data, memory_region(REGION_USER1) + f->base + position, size);
		break;
	case FILE_PFS :
		size = ps2_pfs_read(&io.mount[f->base], &f->inode, position, data, size);
		break;
	default :
		return ERROR_FILE;
	}

	position += size;
	f->position = position;
	f->position_high = position >> 32;
	return size;
}

INT64 ps2_io_seek(int fd, INT64 offset, int whence)
{
	struct ps2_io_file* f = file_get(fd);

	if (!f)
		return ERROR_FILE;

	if (whence == 1)
		offset += file_position(f);
	else if (whence == 2)
		offset += file_size(f);
	if (offset < 0)
		offset = 0;
	if (offset > file_size(f))
		offset = file_size(f);
	f->position = offset;
	f->position_high = offset >> 32;
	return offset;
}

UINT32 ps2_io_size(int fd)
{
	struct ps2_io_file* f = file_get(fd);

	return f ? f->size : 0;
}

/*
 * Directories
 */

#define STAT_FILE 0x21ff
#define STAT_DIR 0x11ff
#define STAT_SIZE 40
#define NAME_SIZE 256

/* words of the status of a file */
enum {
	STAT_MODE,
	STAT_ATTR,
	STAT_SIZE_LOW,
	STAT_CTIME,
	STAT_ATIME = 5,
	STAT_MTIME = 7,
	STAT_SIZE_HIGH = 9,
	STAT_MAX = 10
};

static int io_dopen(const char* path)
{
	struct ps2_io_file* f;
	const char* name;
	UINT32 unit;
	int i = file_alloc();

	if (i < 0)
		return ERROR_FILE;
	f = &io.file[i];

	if (device_path(path, "mc", &unit) || device_path(path, "ac", &unit)) {
		if (unit == 0)
			f->type = FILE_CARD_DIR;
	} else if (device_path(path, "hdd", &unit)) {
		if (unit == 0)
			f->type = FILE_HDD_DIR;
	} else if ((name = device_path(path, "pfs", &unit)) != 0) {
		if (unit < PFS_MAX && ps2_pfs_find(&io.mount[unit], name, &f->inode)) {
			f->type = FILE_PFS_DIR;
			f->base = unit;
		}
	}

	logerror("ps2io: Open directory %s %s\n", path, f->type ? "found" : "not found");
	return f->type ? i + FILE_BASE : ERROR_NOT_FOUND;
}

static void stat_pfs(UINT32* stat, const struct ps2_pfs_inode* inode)
{
	stat[STAT_MODE] = inode->mode_attr & 0xffff;
	stat[STAT_ATTR] = inode->mode_attr >> 16;
	stat[STAT_SIZE_LOW] = inode->size_low;
	stat[STAT_SIZE_HIGH] = inode->size_high;
	memcpy(stat + STAT_CTIME, inode->ctime, 8);
	memcpy(stat + STAT_ATIME, inode->atime, 8);
	memcpy(stat + STAT_MTIME, inode->mtime, 8);
}

/**
 * Read an entry, with the status followed by the name.
 */
static int io_dread(int fd, UINT32* entry)
{
	struct ps2_io_file* f = file_get(fd);
	char* name = (char*)(entry + STAT_MAX);
	struct ps2_mc_file card;
	struct ps2_hdd_partition partition;
	struct ps2_pfs_inode inode;

	memset(entry, 0, STAT_SIZE + NAME_SIZE);
	if (!f)
		return ERROR_FILE;

	switch (f->type) {
	case FILE_CARD_DIR :
		if (!ps2_mc_entry(f->position, &card))
			return 0;
		++f->position;
		entry[STAT_MODE] = (card.mode & PS2_MC_MODE_DIR) ? STAT_DIR : STAT_FILE;
		entry[STAT_SIZE_LOW] = card.size;
		strcpy(name, card.name);
		return 1;
	case FILE_HDD_DIR :
		if (!ps2_hdd_partition(f->position, &partition))
			return 0;
		++f->position;
		entry[STAT_MODE] = partition.type;
		entry[STAT_SIZE_LOW] = partition.length;
		strcpy(name, partition.name);
		return strlen(name) ? strlen(name) : 1;
	case FILE_PFS_DIR :
		if (!ps2_pfs_entry(&io.mount[f->base], &f->inode, &f->position, name, &inode))
			return 0;
		stat_pfs(entry, &inode);
		return strlen(name);
	}

	return ERROR_FILE;
}

static int io_getstat(const char* path, UINT32* stat)
{
	struct ps2_mc_file card;
	struct ps2_pfs_inode inode;
	const char* name;
	UINT32 unit, base, size;

	memset(stat, 0, STAT_SIZE);
	if (device_path(path, "mc", &unit) || device_path(path, "ac", &unit)) {
		if (unit == 0 && ps2_mc_find(path, &card)) {
			stat[STAT_MODE] = STAT_FILE;
			stat[STAT_SIZE_LOW] = card.size;
			return 0;
		}
	} else if (device_path(path, "cdrom", &unit)) {
		if (ps2_disc_find(path, &base, &size)) {
			stat[STAT_MODE] = STAT_FILE;
			stat[STAT_SIZE_LOW] = size;
			return 0;
		}
	} else if ((name = device_path(path, "pfs", &unit)) != 0) {
		if (unit < PFS_MAX && ps2_pfs_find(&io.mount[unit], name, &inode)) {
			stat_pfs(stat, &inode);
			return 0;
		}
	} else if (device_path(path, "hdd", &unit)) {
		struct ps2_hdd_partition partition;
		if (ps2_pfs_mount(path, &partition)) {
			stat[STAT_MODE] = partition.type;
			stat[STAT_SIZE_LOW] = partition.length;
			return 0;
		}
	}

	return ERROR_NOT_FOUND;
}

static int io_mount(const char* target, const char* source)
{
	UINT32 unit;

	logerror("ps2io: Mount %s %s\n", target, source);
	if (!device_path(target, "pfs", &unit) || unit >= PFS_MAX)
		return ERROR_FILE;
	return ps2_pfs_mount(source, &io.mount[unit]) ? 0 : ERROR_NOT_FOUND;
}

static int io_umount(const char* target)
{
	UINT32 unit;

	if (!device_path(target, "pfs", &unit) || unit >= PFS_MAX)
		return ERROR_FILE;
	io.mount[unit].zone = 0;
	return 0;
}

static int io_devctl(const char* path, UINT32 command, const UINT32* input, UINT32* output)
{
	UINT32 unit;

	switch (command) {
	/* disc */
	case 0x4320 : return 0; /* error */
	case 0x4322 : return STATUS_PAUSED;
	case 0x4325 : return 2; /* ready */
	/* hard disk */
	case 0x4801 : /* max sectors of a partition */
	case 0x4802 : /* total sectors */
		return 0x400000;
	case 0x4807 : /* status, 0 if present and formatted */
		return 0;
	case 0x480a : /* free sectors */
		output[0] = 0x400000;
		return 0;
	/* file system */
	case 0x5001 : /* zone size */
		if (device_path(path, "pfs", &unit) && unit < PFS_MAX && io.mount[unit].zone)
			return io.mount[unit].zone;
		return 0x1000000;
	case 0x5002 : /* free zones */
		return 0x10;
	}

	logerror("ps2io: Control %s %x not supported\n", path, command);
	return 0;
}

/*
 * Library ioman
 */

void ps2_iop_lib_ioman(UINT32 function)
{
	const char* name;
	UINT32 id;

	switch (function) {
	case 4 : IOP_V0 = ps2_io_open(IOPSTR(IOP_A0), IOP_A1); break;
	case 5 : IOP_V0 = ps2_io_close(IOP_A0); break;
	case 6 :
		IOP_V0 = ps2_io_read(IOP_A0, ps2_iop_ptr(IOP_A1), IOP_A2);
		break;
	case 7 : /* write */
		if (IOP_A0 < FILE_BASE)
			logerror("iop: %.*s", (int)IOP_A2, IOPSTR(IOP_A1));
		IOP_V0 = IOP_A2;
		break;
	case 8 : IOP_V0 = ps2_io_seek(IOP_A0, (INT32)IOP_A1, IOP_A2); break;
	case 9 : /* ioctl */
	case 10 : /* remove */
	case 11 : /* mkdir */
	case 12 : /* rmdir */
	case 17 : /* chstat */
	case 25 : /* rename */
		IOP_V0 = 0;
		break;
	case 13 : IOP_V0 = io_dopen(IOPSTR(IOP_A0)); break;
	case 14 : IOP_V0 = ps2_io_close(IOP_A0); break;
	case 15 :
		IOP_V0 = io_dread(IOP_A0, ps2_iop_ptr(IOP_A1));
		break;
	case 16 : IOP_V0 = io_getstat(IOPSTR(IOP_A0), ps2_iop_ptr(IOP_A1)); break;
	case 20 : /* AddDrv */
		id = IOP32(IOP_A0);
		name = IOPSTR(id);
		logerror("ps2io: Add device %s\n", name);
		/* the devices of the modules are not used, because they are already here */
		IOP_V0 = 0;
		break;
	case 21 : IOP_V0 = 0; break; /* DelDrv */
	case 31 :
		IOP_V0 = io_devctl(IOPSTR(IOP_A0), IOP_A1, ps2_iop_ptr(IOP_A2), ps2_iop_ptr(IOP32(IOP_SP + 16)));
		break;
	default :
		logerror("ps2io: ioman %d not supported\n", function);
		IOP_V0 = 0;
		break;
	}
}

/*
 * Disc
 */

#define OBJECT_DISC 0x10000001 /* for the threads waiting the disc */

static void disc_done(int param)
{
	UINT32 function = io.busy;

	io.busy = 0;
	io.status = STATUS_PAUSED;
	if (io.callback)
		ps2_iop_call(io.callback, function, 0, 0, 0);
	ps2_iop_block_end(OBJECT_DISC, 0);
}

static void disc_start(UINT32 function, UINT32 usec)
{
	io.busy = function;
	timer_adjust(disc_timer, TIME_IN_USEC(usec), 0, 0);
}

static UINT32 bcd(UINT32 value)
{
	return value / 10 * 16 + value % 10;
}

static void disc_clock(UINT8* clock)
{
	time_t now = time(0);
	const struct tm* t = localtime(&now);

	clock[0] = 0;
	clock[1] = bcd(t->tm_sec);
	clock[2] = bcd(t->tm_min);
	clock[3] = bcd(t->tm_hour);
	clock[4] = 0;
	clock[5] = bcd(t->tm_mday);
	clock[6] = bcd(t->tm_mon + 1);
	clock[7] = bcd(t->tm_year % 100);
}

static UINT32 disc_type(void)
{
	static const UINT8 type[] = { 0x00, 0x12, 0x14 };

	return type[ps2_disc_type()];
}

/**
 * Find a file, with the sector, the size, the name, and the date.
 */
static UINT32 disc_search(UINT32* info, const char* path)
{
	const char* name = strrchr(path, '\\');
	UINT32 sector, size;

	if (!ps2_disc_find(path, &sector, &size)) {
		logerror("ps2io: Search %s not found\n", path);
		return 0;
	}

	info[0] = sector;
	info[1] = size;
	strncpy((char*)(info + 2), name ? name + 1 : path, 15);
	((char*)(info + 2))[15] = 0;
	info[6] = 0;
	info[7] = 0;
	return 1;
}

static UINT32 disc_read(UINT32 sector, UINT32 count, UINT32 address)
{
	if (io.busy)
		return 0;
	if (address)
		ps2_disc_read(sector, count, ps2_iop_ptr(address));
	io.status = STATUS_READING;
	disc_start(CALLBACK_READ, DISC_READ_BASE + count * DISC_READ_SECTOR);
	return 1;
}

static UINT32 disc_sync(UINT32 mode)
{
	if (!io.busy)
		return 0;
	if (mode == 0x00 || mode == 0x10) {
		ps2_iop_block(OBJECT_DISC);
		return 0;
	}
	return 1;
}

static UINT32 disc_seek(void)
{
	disc_start(CALLBACK_SEEK, DISC_SEEK);
	return 1;
}

static UINT32 disc_standby(void)
{
	if (io.callback)
		ps2_iop_call(io.callback, CALLBACK_STANDBY, 0, 0, 0);
	return 1;
}

static UINT32 disc_callback(UINT32 callback)
{
	UINT32 old = io.callback;

	io.callback = callback;
	return old;
}

void ps2_iop_lib_cdvdman(UINT32 function)
{
	UINT32 a0 = IOP_A0;
	UINT32 a1 = IOP_A1;

	switch (function) {
	case 4 : IOP_V0 = 1; break; /* init */
	case 5 : IOP_V0 = disc_standby(); break;
	case 6 : IOP_V0 = disc_read(a0, a1, IOP_A2); break;
	case 7 : IOP_V0 = disc_seek(); break;
	case 8 : IOP_V0 = 0; break; /* error */
	case 10 : /* search file */
	case 84 :
		IOP_V0 = disc_search(ps2_iop_ptr(a0), IOPSTR(a1));
		break;
	case 11 : IOP_V0 = disc_sync(a0); break;
	case 12 : IOP_V0 = disc_type(); break;
	case 13 : /* disk ready */
		io.status = STATUS_PAUSED;
		IOP_V0 = 2;
		break;
	case 14 : /* tray */
		if (a1)
			IOP32(a1) = 0;
		IOP_V0 = 1;
		break;
	case 22 : /* iLink identifier */
		memset(ps2_iop_ptr(a0), 0, 8);
		if (a1)
			IOP32(a1) = 0;
		IOP_V0 = 1;
		break;
	case 24 :
		disc_clock(ps2_iop_ptr(a0));
		IOP_V0 = 1;
		break;
	case 28 : IOP_V0 = io.status; break;
	case 37 : IOP_V0 = disc_callback(a0); break;
	case 44 : IOP_V0 = io.busy == CALLBACK_READ ? SECTOR_SIZE : 0; break;
	case 56 : /* stream init */
		io.stream = 0;
		io.stream_size = a0;
		IOP_V0 = 1;
		break;
	case 57 : /* stream read */
		ps2_disc_read(io.stream, a0, ps2_iop_ptr(a1));
		io.stream += a0;
		if (IOP_A3)
			IOP32(IOP_A3) = 0;
		IOP_V0 = a0;
		break;
	case 58 : /* stream seek */
	case 59 : /* stream start */
	case 77 :
		io.stream = a0;
		IOP_V0 = 1;
		break;
	case 60 : IOP_V0 = io.stream_size; break;
	case 61 : IOP_V0 = 1; break;
	case 64 : /* model */
		strcpy(IOPSTR(a0), "SCPH-30000");
		if (a1)
			IOP32(a1) = 0;
		IOP_V0 = 1;
		break;
	case 75 : IOP_V0 = 1; break;
	case 83 : /* dual layer */
		IOP32(a0) = 0;
		IOP32(a1) = 0;
		IOP_V0 = 1;
		break;
	default :
		logerror("ps2io: cdvdman %d not supported\n", function);
		IOP_V0 = 0;
		break;
	}
}

void ps2_iop_lib_accdvd(UINT32 function)
{
	UINT32 a0 = IOP_A0;
	UINT32 a1 = IOP_A1;

	switch (function) {
	case 10 : IOP_V0 = disc_search(ps2_iop_ptr(a0), IOPSTR(a1)); break;
	case 11 : IOP_V0 = disc_read(a0, a1, IOP_A2); break;
	case 13 : IOP_V0 = disc_callback(a0); break;
	case 16 : IOP_V0 = disc_sync(a0); break;
	case 14 : /* init, with the mode */
	case 17 : IOP_V0 = 1; break;
	case 19 : IOP_V0 = 2; break;
	case 20 : IOP_V0 = 0; break;
	case 21 : IOP_V0 = disc_type(); break;
	case 22 : IOP_V0 = io.status; break;
	case 25 : IOP_V0 = disc_seek(); break;
	case 26 : IOP_V0 = disc_standby(); break;
	case 37 : IOP_V0 = 1; break;
	default :
		logerror("ps2io: accdvd %d not supported\n", function);
		IOP_V0 = 0;
		break;
	}
}

/*
 * Arcade hard disk
 */

#define ATA_READ_DMA 0xc8
#define ATA_READ_DMA_ONCE 0xc9
#define ATA_IDENTIFY 0xec
#define ATAPI_INQUIRY 0x12
#define ATAPI_READ 0x28
#define ATAPI_MODE_SENSE 0x5a
#define ATAPI_SPEED 4234 /* 24X, in KB/s */
#define ATA_SECTOR_SIZE 512

static void ata_identify(UINT16* data)
{
	UINT32 sectors = ps2_hdd_sectors();
	int i;

	memset(data, 0, ATA_SECTOR_SIZE);
	data[0] = 0x0040; /* fixed disk */
	data[1] = MIN(sectors / (16 * 63), 16383); /* cylinders */
	data[3] = 16; /* heads */
	data[6] = 63; /* sectors */
	for (i = 10; i < 20; ++i)
		data[i] = 0x3030; /* serial number */
	for (i = 23; i < 47; ++i)
		data[i] = 0x2020; /* revision, and model */
	data[49] = 0x0300; /* LBA, and DMA */
	data[53] = 0x0006;
	data[60] = sectors;
	data[61] = sectors >> 16;
	data[63] = 0x0007; /* multiword DMA */
	data[80] = 0x003e; /* ATA-5 */
	data[88] = 0x001f; /* ultra DMA */
}

/**
 * Execute a command of the CD drive. Return the bytes transferred.
 */
static UINT32 atapi_packet(const UINT8* packet, UINT8* data, UINT32 size)
{
	UINT32 sector, count;

	if (packet[0] == ATAPI_READ) {
		sector = (packet[2] << 24) | (packet[3] << 16) | (packet[4] << 8) | packet[5];
		count = (packet[7] << 8) | packet[8];
		count = MIN(count, size / SECTOR_SIZE);
		ps2_disc_read(sector, count, data);
		return count * SECTOR_SIZE;
	}

	if (!size)
		return 0;

	memset(data, 0, size);
	if (packet[0] == ATAPI_INQUIRY && size > 1) {
		data[0] = 0x05; /* CD drive */
		data[1] = 0x80; /* removable */
	} else if (packet[0] == ATAPI_MODE_SENSE && size >= 28) {
		/* capabilities page, after the header of 8 bytes */
		data[8] = 0x2a;
		data[9] = 0x12;
		data[16] = ATAPI_SPEED >> 8;
		data[17] = ATAPI_SPEED & 0xff;
		data[22] = ATAPI_SPEED >> 8;
		data[23] = ATAPI_SPEED & 0xff;
	}

	return size;
}

/**
 * Call the callback of a command when the drive completes it.
 */
static void ata_start(const UINT32* context, UINT32 result, UINT32 sector, UINT32 count, UINT32 sector_size)
{
	UINT32 usec = ATA_READ_BASE;

	if (count) {
		usec += count * sector_size / ATA_READ_BYTES;
		if (sector != io.ata_next)
			usec += ATA_SEEK;
		io.ata_next = sector + count;
	}

	ps2_iop_call_delay(context[0], IOP_A0, context[1], result, 0, usec * (PS2_IOP_CLOCK / 1000000), IOP_DONE_NONE);
}

void ps2_iop_lib_acata(UINT32 function)
{
	UINT32* context = ps2_iop_ptr(IOP_A0);
	UINT32 size, i, sector = 0, count = 0;

	switch (function) {
	case 8 : /* setup */
	case 13 : /* setup for packets */
		context[0] = IOP_A1;
		context[1] = IOP_A2;
		IOP_V0 = IOP_A0;
		break;
	case 9 : /* request */
	{
		const UINT16* item = ps2_iop_ptr(IOP_A2);
		UINT32 buffer = IOP32(IOP_SP + 16);
		UINT8 reg[8];

		size = IOP32(IOP_SP + 20);
		memset(reg, 0, sizeof(reg));
		for (i = 0; i < IOP_A3; ++i)
			reg[(item[i] >> 8) & 7] = item[i];
		if (reg[7] == ATA_IDENTIFY) {
			ata_identify(ps2_iop_ptr(buffer));
		} else if (reg[7] == ATA_READ_DMA || reg[7] == ATA_READ_DMA_ONCE) {
			sector = reg[3] | (reg[4] << 8) | (reg[5] << 16) | ((reg[6] & 0x0f) << 24);
			count = reg[2] ? reg[2] : 256;
			ps2_hdd_read(sector, count, ps2_iop_ptr(buffer));
		} else if (size) {
			logerror("ps2io: ATA command %02x not supported\n", reg[7]);
			memset(ps2_iop_ptr(buffer), 0, size);
		}
		ata_start(context, 0, sector, count, ATA_SECTOR_SIZE);
		IOP_V0 = 0;
		break;
	}
	case 14 : /* packet request */
	{
		const UINT8* packet = ps2_iop_ptr(IOP_A2);
		size = atapi_packet(packet, ps2_iop_ptr(IOP_A3), IOP32(IOP_SP + 16));
		if (packet[0] == ATAPI_READ) {
			sector = (packet[2] << 24) | (packet[3] << 16) | (packet[4] << 8) | packet[5];
			count = size / SECTOR_SIZE;
		}
		ata_start(context, size, sector, count, SECTOR_SIZE);
		IOP_V0 = 0;
		break;
	}
	default :
		logerror("ps2io: acata %d not supported\n", function);
		IOP_V0 = 0;
		break;
	}
}

/*
 * Arcade additional memory
 */

void ps2_iop_lib_acram(UINT32 function)
{
	UINT32* handle = ps2_iop_ptr(IOP_A0);

	switch (function) {
	case 8 : /* setup */
		handle[2] = IOP_A1;
		handle[3] = IOP_A2;
		handle[7] = IOP_A3;
		IOP_V0 = IOP_A0;
		break;
	case 9 : /* read */
	case 11 : /* write */
		ps2_ext_ram(IOP_A1, ps2_iop_ptr(IOP_A2), IOP_A3, function == 11);
		if (handle[3])
			IOP32(handle[3]) = ~0;
		if (handle[2])
			ps2_iop_call(handle[2], IOP_A0, handle[3], 0, 0);
		IOP_V0 = 1;
		break;
	default :
		logerror("ps2io: acram %d not supported\n", function);
		IOP_V0 = 0;
		break;
	}
}

/*
 * File server
 */

#define FILE_VERSION_2100 2100
#define FILE_VERSION_2200 2200
#define CMD_FILE_RESULT 0x80000011

static void result_signal(void)
{
	static const UINT32 packet[4] = { 16, 0, CMD_FILE_RESULT, 0 };

	ps2_sif_send(packet, sizeof(packet));
}

/**
 * Write the answer in the memory of the EE.
 */
static void result_write(const void* data, UINT32 size)
{
	if (io.result[0])
		memcpy(ee_ptr(io.result[0]), data, size);
}

static void result_pending(void)
{
	if (io.pending) {
		result_write(io.pending_data, io.pending);
		io.pending = 0;
		result_signal();
	}
}

/**
 * Server of the first versions.
 */
static void file_server_1000(UINT32 function, const UINT32* args, UINT32* ret)
{
	UINT32 entry[(STAT_SIZE + NAME_SIZE + 4) / 4];

	switch (function) {
	case 0 : ret[0] = ps2_io_open((const char*)(args + 1), args[0]); break;
	case 1 : ret[0] = ps2_io_close(args[0]); break;
	case 2 : ret[0] = ps2_io_read(args[0], ee_ptr(args[1]), args[2]); break;
	case 3 :
		if (args[0] < FILE_BASE)
			logerror("ee: %.*s", (int)args[2], (const char*)ee_ptr(args[1]));
		ret[0] = args[2];
		break;
	case 4 : ret[0] = ps2_io_seek(args[0], (INT32)args[1], args[2]); break;
	case 7 : ret[0] = 0; break;
	case 9 : ret[0] = io_dopen((const char*)args); break;
	case 10 : ret[0] = ps2_io_close(args[0]); break;
	case 11 :
		ret[0] = io_dread(args[0], entry);
		memcpy(ee_ptr(args[1]), entry, STAT_SIZE + NAME_SIZE);
		break;
	case 12 : ret[0] = io_getstat((const char*)(args + 1), ee_ptr(args[0])); break;
	default :
		logerror("ps2io: fileio %d not supported\n", function);
		ret[0] = 0;
		break;
	}
}

/**
 * Same as the first versions, but with another argument before the path.
 */
static void file_server_2100(UINT32 function, const UINT32* args, UINT32* ret)
{
	if (function == 0)
		ret[0] = ps2_io_open((const char*)(args + 2), args[0]);
	else
		file_server_1000(function, args, ret);
}

/**
 * Server that writes the answer in a buffer, and then sends a command.
 */
static void file_server_2200(UINT32 function, const UINT32* args, UINT32* ret)
{
	UINT32 reply[128];
	UINT32 size = 32;
	INT64 position;

	memset(reply, 0, sizeof(reply));
	reply[0] = args[0];
	reply[1] = function;
	reply[2] = args[1];
	reply[3] = args[2];
	args += 3;
	ret[0] = 1;

	switch (function) {
	case 0 : reply[4] = ps2_io_open((const char*)(args + 2), args[0]); break;
	case 1 : /* close */
		reply[4] = ps2_io_close(args[0]);
		/* the answer of the read must be sent before */
		if (io.pending && io.pending_file == args[0]) {
			result_pending();
			memcpy(io.pending_data, reply, size);
			io.pending = size;
			return;
		}
		break;
	case 2 : /* read, with the answer at the next frame, that some games expect */
		reply[4] = ps2_io_read(args[0], ee_ptr(args[1]), args[2]);
		if (io.pending_file != args[0])
			result_pending();
		memcpy(io.pending_data, reply, size);
		io.pending = size;
		io.pending_file = args[0];
		return;
	case 3 :
		if (args[0] < FILE_BASE)
			logerror("ee: %.*s", (int)args[2], (const char*)ee_ptr(args[1]));
		reply[4] = args[2];
		break;
	case 4 : reply[4] = ps2_io_seek(args[0], (INT32)args[1], args[2]); break;
	case 9 : reply[4] = io_dopen((const char*)args); break;
	case 10 : reply[4] = ps2_io_close(args[0]); break;
	case 11 : /* the status is longer than the one of the library */
	{
		UINT32 entry[(STAT_SIZE + NAME_SIZE + 4) / 4];
		reply[4] = io_dread(args[0], entry);
		reply[5] = args[1];
		memcpy(reply + 6, entry, STAT_SIZE);
		memcpy(reply + 22, entry + STAT_MAX, NAME_SIZE);
		size = 24 + 64 + NAME_SIZE;
		break;
	}
	case 12 :
		reply[4] = io_getstat((const char*)(args + 1), reply + 6);
		reply[5] = args[0];
		size = 24 + STAT_SIZE;
		break;
	case 20 : reply[4] = io_mount((const char*)args, (const char*)args + 0x400); break;
	case 21 : reply[4] = io_umount((const char*)args); break;
	case 22 : /* 64 bits seek, aligned */
		position = ((UINT64)args[3] << 32) | args[2];
		position = ps2_io_seek(args[0], position, args[4]);
		reply[4] = position;
		reply[5] = position >> 32;
		break;
	case 23 :
		reply[4] = io_devctl((const char*)args, args[0x200], args + 0x100, ee_ptr(args[0x202]));
		break;
	case 6 :
	case 7 :
	case 8 :
	case 13 :
	case 14 :
	case 18 :
	case 19 :
	case 26 :
		/* nothing to do, all is read only */
		break;
	default :
		logerror("ps2io: fileio %d not supported\n", function);
		break;
	}

	result_write(reply, size);
	result_signal();
}

static int fileio_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	UINT32 version = ps2_iop_version();

	if (function == 255) {
		char text[16];
		sprintf(text, "%u....", version);
		memcpy(ret, text, ret_size >= 8 ? 8 : 4);
		if (version >= FILE_VERSION_2200) {
			io.result[0] = args[0];
			io.result[1] = args[1];
		}
	} else if (version < FILE_VERSION_2100) {
		file_server_1000(function, args, ret);
	} else if (version < FILE_VERSION_2200) {
		file_server_2100(function, args, ret);
	} else {
		file_server_2200(function, args, ret);
	}

	return 1;
}

/*
 * Disc servers
 */

enum {
	COMMAND_NONE,
	COMMAND_WAIT, /* only a delay */
	COMMAND_READ,
	COMMAND_READ_IOP,
	COMMAND_READ_STREAM
};

static void command_finish(void)
{
	switch (io.command) {
	case COMMAND_NONE :
		return;
	case COMMAND_READ :
	case COMMAND_READ_STREAM :
		ps2_disc_read(io.command_sector, io.command_count, ee_ptr(io.command_address));
		break;
	case COMMAND_READ_IOP :
		ps2_disc_read(io.command_sector, io.command_count, ps2_iop_ptr(io.command_address));
		break;
	}

	io.command = COMMAND_NONE;
	ps2_sif_reply(SERVER_CDVD_NCMD, 0);
}

static void command_done(int param)
{
	command_finish();
}

static int command_start(UINT32 command, UINT32 sector, UINT32 count, UINT32 address, UINT32 usec)
{
	command_finish();
	io.command = command;
	io.command_sector = sector;
	io.command_count = count;
	io.command_address = address;
	timer_adjust(command_timer, TIME_IN_USEC(usec), 0, 0);
	return 0;
}

static int cdvd_init_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	if (function == 0 && ret_size >= 16)
		ret[3] = 0xff;
	return 1;
}

static int cdvd_s_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	switch (function) {
	case 0x01 :
		ret[0] = 1;
		disc_clock((UINT8*)(ret + 1));
		break;
	case 0x03 : ret[0] = disc_type(); break;
	case 0x04 : ret[0] = 0; break; /* error */
	case 0x05 : /* tray */
		ret[0] = 1;
		ret[1] = 0;
		break;
	case 0x0c : ret[0] = io.streaming ? STATUS_SEEK : STATUS_PAUSED; break;
	case 0x16 : /* break */
	case 0x22 : /* media mode */
		ret[0] = 1;
		break;
	case 0x27 : /* dual layer */
		ret[0] = 1;
		ret[1] = 0;
		if (ret_size >= 12)
			ret[2] = 0;
		break;
	default :
		logerror("ps2io: cdvdfsv S %x not supported\n", function);
		break;
	}
	return 1;
}

static int cdvd_n_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	UINT32 i;

	switch (function) {
	case 0x01 : /* read */
	case 0x0d : /* read in the memory of the IOP */
		if (ret_size >= 4)
			ret[0] = 0;
		return command_start(function == 0x01 ? COMMAND_READ : COMMAND_READ_IOP, args[0], args[1], args[2],
				DISC_READ_BASE + args[1] * DISC_READ_SECTOR);
	case 0x04 : ret[0] = 1; break; /* table of contents */
	case 0x05 : break; /* seek */
	case 0x08 : /* pause */
		return command_start(COMMAND_WAIT, 0, 0, 0, FRAME_USEC);
	case 0x09 : /* stream */
		switch (args[3]) {
		case 1 : /* start */
			io.stream = args[0];
			io.streaming = 1;
			ret[0] = 1;
			break;
		case 2 : /* read */
			ret[0] = args[1];
			io.stream += args[1];
			return command_start(COMMAND_READ_STREAM, io.stream - args[1], args[1], args[2], FRAME_USEC);
		case 3 : /* stop */
			io.streaming = 0;
			ret[0] = 1;
			break;
		case 4 : /* seek */
		case 9 :
			io.stream = args[0];
			ret[0] = 1;
			break;
		case 5 : /* init */
			io.stream_size = args[0];
			ret[0] = 1;
			break;
		case 6 : ret[0] = io.stream_size; break;
		}
		break;
	case 0x0e : /* disk ready */
		if (io.command != COMMAND_NONE) {
			ret[0] = 6;
			break;
		}
		ret[0] = 2;
		return command_start(COMMAND_WAIT, 0, 0, 0, FRAME_USEC);
	case 0x0f : /* read chain */
		for (i = 0; i < 64 && args[0] != ~0 && args[1] != ~0 && args[2] != ~0; ++i, args += 3)
			ps2_disc_read(args[0], args[1], ee_ptr(args[2]));
		return command_start(COMMAND_WAIT, 0, 0, 0, FRAME_USEC);
	default :
		logerror("ps2io: cdvdfsv N %x not supported\n", function);
		break;
	}
	return 1;
}

static int cdvd_poweroff_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	/* the answer is sent only at the power off */
	return function != 1;
}

static int cdvd_search_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	UINT32 info[8];

	if (function == 0) {
		ret[0] = disc_search(info, (const char*)args + (args_size == 0x124 ? 0x20 : 0x24));
		if (ret[0]) {
			args[0] = info[0];
			args[1] = info[1];
		}
	}
	return 1;
}

static int cdvd_ready_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	if (function == 0) {
		/* some games use it without waiting the end of the previous command */
		command_finish();
		ret[0] = 2;
	}
	return 1;
}

static int accdvd_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	UINT32 info[8];
	UINT32 i;

	switch (function) {
	case 0x02 : ret[1] = 2; break;
	case 0x03 : ret[1] = disc_type(); break;
	case 0x05 :
	case 0x07 :
	case 0x0d : /* seek */
		ret[1] = 1;
		break;
	case 0x09 : /* read in the memory of the EE */
		ps2_disc_read(args[0], args[1], ee_ptr(args[2]));
		ret[1] = 1;
		break;
	case 0x0a : /* read in the memory of the IOP, or in the additional one */
		if (args[2] >= EXT_RAM_BASE) {
			for (i = 0; i < args[1]; ++i) {
				UINT8 buffer[SECTOR_SIZE];
				ps2_disc_read(args[0] + i, 1, buffer);
				ps2_ext_ram(args[2] - EXT_RAM_BASE + i * SECTOR_SIZE, buffer, SECTOR_SIZE, 1);
			}
		} else {
			ps2_disc_read(args[0], args[1], ps2_iop_ptr(args[2]));
		}
		ret[1] = 1;
		break;
	case 0x0b : ret[1] = 0; break;
	case 0x0c : /* search */
		memset(info, 0, sizeof(info));
		ret[0] = 0;
		ret[1] = disc_search(info, ee_ptr(args[0]));
		ret[4] = info[0];
		ret[5] = info[1];
		ret[10] = ~0;
		ret[11] = ~0;
		break;
	case 0x0f : ret[1] = 2; break;
	case 0x13 : /* stream read */
		ps2_disc_read(io.stream, args[0], ee_ptr(args[2]));
		io.stream += args[0];
		if (args[3])
			*(UINT32*)ee_ptr(args[3]) = 0;
		break;
	case 0x15 : /* stream seek */
		io.stream = args[0];
		ret[1] = 1;
		break;
	case 0x1a :
		ret[0] = 0;
		ret[1] = 1;
		disc_clock((UINT8*)(ret + 2));
		break;
	default :
		logerror("ps2io: accdvd server %x not supported\n", function);
		break;
	}

	return 1;
}

/*
 * Controller and memory card servers
 */

static int pad_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	if (args[0] == 0x10)
		ret[3] = 1;
	else if (args[0] == 0x12)
		ret[3] = 0x400;
	return 1;
}

#define CARD_NO_ENTRY (-4)
#define CARD_DENIED (-5)

static int card_match(const char* pattern, const char* name)
{
	while (*pattern) {
		if (*pattern == '*') {
			do {
				if (card_match(pattern + 1, name))
					return 1;
			} while (*name++);
			return 0;
		}
		if (!*name || (*pattern != '?' && tolower((unsigned char)*pattern) != tolower((unsigned char)*name)))
			return 0;
		++pattern;
		++name;
	}
	return !*name;
}

/**
 * List the files. Each entry has the creation and the modification time, the
 * size, the attributes, and the name.
 */
static UINT32 card_directory(const UINT32* args)
{
	const char* pattern = (const char*)(args + 5);
	UINT32* entry = ee_ptr(args[4]);
	struct ps2_mc_file card;
	UINT32 count = 0;

	if (args[2] == 0)
		io.card_index = 0;
	while (*pattern == '/')
		++pattern;
	while (count < args[3] && ps2_mc_entry(io.card_index, &card)) {
		++io.card_index;
		if (!card_match(pattern, card.name))
			continue;
		memset(entry, 0, 64);
		memcpy(entry, card.created, 8);
		memcpy(entry + 2, card.modified, 8);
		entry[4] = card.size;
		entry[5] = card.mode & 0xffff;
		memcpy(entry + 8, card.name, 32);
		entry += 16;
		++count;
	}

	return count;
}

static int card_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	/* only the first slot is present */
	int present = args[0] == 0;
	UINT32* info;
	char path[256];

	switch (function) {
	case 0x01 : /* information */
	case 0x78 :
		if (args[1] != 0) {
			ret[0] = -1;
			break;
		}
		info = ee_ptr(args[7]);
		if (args[5])
			info[0] = 2;
		if (args[4])
			info[1] = 0x2000;
		if (args[3])
			info[0x24] = 1;
		ret[0] = io.card_known ? 0 : -1;
		io.card_known = 1;
		break;
	case 0x02 : /* open */
	case 0x71 :
		path[0] = 0;
		strcpy(path, "mc0:");
		strncat(path, (const char*)(args + 5), sizeof(path) - 5);
		ret[0] = present ? ps2_io_open(path, args[2]) : -1;
		if ((INT32)ret[0] < 0 && present)
			ret[0] = CARD_NO_ENTRY;
		break;
	case 0x03 : /* close */
	case 0x72 :
		ret[0] = ps2_io_close(args[0]) < 0 ? -1 : 0;
		break;
	case 0x04 : ret[0] = ps2_io_seek(args[0], (INT32)args[4], args[5]); break;
	case 0x05 : /* read */
	case 0x73 :
		if (args[7]) {
			info = ee_ptr(args[7]);
			info[0] = 0;
			info[1] = 0;
		}
		ret[0] = file_get(args[0]) ? ps2_io_read(args[0], ee_ptr(args[6]), args[3]) : CARD_DENIED;
		break;
	case 0x06 : /* write */
	case 0x74 :
	case 0x1b :
		ret[0] = CARD_DENIED;
		break;
	case 0x0a : /* flush */
	case 0x7a :
	case 0x14 : /* thread priority */
		ret[0] = 0;
		break;
	case 0x0c : /* change directory */
		if (args[4])
			strcpy(ee_ptr(args[4]), "/");
		ret[0] = 0;
		break;
	case 0x0d : /* list */
	case 0x76 :
		ret[0] = present ? card_directory(args) : -1;
		break;
	case 0x0e :
	case 0x7c :
	case 0x0f :
	case 0x79 :
		ret[0] = CARD_DENIED;
		break;
	case 0x12 : ret[0] = 0xfe; break; /* free entries */
	case 0x15 : ret[0] = 1; break; /* slots */
	case 0x16 : /* fast read */
		if (!file_get(args[0]))
			ret[0] = -1;
		else
			ret[0] = ps2_io_read(args[0], ee_ptr(args[6]), args[3]);
		logerror("ps2io: Memory card fast read\n");
		break;
	case 0xfe : /* init */
	case 0x70 :
		ret[0] = 0;
		ret[1] = 0x20a;
		ret[2] = 0x20e;
		break;
	default :
		logerror("ps2io: mcserv %x not supported\n", function);
		return 1;
	}

	/* some games are not ready to receive an immediate answer */
	timer_adjust(card_timer, PS2_IOP_TIME(100000), 0, 0);
	return 0;
}

static void card_done(int param)
{
	ps2_sif_reply(SERVER_MC, 0);
}

void ps2_io_vblank(void)
{
	result_pending();
}

void ps2_io_reboot(void)
{
	int i;

	for (i = 0; i < FILE_MAX; ++i)
		io.file[i].type = FILE_FREE;
	io.pending = 0;
	io.result[0] = 0;
	io.busy = 0;
	io.status = STATUS_PAUSED;
	io.callback = 0;
	io.streaming = 0;
	io.command = COMMAND_NONE;
	timer_adjust(disc_timer, TIME_NEVER, 0, 0);
	timer_adjust(command_timer, TIME_NEVER, 0, 0);
	timer_adjust(card_timer, TIME_NEVER, 0, 0);
}

void ps2_io_reset(void)
{
	memset(&io, 0, sizeof(io));
	ps2_io_reboot();
}

void ps2_io_init(void)
{
	static const UINT8 pad[4] = { 0x00, 0x01, 0x0f, 0x1f };
	UINT32* state = (UINT32*)&io;
	int i;

	ps2_disc_init();
	disc_timer = timer_alloc(disc_done);
	command_timer = timer_alloc(command_done);
	card_timer = timer_alloc(card_done);

	ps2_sif_register(SERVER_FILEIO, fileio_server);
	ps2_sif_register(SERVER_CDVD, cdvd_init_server);
	ps2_sif_register(SERVER_CDVD + 1, cdvd_s_server);
	ps2_sif_register(SERVER_CDVD_NCMD, cdvd_n_server);
	ps2_sif_register(SERVER_CDVD + 4, cdvd_poweroff_server);
	ps2_sif_register(SERVER_CDVD + 5, cdvd_search_server);
	ps2_sif_register(SERVER_CDVD + 8, cdvd_ready_server);
	ps2_sif_register(SERVER_CDVD + 10, cdvd_ready_server);
	ps2_sif_register(SERVER_ACCDVD, accdvd_server);
	ps2_sif_register(SERVER_MC, card_server);
	for (i = 0; i < 4; ++i)
		ps2_sif_register(SERVER_PAD + pad[i], pad_server);

	state_save_register_item_pointer("ps2io", 0, state, sizeof(io) / 4);
}

