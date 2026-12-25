// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 disc and hard disk.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this system. See machine/ps2disc.c.
 */

#ifndef _PS2DISC_H
#define _PS2DISC_H

#define PS2_DISC_SECTOR_SIZE 2048

enum {
	PS2_DISC_NONE,
	PS2_DISC_CD,
	PS2_DISC_DVD
};

void ps2_disc_init(void);
int ps2_disc_type(void);
void ps2_disc_read(UINT32 sector, UINT32 count, void* data);
int ps2_disc_find(const char* path, UINT32* sector, UINT32* size);

#define PS2_HDD_PART_MAX 65

/**
 * Partition of the hard disk, with the parameters of its file system.
 */
struct ps2_hdd_partition {
	char name[36];
	UINT32 start[PS2_HDD_PART_MAX]; /* first sector of each part */
	UINT32 length;
	UINT32 type;
	UINT32 zone; /* size, 0 if not mounted */
	UINT32 root;
	UINT32 root_part;
};

#define PS2_PFS_SEGMENT_MAX 114

struct ps2_pfs_segment {
	UINT32 number;
	UINT32 part_count; /* part in the lower half, number of zones in the upper one */
};

/**
 * Descriptor of a file, as stored in the disk.
 */
struct ps2_pfs_inode {
	UINT32 checksum;
	UINT32 magic;
	struct ps2_pfs_segment block;
	struct ps2_pfs_segment next;
	struct ps2_pfs_segment last;
	struct ps2_pfs_segment unused;
	struct ps2_pfs_segment data[PS2_PFS_SEGMENT_MAX];
	UINT32 mode_attr;
	UINT32 uid_gid;
	UINT32 atime[2];
	UINT32 ctime[2];
	UINT32 mtime[2];
	UINT32 size_low;
	UINT32 size_high;
	UINT32 blocks;
	UINT32 segments;
	UINT32 indirect;
	UINT32 part;
	UINT32 reserved[4];
};

void ps2_hdd_read(UINT32 sector, UINT32 count, void* data);
UINT32 ps2_hdd_sectors(void);
int ps2_hdd_partition(UINT32 index, struct ps2_hdd_partition* partition);
int ps2_pfs_mount(const char* name, struct ps2_hdd_partition* partition);
int ps2_pfs_find(const struct ps2_hdd_partition* partition, const char* path, struct ps2_pfs_inode* inode);

/**
 * Get the next entry of a directory. The offset starts from 0.
 */
int ps2_pfs_entry(const struct ps2_hdd_partition* partition, const struct ps2_pfs_inode* directory, UINT32* offset, char* name, struct ps2_pfs_inode* inode);
UINT32 ps2_pfs_read(const struct ps2_hdd_partition* partition, const struct ps2_pfs_inode* inode, UINT64 offset, void* data, UINT32 size);

#endif

