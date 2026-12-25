// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * PlayStation 2 memory card file system.
 *
 * The security dongle of the Namco System 246 is a memory card with the
 * executables of the game in the root directory. Only the root directory is
 * supported, and it's read only.
 */

/*
 * Differences from MAME:
 *
 * MAME only loads the dump of the dongle, without interpreting it.
 */

#include "driver.h"
#include "ps2.h"

#define PAGE_SIZE 512
#define SPARE_SIZE 16
#define ENTRY_SIZE 512
#define CLUSTER_MAX 8 /* pages */

static struct {
	const UINT8* image;
	UINT32 size;
	UINT32 stride; /* distance of the pages, more than the size if the spare area is present */
	UINT32 cluster_pages;
	UINT32 cluster_size;
	UINT32 data_cluster; /* first cluster of the files */
	UINT32 root;
	UINT32 fat[32]; /* clusters of the indirect table */
	UINT32 entries; /* in the root directory */
} card;

static int cluster_read(UINT32 cluster, UINT32 offset, void* data, UINT32 size)
{
	UINT8* target = data;

	offset += cluster * card.cluster_size;
	while (size) {
		UINT32 page = offset / PAGE_SIZE;
		UINT32 start = offset % PAGE_SIZE;
		UINT32 run = MIN(size, PAGE_SIZE - start);
		UINT32 position = page * card.stride + start;

		if (position + run > card.size)
			return 0;

		memcpy(target, card.image + position, run);
		target += run;
		offset += run;
		size -= run;
	}

	return 1;
}

/**
 * Get the cluster after the specified one, or ~0 at the end of the file.
 */
static UINT32 cluster_next(UINT32 cluster)
{
	UINT32 n = card.cluster_size / 4;
	UINT32 table, value;

	if (cluster / n / n >= 32
		|| !cluster_read(card.fat[cluster / n / n], (cluster / n % n) * 4, &table, 4)
		|| !cluster_read(table, (cluster % n) * 4, &value, 4))
		return ~0;

	return value != ~0U && (value & 0x80000000) ? value & 0x7fffffff : ~0;
}

UINT32 ps2_mc_read(const struct ps2_mc_file* file, UINT32 offset, void* data, UINT32 size)
{
	UINT8* target = data;
	UINT32 cluster = file->cluster;
	UINT32 done = 0;

	if (offset >= file->size)
		return 0;
	size = MIN(size, file->size - offset);

	while (offset >= card.cluster_size && cluster != ~0U) {
		cluster = cluster_next(cluster);
		offset -= card.cluster_size;
	}

	while (done < size && cluster != ~0U) {
		UINT32 run = MIN(size - done, card.cluster_size - offset);
		if (!cluster_read(card.data_cluster + cluster, offset, target + done, run))
			break;
		done += run;
		offset = 0;
		cluster = cluster_next(cluster);
	}

	return done;
}

static int entry_read(UINT32 index, struct ps2_mc_file* file)
{
	struct ps2_mc_file directory;
	UINT8 entry[ENTRY_SIZE];

	memset(&directory, 0, sizeof(directory));
	directory.size = (index + 1) * ENTRY_SIZE;
	directory.cluster = card.root;

	if (ps2_mc_read(&directory, index * ENTRY_SIZE, entry, ENTRY_SIZE) != ENTRY_SIZE)
		return 0;

	memset(file, 0, sizeof(*file));
	file->mode = *(UINT16*)entry;
	file->size = *(UINT32*)(entry + 0x04);
	memcpy(file->created, entry + 0x08, 8);
	file->cluster = *(UINT32*)(entry + 0x10);
	memcpy(file->modified, entry + 0x18, 8);
	memcpy(file->name, entry + 0x40, 32);

	return 1;
}

int ps2_mc_entry(UINT32 index, struct ps2_mc_file* file)
{
	return index < card.entries && entry_read(index, file);
}

int ps2_mc_find(const char* path, struct ps2_mc_file* file)
{
	const char* name = strrchr(path, ':');
	UINT32 i;

	name = name ? name + 1 : path;
	while (*name == '/' || *name == '\\')
		++name;

	for (i = 0; ps2_mc_entry(i, file); ++i) {
		if ((file->mode & (PS2_MC_MODE_EXISTS | PS2_MC_MODE_FILE)) == (PS2_MC_MODE_EXISTS | PS2_MC_MODE_FILE)
			&& mame_stricmp(file->name, name) == 0)
			return 1;
	}

	return 0;
}

int ps2_mc_init(const UINT8* image, UINT32 size)
{
	/* some dumps have the spare area after each page, others in another file */
	static const UINT32 stride[2] = { PAGE_SIZE, PAGE_SIZE + SPARE_SIZE };
	int i;

	memset(&card, 0, sizeof(card));

	if (memcmp(image, "Sony PS2 Memory Card Format", 27) != 0)
		return 0;

	card.image = image;
	card.size = size;
	card.cluster_pages = *(const UINT16*)(image + 0x2a);
	card.data_cluster = *(const UINT32*)(image + 0x34);
	card.root = *(const UINT32*)(image + 0x3c);
	memcpy(card.fat, image + 0x50, sizeof(card.fat));
	if (card.cluster_pages == 0 || card.cluster_pages > CLUSTER_MAX)
		return 0;
	card.cluster_size = card.cluster_pages * PAGE_SIZE;

	for (i = 0; i < 2; ++i) {
		struct ps2_mc_file file;

		card.stride = stride[i];
		/* the first entry of a directory is the directory itself, with its number of entries */
		if (entry_read(0, &file) && strcmp(file.name, ".") == 0) {
			card.entries = file.size;
			return 1;
		}
	}

	return 0;
}

