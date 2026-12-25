// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 disc and hard disk.
 *
 * The CD and the DVD use the ISO 9660 file system. The hard disk has partitions
 * in the APA format, with the PFS file system.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this system. The hard disk part is derived from the Play!
 * emulator, converted to C.
 */

#include "driver.h"
#include "cdrom.h"
#include "ps2.h"
#include "ps2disc.h"

/* set to 1 to log the reads */
#define LOG_READ 0

#define SECTOR_SIZE PS2_DISC_SECTOR_SIZE

static chd_file* image;
static cdrom_file* cdrom;
static UINT8* cache; /* last hunk */
static UINT32 cache_index;
static UINT32 cache_size;
static int raw; /* image with the raw sectors of a CD */

/* position of the data in the raw images, that miss the first 64 bytes */
#define RAW_SECTOR_SIZE 2352
#define RAW_OFFSET (24 - 64)

/**
 * Read bytes from an image without the CD structure.
 */
static void image_read(UINT64 offset, void* data, UINT32 size)
{
	UINT8* target = data;

	while (size) {
		UINT32 index = offset / cache_size;
		UINT32 begin = offset % cache_size;
		UINT32 run = MIN(size, cache_size - begin);

		if (index != cache_index) {
			cache_index = index;
			if (chd_read(image, index, cache) != CHDERR_NONE) {
				memset(cache, 0, cache_size);
				cache_index = ~0;
			}
		}
		memcpy(target, cache + begin, run);
		target += run;
		offset += run;
		size -= run;
	}
}

void ps2_disc_read(UINT32 sector, UINT32 count, void* data)
{
	UINT8* target = data;

	if (LOG_READ)
		logerror("ps2disc: Read sector %d count %d\n", sector, count);

	if (cdrom) {
		/* one at time, because with more it uses the size of the raw sectors */
		while (count--) {
			if (cdrom_read_data(cdrom, sector++, 1, target, CD_TRACK_MODE1) != 1)
				memset(target, 0, SECTOR_SIZE);
			target += SECTOR_SIZE;
		}
	} else if (raw) {
		for (; count; --count) {
			if (sector)
				image_read((UINT64)sector * RAW_SECTOR_SIZE + RAW_OFFSET, target, SECTOR_SIZE);
			else
				memset(target, 0, SECTOR_SIZE); /* not complete */
			target += SECTOR_SIZE;
			++sector;
		}
	} else if (image) {
		image_read((UINT64)sector * SECTOR_SIZE, data, count * SECTOR_SIZE);
	} else {
		memset(data, 0, count * SECTOR_SIZE);
	}
}

int ps2_disc_type(void)
{
	return !image ? PS2_DISC_NONE : cdrom || raw ? PS2_DISC_CD : PS2_DISC_DVD;
}

/*
 * ISO 9660
 */

static UINT32 get32(const UINT8* p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((UINT32)p[3] << 24);
}

int ps2_disc_find(const char* path, UINT32* sector, UINT32* size)
{
	const char* device = strchr(path, ':');
	UINT8 data[SECTOR_SIZE];
	UINT32 position, length;

	if (!image)
		return 0;
	if (device)
		path = device + 1;

	ps2_disc_read(16, 1, data);
	if (memcmp(data + 1, "CD001", 5) != 0)
		return 0;
	position = get32(data + 156 + 2);
	length = get32(data + 156 + 10);

	for (;;) {
		char name[64];
		UINT32 n = 0;
		UINT32 offset;
		int found = 0;

		while (*path == '/' || *path == '\\')
			++path;
		if (!*path)
			break;
		while (*path && *path != '/' && *path != '\\' && *path != ';') {
			if (n < sizeof(name) - 1)
				name[n++] = *path;
			++path;
		}
		if (n && name[n - 1] == '.')
			--n;
		name[n] = 0;
		/* ignore the version */
		while (*path && *path != '/' && *path != '\\')
			++path;

		for (offset = 0; offset < length && !found; offset += SECTOR_SIZE) {
			UINT32 i = 0;
			ps2_disc_read(position + offset / SECTOR_SIZE, 1, data);
			while (i < SECTOR_SIZE && data[i]) {
				const UINT8* record = data + i;
				UINT32 name_size = record[32];
				const char* end = memchr(record + 33, ';', name_size);
				if (end)
					name_size = end - (const char*)record - 33;
				if (name_size && record[33 + name_size - 1] == '.')
					--name_size;
				if (name_size == n && mame_strnicmp((const char*)record + 33, name, n) == 0) {
					position = get32(record + 2);
					length = get32(record + 10);
					found = 1;
					break;
				}
				i += data[i];
			}
		}
		if (!found)
			return 0;
	}

	*sector = position;
	*size = length;
	return 1;
}

/*
 * Hard disk
 */

#define HDD_SECTOR_SIZE 512
#define APA_MAGIC 0x415041
#define PFS_SUPERBLOCK 8192
#define PFS_DIRECTORY_SIZE 512

void ps2_hdd_read(UINT32 sector, UINT32 count, void* data)
{
	if (LOG_READ)
		logerror("ps2disc: Read hard disk sector %d count %d\n", sector, count);

	if (cdrom) {
		/* some hard disks are stored as a CD */
		UINT8 buffer[SECTOR_SIZE];
		UINT8* target = data;
		UINT32 last = ~0;
		for (; count; --count, ++sector, target += HDD_SECTOR_SIZE) {
			UINT32 frame = sector / (SECTOR_SIZE / HDD_SECTOR_SIZE);
			if (frame != last)
				ps2_disc_read(frame, 1, buffer);
			last = frame;
			memcpy(target, buffer + sector % (SECTOR_SIZE / HDD_SECTOR_SIZE) * HDD_SECTOR_SIZE, HDD_SECTOR_SIZE);
		}
	} else if (image) {
		image_read((UINT64)sector * HDD_SECTOR_SIZE, data, count * HDD_SECTOR_SIZE);
	} else {
		memset(data, 0, count * HDD_SECTOR_SIZE);
	}
}

UINT32 ps2_hdd_sectors(void)
{
	if (cdrom)
		return cdrom_get_track_start(cdrom, 0xaa, 0) * (SECTOR_SIZE / HDD_SECTOR_SIZE);

	return image ? chd_get_header(image)->logicalbytes / HDD_SECTOR_SIZE : 0;
}

int ps2_hdd_partition(UINT32 index, struct ps2_hdd_partition* partition)
{
	UINT32 header[256];
	UINT32 sector = 0;

	for (;;) {
		ps2_hdd_read(sector, 2, header);
		if (header[1] != APA_MAGIC)
			return 0;
		if (index-- == 0)
			break;
		sector = header[2];
		if (sector == 0)
			return 0;
	}

	memset(partition, 0, sizeof(*partition));
	memcpy(partition->name, header + 4, 32);
	partition->start[0] = header[16];
	partition->length = header[17];
	partition->type = header[18];
	/* the additional parts are at the end of the header */
	for (index = 0; index < PS2_HDD_PART_MAX - 1; ++index)
		partition->start[index + 1] = header[128 + index * 2];

	return 1;
}

int ps2_pfs_mount(const char* name, struct ps2_hdd_partition* partition)
{
	const char* device = strchr(name, ':');
	UINT32 block[HDD_SECTOR_SIZE / 4];
	char id[33];
	UINT32 i;

	if (device)
		name = device + 1;
	for (i = 0; i < 32 && name[i] && name[i] != ','; ++i)
		id[i] = name[i];
	id[i] = 0;

	for (i = 0; ps2_hdd_partition(i, partition); ++i) {
		if (strcmp(partition->name, id) != 0)
			continue;
		ps2_hdd_read(partition->start[0] + PFS_SUPERBLOCK, 1, block);
		partition->zone = block[4];
		partition->root = block[8];
		partition->root_part = block[9] & 0xffff;
		return partition->zone != 0;
	}

	partition->zone = 0;
	return 0;
}

static UINT32 pfs_sector(const struct ps2_hdd_partition* partition, UINT32 number, UINT32 part)
{
	return partition->start[part % PS2_HDD_PART_MAX] + number * (partition->zone / HDD_SECTOR_SIZE);
}

static int pfs_entry(const struct ps2_hdd_partition* partition, const struct ps2_pfs_inode* directory, UINT32* offset, char* name, struct ps2_pfs_inode* inode)
{
	for (;;) {
		UINT8 data[PFS_DIRECTORY_SIZE];
		UINT32 position = *offset % PFS_DIRECTORY_SIZE;
		UINT32 length;

		if (*offset >= directory->size_low)
			return 0;
		ps2_pfs_read(partition, directory, *offset - position, data, sizeof(data));
		length = (data[position + 6] | (data[position + 7] << 8)) & 0xfff;
		if (length == 0) {
			/* next block */
			*offset += PFS_DIRECTORY_SIZE - position;
			continue;
		}
		*offset += length;
		if (data[position + 5] == 0)
			continue;
		length = data[position + 5];
		memcpy(name, data + position + 8, length);
		name[length] = 0;
		ps2_hdd_read(pfs_sector(partition, get32(data + position), data[position + 4]), 2, inode);
		return 1;
	}
}

int ps2_pfs_find(const struct ps2_hdd_partition* partition, const char* path, struct ps2_pfs_inode* inode)
{
	const char* device = strchr(path, ':');

	if (!partition->zone)
		return 0;
	if (device)
		path = device + 1;
	ps2_hdd_read(pfs_sector(partition, partition->root, partition->root_part), 2, inode);

	for (;;) {
		struct ps2_pfs_inode directory = *inode;
		char name[256];
		UINT32 offset = 0;
		UINT32 n;

		while (*path == '/')
			++path;
		n = strcspn(path, "/");
		if (!n)
			return 1;
		do {
			if (!pfs_entry(partition, &directory, &offset, name, inode))
				return 0;
		} while (strlen(name) != n || memcmp(name, path, n) != 0);
		path += n;
	}
}

int ps2_pfs_entry(const struct ps2_hdd_partition* partition, const struct ps2_pfs_inode* directory, UINT32* offset, char* name, struct ps2_pfs_inode* inode)
{
	return pfs_entry(partition, directory, offset, name, inode);
}

UINT32 ps2_pfs_read(const struct ps2_hdd_partition* partition, const struct ps2_pfs_inode* inode, UINT64 offset, void* data, UINT32 size)
{
	UINT64 length = ((UINT64)inode->size_high << 32) | inode->size_low;
	UINT64 position = offset;
	UINT8* target = data;
	UINT32 total;
	UINT32 i;

	if (offset >= length)
		return 0;
	size = MIN(size, length - offset);
	total = size;

	/* the first segment is the inode itself */
	for (i = 1; i < PS2_PFS_SEGMENT_MAX && i < inode->segments && size; ++i) {
		UINT64 segment = (UINT64)(inode->data[i].part_count >> 16) * partition->zone;
		if (position < segment) {
			UINT32 run = MIN(size, segment - position);
			UINT64 base = (UINT64)pfs_sector(partition, inode->data[i].number, inode->data[i].part_count & 0xffff) * HDD_SECTOR_SIZE;
			image_read(base + position, target, run);
			target += run;
			size -= run;
			position = 0;
		} else {
			position -= segment;
		}
	}
	if (size)
		logerror("ps2disc: File with too many segments\n");

	return total - size;
}

void ps2_disc_init(void)
{
	const chd_header* header;
	char name[5];

	image = get_disk_handle(0);
	cdrom = 0;
	raw = 0;
	cache = 0;
	if (!image) {
		logerror("ps2disc: No image\n");
		return;
	}

	cdrom = cdrom_open(image);
	if (!cdrom) {
		/* the DVD images are stored as hard disks */
		header = chd_get_header(image);
		cache_size = header->hunkbytes;
		cache = auto_malloc(cache_size);
		cache_index = ~0;

		/* the CD of netchu02b is stored as an hard disk with raw sectors */
		image_read(16 * RAW_SECTOR_SIZE + RAW_OFFSET + 1, name, sizeof(name));
		raw = memcmp(name, "CD001", sizeof(name)) == 0;
	}
}

