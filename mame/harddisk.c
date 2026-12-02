// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/***************************************************************************

    Generic MAME hard disk implementation, with differencing files

***************************************************************************/

#include "driver.h"
#include "harddisk.h"



/*************************************
 *
 *  Constants
 *
 *************************************/

/* decompressed hunks kept in memory per disk. Games stream the same data from
   the disk again and again (CarnEvil rereads thousands of hunks during play),
   and every hunk missing from the cache must be decompressed again */
#define HARD_DISK_CACHE_BYTES	(8 * 1024 * 1024)



/*************************************
 *
 *  Type definitions
 *
 *************************************/

struct _hard_disk_file
{
	chd_file *			chd;				/* CHD file */
	chd_write_file *	diff;				/* writable CHD v5 overlay */
	hard_disk_info 		info;				/* hard disk info */
	UINT32				hunksectors;		/* sectors per hunk */
	UINT32				hunkbytes;			/* bytes per hunk */
	UINT32				cacheslots;			/* hunks in the cache, direct mapped by hunk % cacheslots */
	UINT32 *			cachetag;			/* hunk held by each slot, ~0 if none */
	UINT8 *				cache;				/* cacheslots decompressed hunks */
};



/*************************************
 *
 *  Hunk cache
 *
 *************************************/

/* return the hunk from the cache, reading it first if it isn't there; 0 on a read error */
static UINT8 *cache_hunk(hard_disk_file *file, UINT32 hunknum)
{
	UINT32 slot = hunknum % file->cacheslots;
	UINT8 *hunk = file->cache + (size_t)slot * file->hunkbytes;
	chd_error err;

	if (file->cachetag[slot] == hunknum)
		return hunk;

	/* the diff holds the written hunks and falls back to the parent CHD */
	if (file->diff)
		err = chd_diff_read_hunk(file->diff, hunknum, hunk);
	else
		err = chd_read(file->chd, hunknum, hunk);
	if (err != CHDERR_NONE)
	{
		/* the slot buffer may be partially overwritten: forget its old hunk */
		file->cachetag[slot] = ~0;
		return 0;
	}
	file->cachetag[slot] = hunknum;
	return hunk;
}



/*************************************
 *
 *  Open a hard disk
 *
 *************************************/

hard_disk_file *hard_disk_open_diff(chd_file *chd, chd_write_file *diff)
{
	int cylinders, heads, sectors, sectorbytes;
	const chd_header *header;
	hard_disk_file *file;
	char metadata[256];
	UINT32 metatag;
	UINT32 count;
	UINT8 metaflags;
	chd_error err;

	/* punt if neither CHD nor writable handle is provided */
	if (!chd && !diff)
		return NULL;

	/* read the hard disk metadata */
	err = CHDERR_METADATA_NOT_FOUND;
	if (diff)
		err = chd_diff_get_metadata(diff, HARD_DISK_METADATA_TAG, 0, metadata, sizeof(metadata) - 1, &count, &metatag, &metaflags);
	if (err != CHDERR_NONE && chd)
		err = chd_get_metadata(chd, HARD_DISK_METADATA_TAG, 0, metadata, sizeof(metadata) - 1, &count, &metatag, &metaflags);
	if (err != CHDERR_NONE)
		return NULL;
	metadata[(count < sizeof(metadata)) ? count : (sizeof(metadata) - 1)] = 0;

	/* parse the metadata */
	if (sscanf(metadata, HARD_DISK_METADATA_FORMAT, &cylinders, &heads, &sectors, &sectorbytes) != 4)
		return NULL;
	if (sectorbytes <= 0)
		return NULL;

	header = diff ? chd_diff_get_header(diff) : chd_get_header(chd);
	if (!header || header->hunkbytes == 0 || (header->hunkbytes % (UINT32)sectorbytes) != 0)
		return NULL;

	/* allocate memory for the hard disk file */
	file = malloc(sizeof(hard_disk_file));
	if (!file)
		return NULL;

	/* fill in the data */
	file->chd = chd ? chd : chd_diff_get_parent(diff);
	file->diff = diff;
	file->info.cylinders = cylinders;
	file->info.heads = heads;
	file->info.sectors = sectors;
	file->info.sectorbytes = sectorbytes;
	file->hunksectors = header->hunkbytes / file->info.sectorbytes;
	file->hunkbytes = header->hunkbytes;

	/* allocate the cache, never larger than the disk; with too little memory
	   fall back to a single hunk, as the original implementation */
	file->cacheslots = HARD_DISK_CACHE_BYTES / header->hunkbytes;
	if (file->cacheslots > header->totalhunks)
		file->cacheslots = header->totalhunks;
	if (file->cacheslots < 1)
		file->cacheslots = 1;
	file->cache = malloc((size_t)file->cacheslots * header->hunkbytes);
	if (!file->cache && file->cacheslots > 1)
	{
		file->cacheslots = 1;
		file->cache = malloc(header->hunkbytes);
	}
	file->cachetag = malloc(file->cacheslots * sizeof(file->cachetag[0]));
	if (!file->cache || !file->cachetag)
	{
		free(file->cache);
		free(file->cachetag);
		free(file);
		return NULL;
	}
	memset(file->cachetag, 0xff, file->cacheslots * sizeof(file->cachetag[0]));

	return file;
}

hard_disk_file *hard_disk_open(chd_file *chd)
{
	if (!chd)
		return NULL;
	return hard_disk_open_diff(chd, chd_lookup_writable(chd));
}



/*************************************
 *
 *  Close a hard disk
 *
 *************************************/

void hard_disk_close(hard_disk_file *file)
{
	if (!file)
		return;


	/* free the cache */
	free(file->cache);
	free(file->cachetag);
	free(file);
}



/*************************************
 *
 *  Return the handle to the CHD
 *
 *************************************/

chd_file *hard_disk_get_chd(hard_disk_file *file)
{
	return file->chd;
}



/*************************************
 *
 *  Return hard disk specific info
 *
 *************************************/

hard_disk_info *hard_disk_get_info(hard_disk_file *file)
{
	return &file->info;
}



/*************************************
 *
 *  Read from a hard disk
 *
 *************************************/

UINT32 hard_disk_read(hard_disk_file *file, UINT32 lbasector, UINT32 numsectors, void *buffer)
{
	UINT32 hunknum;
	UINT32 sectoroffs;
	UINT8 *hunk;

	if (!file)
		return 0;

	hunknum = lbasector / file->hunksectors;
	sectoroffs = lbasector % file->hunksectors;

	/* for now, just break down multisector reads into single sectors */
	if (numsectors > 1)
	{
		UINT32 total = 0;
		while (numsectors--)
		{
			if (hard_disk_read(file, lbasector++, 1, (UINT8 *)buffer + total * file->info.sectorbytes))
				total++;
			else
				break;
		}
		return total;
	}

	/* read the hunk into the cache, unless it's already there */
	hunk = cache_hunk(file, hunknum);
	if (!hunk)
		return 0;

	/* copy out the requested sector */
	memcpy(buffer, &hunk[sectoroffs * file->info.sectorbytes], file->info.sectorbytes);
	return 1;
}



/*************************************
 *
 *  Write to a hard disk
 *
 *************************************/

UINT32 hard_disk_write(hard_disk_file *file, UINT32 lbasector, UINT32 numsectors, const void *buffer)
{
	UINT32 hunknum;
	UINT32 sectoroffs;
	UINT8 *hunk;

	if (!file || !file->diff)
		return 0;

	hunknum = lbasector / file->hunksectors;
	sectoroffs = lbasector % file->hunksectors;

	/* for now, just break down multisector writes into single sectors */
	if (numsectors > 1)
	{
		UINT32 total = 0;
		while (numsectors--)
		{
			if (hard_disk_write(file, lbasector++, 1, (const UINT8 *)buffer + total * file->info.sectorbytes))
				total++;
			else
				break;
		}
		return total;
	}

	/* read the hunk into the cache, unless it's already there */
	hunk = cache_hunk(file, hunknum);
	if (!hunk)
		return 0;

	/* copy in the requested sector */
	memcpy(&hunk[sectoroffs * file->info.sectorbytes], buffer, file->info.sectorbytes);

	/* write it back out; on failure the cached hunk no longer matches the disk */
	if (chd_diff_write_hunk(file->diff, hunknum, hunk) != CHDERR_NONE)
	{
		file->cachetag[hunknum % file->cacheslots] = ~0;
		return 0;
	}
	return 1;
}
