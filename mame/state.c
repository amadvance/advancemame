// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Save state management functions.
 *
 * A save state is a standard ZIP archive containing a file for each registered
 * record, with the raw data of the record in little-endian format:
 *
 *   sta1/<context>/<module>/<instance>/<name>
 *
 * sta1       Version of the format.
 * <context>  Number of the CPU, starting from 0, for the records registered by the
 *            CPU cores, or "machine" for all the other ones.
 * <module>   Module specified in the registration. "globals" for the variables of
 *            the drivers.
 * <instance> Instance specified in the registration, in decimal.
 * <name>     Name specified in the registration, usually the C expression used to
 *            access the variable.
 *
 * In <module> and <name> the characters not valid in a file name are replaced, see
 * append_name().
 */

/*
 * Differences from MAME:
 * - The states are saved in a ZIP archive with a file for each record, instead of a
 *   single compressed block, to be able to inspect and compare them with standard tools.
 * - The name, size and CRC of the records in the archive replace the global signature
 *   of the registrations. They are all checked before changing the emulation.
 * - The states are written in a temporary file, and replace the previous ones only if
 *   everything is written with success.
 */

#include "driver.h"
#include "unzip.h"
/* explicit path to avoid the system header of libzip with the same name */
#include "../advance/lib/zip.h"
#include <zlib.h>

#define VERBOSE

#ifdef VERBOSE
#define TRACE(x) do { x; } while (0)
#else
#define TRACE(x)
#endif

/* root directory in the archive, it identifies the version of the format */
#define SAVE_ROOT "sta1/"

/* the fastest level, the best ones save little space and are a lot slower with the big states */
#define SAVE_LEVEL 1

/* length of the magic number at the start of the states of the previous format */
#define OLD_MAGIC_SIZE 8

#define TAG_STACK_SIZE 4

enum {
	FUNC_NOPARAM,
	FUNC_INTPARAM,
	FUNC_PTRPARAM
};

typedef struct _ss_entry ss_entry;
struct _ss_entry {
	ss_entry* next; /* pointer to next entry */
	void* data; /* pointer to the memory to save/restore */
	char* name; /* full path in the archive */
	UINT8 typesize; /* size of the raw data type */
	UINT32 typecount; /* number of items */
	int tag; /* saving tag */
	int restag; /* resource tag */
	size_t offset; /* offset within the loaded data */
	int is_loaded; /* if the record was found in the archive */
};

typedef struct _ss_func ss_func;
struct _ss_func {
	ss_func* next; /* pointer to next entry */
	int type; /* type of callback */
	union {
		void (*voidf)(void);
		void (*intf)(int param);
		void (*ptrf)(void* param);
	} func; /* function pointers */
	union {
		int intp;
		void* ptrp;
	} param; /* parameters */
	int tag; /* saving tag */
	int restag; /* resource tag */
};

static int ss_illegal_regs;
static ss_entry* ss_registry;
static ss_func* ss_prefunc_reg;
static ss_func* ss_postfunc_reg;
static ss_func* ss_preloadfunc_reg;

static int ss_tag_stack[TAG_STACK_SIZE];
static int ss_tag_stack_index;
static int ss_current_tag;
static UINT8 ss_registration_allowed;

/* save processing */
static char ss_save_path[1024]; /* path of the state */
static char ss_save_temp_path[1024]; /* path of the temporary file */
static osd_file* ss_save_file; /* temporary file */
static adv_zipw* ss_save_zip;

/* load processing */
static UINT8* ss_load_array; /* data of all the records */

#ifndef LSB_FIRST
static void ss_c2(UINT8*, UINT32);
static void ss_c4(UINT8*, UINT32);
static void ss_c8(UINT8*, UINT32);

static void (*ss_conv[])(UINT8*, UINT32) = { 0, 0, ss_c2, 0, ss_c4, 0, 0, 0, ss_c8 };
#endif

/**
 * Initialize the system and reset all registrations
 */
void state_init(void)
{
	ss_illegal_regs = 0;
	ss_current_tag = 0;
	ss_tag_stack_index = 0;
	ss_registration_allowed = FALSE;
}

/**
 * Push the current tag onto the stack and set a new tag
 */
void state_save_push_tag(int tag)
{
	if (ss_tag_stack_index == TAG_STACK_SIZE - 1)
		fatalerror("state_save tag stack overflow");
	ss_tag_stack[ss_tag_stack_index++] = ss_current_tag;
	ss_current_tag = tag;
}

/**
 * Pop the tag from the top of the stack
 */
void state_save_pop_tag(void)
{
	if (ss_tag_stack_index == 0)
		fatalerror("state_save tag stack underflow");
	ss_current_tag = ss_tag_stack[--ss_tag_stack_index];
}

/**
 * Count the number of registered entries on the current tag
 */
int state_save_get_reg_count(void)
{
	ss_entry* entry;
	int count = 0;

	/* iterate over entries with matching tags */
	for (entry = ss_registry; entry; entry = entry->next)
		if (entry->tag == ss_current_tag)
			count++;

	return count;
}

/**
 * Allow/disallow registrations to happen
 */
void state_save_allow_registration(int allowed)
{
	/* allow/deny registration */
	ss_registration_allowed = allowed;
}

/**
 * Query whether or not registrations are allowed
 */
int state_save_registration_allowed(void)
{
	return ss_registration_allowed;
}

/**
 * Append a name to a path, replacing the characters not valid in a file name.
 *
 * The names are C expressions, and may contain characters like '>' and '*' not
 * allowed in Windows, or the directory separator. The original name is never
 * needed, because when loading the path is computed again from the registration.
 * Different names could then result in the same path, but this is reported as a
 * duplicate registration.
 */
static char* append_name(char* path, const char* name)
{
	while (*name) {
		if (name[0] == '-' && name[1] == '>') {
			*path++ = '.';
			name += 2;
		} else {
			/* isalnum() depends on the locale */
			int is_valid = (*name >= 'a' && *name <= 'z')
				|| (*name >= 'A' && *name <= 'Z')
				|| (*name >= '0' && *name <= '9')
				|| strchr("._-[]", *name) != 0;
			*path++ = is_valid ? *name : '_';
			++name;
		}
	}

	*path = 0;

	return path;
}

/**
 * Register an array of data in memory
 */
void state_save_register_memory(const char* module, UINT32 instance, const char* name, void* val, UINT32 valsize, UINT32 valcount)
{
	ss_entry** entry, * next;
	char* totalname;
	char* path;

	assert(valsize == 1 || valsize == 2 || valsize == 4 || valsize == 8);

	/* check for invalid timing */
	if (!ss_registration_allowed) {
		logerror("Attempt to register save state entry after state registration is closed! module %s name %s\n", module, name);
		ss_illegal_regs++;
		return;
	}

	/* create the full path, the context and the instance need at most 10 digits */
	totalname = malloc(strlen(SAVE_ROOT) + 10 + 1 + strlen(module) + 1 + 10 + 1 + strlen(name) + 1);
	assert_always(totalname != NULL, "Out of memory allocate save state name");
	if (ss_current_tag == 0)
		path = totalname + sprintf(totalname, SAVE_ROOT "machine/");
	else
		path = totalname + sprintf(totalname, SAVE_ROOT "%d/", ss_current_tag - 1);
	path = append_name(path, module);
	path += sprintf(path, "/%u/", instance);
	append_name(path, name);

	/* look for duplicates and an entry to insert in front of, ordering by tag and by name */
	for (entry = &ss_registry; *entry; entry = &(*entry)->next) {
		int cmpval = (*entry)->tag - ss_current_tag;
		if (cmpval == 0)
			cmpval = strcmp((*entry)->name, totalname);

		/* stop if the next guy is greater than ours */
		if (cmpval > 0)
			break;

		/* error if we are equal */
		if (cmpval == 0)
			fatalerror("Duplicate save state registration entry (%d, %s)", ss_current_tag, totalname);
	}

	/* didn't find one; allocate a new one */
	next = *entry;
	*entry = malloc(sizeof(**entry));
	if (!*entry)
		fatalerror("Out of memory allocating a new save state entry");
	memset(*entry, 0, sizeof(**entry));

	/* fill in the rest */
	(*entry)->next = next;
	(*entry)->data = val;
	(*entry)->name = totalname;
	(*entry)->typesize = valsize;
	(*entry)->typecount = valcount;
	(*entry)->tag = ss_current_tag;
	(*entry)->restag = get_resource_tag();
}

/**
 * Register a bitmap to be saved
 */
void state_save_register_bitmap(const char* module, UINT32 instance, const char* name, mame_bitmap* val)
{
	switch (val->depth) {
	case 8 :
		state_save_register_memory(module, instance, name, val->base, 1, val->rowpixels * val->height);
		break;

	case 15 :
	case 16 :
		state_save_register_memory(module, instance, name, val->base, 2, val->rowpixels * val->height);
		break;

	case 32 :
		state_save_register_memory(module, instance, name, val->base, 4, val->rowpixels * val->height);
		break;
	}
}

/**
 * Register a function callback that takes no parameters
 */
static void register_func_void(ss_func** root, void (*func)(void))
{
	ss_func** cur;

	/* check for invalid timing */
	if (!ss_registration_allowed) {
		logerror("Attempt to register callback function after state registration is closed!");
		ss_illegal_regs++;
		return;
	}

	/* scan for duplicates and push through to the end */
	for (cur = root; *cur; cur = &(*cur)->next)
		if ((*cur)->func.voidf == func && (*cur)->tag == ss_current_tag)
			fatalerror("Duplicate save state function (%d, 0x%p)", ss_current_tag, func);

	/* allocate a new entry */
	*cur = malloc(sizeof(ss_func));
	if (*cur == NULL)
		fatalerror("malloc failed in ss_register_func");

	/* fill it in */
	(*cur)->next = NULL;
	(*cur)->type = FUNC_NOPARAM;
	(*cur)->func.voidf = func;
	(*cur)->tag = ss_current_tag;
	(*cur)->restag = get_resource_tag();
}

void state_save_register_func_presave(void (*func)(void))
{
	register_func_void(&ss_prefunc_reg, func);
}

void state_save_register_func_postload(void (*func)(void))
{
	register_func_void(&ss_postfunc_reg, func);
}

/**
 * Register a function callback that takes an integer parameter
 */
static void register_func_int(ss_func** root, void (*func)(int), int param)
{
	ss_func** cur;

	/* check for invalid timing */
	if (!ss_registration_allowed)
		fatalerror("Attempt to register callback function after state registration is closed!");

	/* scan for duplicates and push through to the end */
	for (cur = root; *cur; cur = &(*cur)->next)
		if ((*cur)->func.intf == func && (*cur)->param.intp == param && (*cur)->tag == ss_current_tag)
			fatalerror("Duplicate save state function (%d, %d, %p)", ss_current_tag, param, (void*)func);

	/* allocate a new entry */
	*cur = malloc(sizeof(ss_func));
	if (*cur == NULL)
		fatalerror("malloc failed in ss_register_func");

	/* fill it in */
	(*cur)->next = NULL;
	(*cur)->type = FUNC_INTPARAM;
	(*cur)->func.intf = func;
	(*cur)->param.intp = param;
	(*cur)->tag = ss_current_tag;
	(*cur)->restag = get_resource_tag();
}

void state_save_register_func_presave_int(void (*func)(int), int param)
{
	register_func_int(&ss_prefunc_reg, func, param);
}

void state_save_register_func_postload_int(void (*func)(int), int param)
{
	register_func_int(&ss_postfunc_reg, func, param);
}

/**
 * Register a function callback that takes a void * parameter
 */
static void register_func_ptr(ss_func** root, void (*func)(void*), void* param)
{
	ss_func** cur;

	/* check for invalid timing */
	if (!ss_registration_allowed)
		fatalerror("Attempt to register callback function after state registration is closed!");

	/* scan for duplicates and push through to the end */
	for (cur = root; *cur; cur = &(*cur)->next)
		if ((*cur)->func.ptrf == func && (*cur)->param.ptrp == param && (*cur)->tag == ss_current_tag)
			fatalerror("Duplicate save state function (%d, %p, %p)", ss_current_tag, param, (void*)func);

	/* allocate a new entry */
	*cur = malloc(sizeof(ss_func));
	if (*cur == NULL)
		fatalerror("malloc failed in ss_register_func");

	/* fill it in */
	(*cur)->next = NULL;
	(*cur)->type = FUNC_PTRPARAM;
	(*cur)->func.ptrf = func;
	(*cur)->param.ptrp = param;
	(*cur)->tag = ss_current_tag;
	(*cur)->restag = get_resource_tag();
}

void state_save_register_func_presave_ptr(void (*func)(void*), void* param)
{
	register_func_ptr(&ss_prefunc_reg, func, param);
}

/**
 * Register a function called before loading a state, to stop what writes in the memory
 */
void state_save_register_func_preload(void (*func)(void))
{
	register_func_void(&ss_preloadfunc_reg, func);
}

void state_save_register_func_preload_ptr(void (*func)(void*), void* param)
{
	register_func_ptr(&ss_preloadfunc_reg, func, param);
}

void state_save_register_func_postload_ptr(void (*func)(void*), void* param)
{
	register_func_ptr(&ss_postfunc_reg, func, param);
}

/**
 * Free registered functions attached to the current resource tag
 */
static void func_free(ss_func** root)
{
	int restag = get_resource_tag();
	ss_func** func;

	/* iterate over the function list */
	for (func = root; *func; ) {
		/* if this entry matches, free it */
		if ((*func)->restag == restag) {
			ss_func* func_to_free = *func;

			/* de-link us from the list and free our memory */
			*func = (*func)->next;
			free(func_to_free);
		}
		/* otherwise, advance */
		else
			func = &(*func)->next;
	}
}

/* memories registered with state_save_register_constant() */
#define MAX_CONSTANTS 64

static const UINT8* constant_base[MAX_CONSTANTS];
static UINT32 constant_size[MAX_CONSTANTS];
static int constant_count;

/**
 * Free all registrations that have been tagged with the current resource tag
 */
void state_save_free(void)
{
	int restag = get_resource_tag();
	ss_entry** entry;

	/* iterate over entries */
	for (entry = &ss_registry; *entry; ) {
		/* if this entry matches, free it */
		if ((*entry)->restag == restag) {
			ss_entry* entry_to_free = *entry;

			/* de-link us from the list and free our memory */
			*entry = (*entry)->next;
			free(entry_to_free->name);
			free(entry_to_free);
		}
		/* if not a match, move on */
		else
			entry = &(*entry)->next;
	}

	/* now do the same with the function lists */
	func_free(&ss_prefunc_reg);
	func_free(&ss_preloadfunc_reg);
	func_free(&ss_postfunc_reg);

	/* if we're clear of all registrations, reset the invalid counter */
	if (ss_registry == NULL && ss_prefunc_reg == NULL && ss_postfunc_reg == NULL)
		ss_illegal_regs = 0;

	if (!ss_registry)
		constant_count = 0;
}

#ifndef LSB_FIRST
/**
 * Byte swap an array of 16-bit data
 */
static void ss_c2(UINT8* data, UINT32 size)
{
	UINT16* convert = (UINT16*)data;
	unsigned i;

	for (i = 0; i < size; i++)
		convert[i] = FLIPENDIAN_INT16(convert[i]);
}

/**
 * Byte swap an array of 32-bit data
 */
static void ss_c4(UINT8* data, UINT32 size)
{
	UINT32* convert = (UINT32*)data;
	unsigned i;

	for (i = 0; i < size; i++)
		convert[i] = FLIPENDIAN_INT32(convert[i]);
}

/**
 * Byte swap an array of 64-bit data
 */
static void ss_c8(UINT8* data, UINT32 size)
{
	UINT64* convert = (UINT64*)data;
	unsigned i;

	for (i = 0; i < size; i++)
		convert[i] = FLIPENDIAN_INT64(convert[i]);
}

#endif

/**
 * Convert a record from the native format to little-endian, and the opposite
 */
static void ss_convert(const ss_entry* entry, void* data)
{
#ifndef LSB_FIRST
	if (ss_conv[entry->typesize])
		(*ss_conv[entry->typesize])(data, entry->typecount);
#endif
}

/**
 * Get the size in bytes of a record
 */
static size_t entry_size(const ss_entry* entry)
{
	return (size_t)entry->typesize * entry->typecount;
}

/**
 * Report an error to the user
 */
static void state_error(const char* text, ...)
{
	char buffer[180]; /* limited by the size of the popup */
	va_list arg;

	va_start(arg, text);
	vsnprintf(buffer, sizeof(buffer), text, arg);
	va_end(arg);

	logerror("%s\n", buffer);
	ui_popup("%s", buffer);
}

/**
 * Get the path of a state adding the extension if missing
 */
static void state_path(char* path, size_t size, const char* filename, const char* suffix)
{
	snprintf(path, size, "%s%s%s", filename, strchr(filename, '.') ? "" : ".sta", suffix);
}

/**
 * Loop through all the hook functions and call them
 */
static int call_hook_functions(ss_func* funclist)
{
	ss_func* func;
	int count = 0;

	/* iterate over the list of functions */
	for (func = funclist; func; func = func->next)
		if (func->tag == ss_current_tag) {
			count++;

			/* call with the appropriate parameters */
			switch (func->type) {
			case FUNC_NOPARAM :      (func->func.voidf)(); break;
			case FUNC_INTPARAM :     (func->func.intf)(func->param.intp); break;
			case FUNC_PTRPARAM :     (func->func.ptrf)(func->param.ptrp); break;
			}
		}

	return count;
}

/* Save state processing */

/**
 * Write a block of the archive
 */
static int save_write(void* arg, const void* data, size_t size)
{
	return osd_fwrite(arg, data, size) == size ? 0 : -1;
}

/**
 * Begin the process of saving
 */
int state_save_save_begin(const char* filename)
{
	osd_file_error error;

	/* if we have illegal registrations, return an error */
	if (ss_illegal_regs > 0) {
		state_error("Error: Unable to save state due to illegal registrations. See error.log for details.");
		return -1;
	}

	TRACE(logerror("Beginning save\n"));

	/*
	 * Write in a temporary file, to keep the previous state if something fails
	 * or if the emulator is interrupted.
	 */
	state_path(ss_save_path, sizeof(ss_save_path), filename, "");
	state_path(ss_save_temp_path, sizeof(ss_save_temp_path), filename, ".tmp");

	ss_save_file = osd_fopen(FILETYPE_STATE, 0, ss_save_temp_path, "wb", &error);
	if (!ss_save_file) {
		state_error("Error: Failed to save state, unable to create the file");
		return -1;
	}

	ss_save_zip = zipw_open(save_write, ss_save_file);
	if (!ss_save_zip) {
		osd_fclose(ss_save_file);
		osd_remove_file(FILETYPE_STATE, 0, ss_save_temp_path);
		state_error("Error: Failed to save state, out of memory");
		return -1;
	}

	return 0;
}

/**
 * Write a record in the archive.
 * The errors are not returned, they are kept by the archive until it's closed.
 */
static void save_entry(const ss_entry* entry)
{
	size_t size = entry_size(entry);

#ifdef LSB_FIRST
	zipw_add(ss_save_zip, entry->name, entry->data, size, SAVE_LEVEL);
#else
	void* data = malloc(size);
	if (!data)
		fatalerror("Out of memory saving the state");
	memcpy(data, entry->data, size);
	ss_convert(entry, data);
	zipw_add(ss_save_zip, entry->name, data, size, SAVE_LEVEL);
	free(data);
#endif
}

/**
 * Save within the current tag
 */
void state_save_save_continue(void)
{
	ss_entry* entry;
	int count;

	TRACE(logerror("Saving tag %d\n", ss_current_tag));

	/* call the pre-save functions */
	TRACE(logerror("  calling pre-save functions\n"));
	count = call_hook_functions(ss_prefunc_reg);
	TRACE(logerror("    %d functions called\n", count));

	/* then write all the data */
	TRACE(logerror("  writing data\n"));

	/* iterate over entries with matching tags */
	for (entry = ss_registry; entry; entry = entry->next)
		if (entry->tag == ss_current_tag) {
			save_entry(entry);
			TRACE(logerror("    %s: %u x %u\n", entry->name, entry->typesize, entry->typecount));
		}
}

/**
 * Finish saving the file, and replace the previous state
 */
int state_save_save_finish(void)
{
	int error;

	TRACE(logerror("Finishing save\n"));

	error = zipw_close(ss_save_zip);

	/* the close writes the last buffered data and it can also fail */
	if (osd_fclose(ss_save_file) != 0 && error == 0)
		error = ZIPW_ERROR_WRITE;

	/* reset the global states */
	ss_save_zip = NULL;
	ss_save_file = NULL;

	if (error == 0 && osd_rename_file(FILETYPE_STATE, 0, ss_save_temp_path, ss_save_path) != 0)
		error = ZIPW_ERROR_WRITE;

	if (error != 0) {
		const char* reason;

		switch (error) {
		case ZIPW_ERROR_MEMORY : reason = "out of memory"; break;
		case ZIPW_ERROR_LIMIT : reason = "too big for a ZIP file"; break;
		default : reason = "error writing the file"; break;
		}

		osd_remove_file(FILETYPE_STATE, 0, ss_save_temp_path);
		state_error("Error: Failed to save state, %s", reason);
		return -1;
	}

	return 0;
}

/* Load state processing */

/**
 * Check if the file exists and if it's not in the previous format
 */
static int load_check_file(const char* path)
{
	osd_file* file;
	osd_file_error error;
	char magic[OLD_MAGIC_SIZE];
	int is_old;

	file = osd_fopen(FILETYPE_STATE, 0, path, "rb", &error);
	if (!file) {
		state_error("Error: Failed to load state, file not found");
		return -1;
	}

	is_old = osd_fread(file, magic, sizeof(magic)) == sizeof(magic)
		&& (memcmp(magic, "MAMESAVE", sizeof(magic)) == 0 || memcmp(magic, "MESSSAVE", sizeof(magic)) == 0);

	osd_fclose(file);

	if (is_old) {
		state_error("Error: The states saved by the previous versions are not supported");
		return -1;
	}

	return 0;
}

/**
 * Find the entry with the specified name.
 * The search starts from the hint and wraps around. The archive usually has the same
 * order of the registrations, and then the first entry checked is the right one.
 */
static ss_entry* find_entry(const char* name, ss_entry* hint)
{
	ss_entry* entry;

	for (entry = hint; entry; entry = entry->next)
		if (strcmp(entry->name, name) == 0)
			return entry;

	for (entry = ss_registry; entry != hint; entry = entry->next)
		if (strcmp(entry->name, name) == 0)
			return entry;

	return NULL;
}

/**
 * Read all the records of the archive in memory.
 * The archive must contain exactly the registered records, in any order.
 */
static int load_archive(zip_file* zip)
{
	ss_entry* entry;
	ss_entry* hint;
	zip_entry* ent;

	hint = ss_registry;
	while ((ent = readzip(zip)) != 0) {
		size_t length = strlen(ent->name);
		size_t size;

		/* ignore the directories, added when the archive is recreated by other tools */
		if (length != 0 && ent->name[length - 1] == '/')
			continue;

		if (strncmp(ent->name, SAVE_ROOT, strlen(SAVE_ROOT)) != 0) {
			state_error("Error: Failed to load state, unsupported format version");
			return -1;
		}

		entry = find_entry(ent->name, hint);
		if (!entry) {
			state_error("Error: Incompatible state, unknown record %.100s", ent->name);
			return -1;
		}
		if (entry->is_loaded) {
			state_error("Error: Invalid state, duplicate record %.100s", ent->name);
			return -1;
		}

		/* check the size before reading, because it's the space available in memory */
		size = entry_size(entry);
		if (ent->uncompressed_size != size) {
			state_error("Error: Incompatible state, wrong size of record %.100s", ent->name);
			return -1;
		}

		if (readuncompresszip(zip, ent, (char*)ss_load_array + entry->offset) != 0
			|| crc32(0, ss_load_array + entry->offset, size) != ent->crc32) {
			state_error("Error: Damaged state, wrong data of record %.100s", ent->name);
			return -1;
		}

		entry->is_loaded = TRUE;
		hint = entry->next;
	}

	for (entry = ss_registry; entry; entry = entry->next)
		if (!entry->is_loaded) {
			state_error("Error: Incompatible state, missing record %.100s", entry->name);
			return -1;
		}

	return 0;
}

/**
 * Begin the process of loading the state.
 * The whole state is read and checked here, before changing anything in the
 * emulation, so a wrong state never leaves the game partially restored.
 */
int state_save_load_begin(const char* filename)
{
	char path[1024];
	ss_entry* entry;
	size_t total_size;
	zip_file* zip;
	int result;

	TRACE(logerror("Beginning load\n"));

	state_path(path, sizeof(path), filename, "");

	if (load_check_file(path) != 0)
		return -1;

	/* compute the total size and the offset of all the entries */
	total_size = 0;
	for (entry = ss_registry; entry; entry = entry->next) {
		entry->offset = total_size;
		entry->is_loaded = FALSE;
		total_size += entry_size(entry);
	}

	ss_load_array = malloc(total_size);
	if (!ss_load_array) {
		state_error("Error: Failed to load state, out of memory");
		return -1;
	}

	zip = openzip(FILETYPE_STATE, 0, path);
	if (!zip) {
		state_error("Error: Damaged state, invalid ZIP file");
		result = -1;
	} else {
		result = load_archive(zip);
		closezip(zip);
	}

	if (result != 0) {
		free(ss_load_array);
		ss_load_array = NULL;
	}

	return result;
}

/**
 * Load all state in the current tag
 */
void state_save_load_continue(void)
{
	ss_entry* entry;
	int count;

	TRACE(logerror("Loading tag %d\n", ss_current_tag));
	/* call the pre-load functions */
	call_hook_functions(ss_preloadfunc_reg);

	TRACE(logerror("  copying data\n"));

	/* iterate over entries with matching tags */
	for (entry = ss_registry; entry; entry = entry->next)
		if (entry->tag == ss_current_tag) {
			memcpy(entry->data, ss_load_array + entry->offset, entry_size(entry));
			ss_convert(entry, entry->data);
			TRACE(logerror("    %s: %u x %u\n", entry->name, entry->typesize, entry->typecount));
		}

	/* call the post-load functions */
	TRACE(logerror("  calling post-load functions\n"));
	count = call_hook_functions(ss_postfunc_reg);
	TRACE(logerror("    %d functions called\n", count));
}

/**
 * Complete the process of loading the state
 */
void state_save_load_finish(void)
{
	TRACE(logerror("Finishing load\n"));

	/* free memory and reset the global states */
	free(ss_load_array);
	ss_load_array = NULL;
}

/**
 * Find the record that contains the specified address.
 *
 * The position is valid also in the states, because the records are always
 * registered in the same way, and they are sorted by name.
 */
int state_save_find_pointer(const void* ptr, UINT32* index, UINT32* offset)
{
	ss_entry* entry;
	UINT32 i = 0;

	for (entry = ss_registry; entry; entry = entry->next) {
		const UINT8* begin = entry->data;
		if ((const UINT8*)ptr >= begin && (const UINT8*)ptr < begin + entry_size(entry)) {
			*index = i;
			*offset = (const UINT8*)ptr - begin;
			return 1;
		}
		++i;
	}

	return 0;
}

/**
 * Get the address from a position of state_save_find_pointer()
 */
void* state_save_get_pointer(UINT32 index, UINT32 offset)
{
	ss_entry* entry;

	for (entry = ss_registry; entry; entry = entry->next)
		if (index-- == 0)
			return offset < entry_size(entry) ? (UINT8*)entry->data + offset : 0;

	return 0;
}

/* where a saved pointer points to */
#define POINTER_UNKNOWN 0 /* not in the save state, it is not changed by a load */
#define POINTER_NULL 1
#define POINTER_REGION 2 /* in a memory region */
#define POINTER_RECORD 3 /* in a record of the save state */
#define POINTER_CONSTANT 4 /* in a memory of state_save_register_constant() */

/**
 * Register a memory filled at the start and never changed, like decoded samples.
 *
 * It is not saved, but the saved pointers can point to it.
 */
void state_save_register_constant(const void* base, UINT32 size)
{
	if (constant_count == MAX_CONSTANTS)
		fatalerror("Out of entries in state_save_register_constant()");
	constant_base[constant_count] = base;
	constant_size[constant_count] = size;
	++constant_count;
}

struct ss_pointer {
	void* var; /* address of the pointer */
	const char* name;
	UINT32 position[3]; /* type, index of the region or of the record, and offset */
};

static void pointer_presave(void* param)
{
	struct ss_pointer* p = param;
	const UINT8* ptr;
	int region;
	int i;

	/* the pointer can have any type */
	memcpy(&ptr, p->var, sizeof(ptr));

	p->position[0] = ptr ? POINTER_UNKNOWN : POINTER_NULL;
	p->position[1] = 0;
	p->position[2] = 0;
	if (!ptr)
		return;

	for (region = 0; region < MAX_MEMORY_REGIONS; ++region) {
		const UINT8* base = memory_region(region);
		if (base && ptr >= base && ptr < base + memory_region_length(region)) {
			p->position[0] = POINTER_REGION;
			p->position[1] = region;
			p->position[2] = ptr - base;
			return;
		}
	}

	for (i = 0; i < constant_count; ++i) {
		if (ptr >= constant_base[i] && ptr < constant_base[i] + constant_size[i]) {
			p->position[0] = POINTER_CONSTANT;
			p->position[1] = i;
			p->position[2] = ptr - constant_base[i];
			return;
		}
	}

	if (state_save_find_pointer(ptr, &p->position[1], &p->position[2]))
		p->position[0] = POINTER_RECORD;
	else
		logerror("Save state pointer not in the saved memory: %s\n", p->name);
}

static void pointer_postload(void* param)
{
	struct ss_pointer* p = param;
	UINT8* ptr;

	switch (p->position[0]) {
	case POINTER_NULL :
		ptr = 0;
		break;
	case POINTER_REGION :
		ptr = memory_region(p->position[1]);
		if (!ptr || p->position[2] >= memory_region_length(p->position[1]))
			return;
		ptr += p->position[2];
		break;
	case POINTER_CONSTANT :
		if (p->position[1] >= constant_count || p->position[2] >= constant_size[p->position[1]])
			return;
		ptr = (UINT8*)constant_base[p->position[1]] + p->position[2];
		break;
	case POINTER_RECORD :
		ptr = state_save_get_pointer(p->position[1], p->position[2]);
		if (!ptr)
			return;
		break;
	default :
		return;
	}

	memcpy(p->var, &ptr, sizeof(ptr));
}

/**
 * Register a pointer inside a memory region, or inside the registered memory.
 *
 * It is saved as a position, because the addresses change at every run.
 */
void state_save_register_data_pointer(const char* module, UINT32 instance, const char* name, void* var)
{
	struct ss_pointer* p = auto_malloc(sizeof(struct ss_pointer));

	memset(p, 0, sizeof(struct ss_pointer));
	p->var = var;
	p->name = name;

	state_save_register_memory(module, instance, name, p->position, sizeof(p->position[0]), 3);
	state_save_register_func_presave_ptr(pointer_presave, p);
	state_save_register_func_postload_ptr(pointer_postload, p);
}

/**
 * Return an item with the given index
 */
const char* state_save_get_indexed_item(int index, void** base, UINT32* valsize, UINT32* valcount)
{
	ss_entry* ss;

	for (ss = ss_registry; ss != NULL; ss = ss->next)
		if (index-- == 0) {
			if (base != NULL)
				*base = ss->data;
			if (valsize != NULL)
				*valsize = ss->typesize;
			if (valcount != NULL)
				*valcount = ss->typecount;
			return ss->name;
		}

	return NULL;
}

/**
 * Dump the registry to the logfile
 */
void state_save_dump_registry(void)
{
#ifdef VERBOSE
	ss_entry* entry;

	for (entry = ss_registry; entry; entry = entry->next)
		logerror("%s: %d x %d\n", entry->name, entry->typesize, entry->typecount);
#endif
}

