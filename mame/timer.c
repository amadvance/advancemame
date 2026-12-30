// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Functions needed to generate timing and synchronization between several
 * CPUs.
 */

/*
 * Differences from MAME:
 * - The save states contain also the order of the timers with the same
 *   expiration time. Without it such timers are called in a different order after
 *   a load, and the emulation doesn't continue as it did after the save.
 * - The temporary timers of timer_set() are also saved, if their callback is
 *   registered with timer_register_callback(). MAME cannot save a state until no
 *   temporary timer is active, and the games that always have one never save.
 */

#include "driver.h"
#include "profiler.h"
#include <math.h>
#include <zlib.h>

#define VERBOSE 0

#if VERBOSE
#define LOG(x) do { logerror x; } while (0)
#else
#define LOG(x)
#endif

#define MAX_TIMERS 256
#define MAX_CALLBACKS 128

struct _mame_timer {
	mame_timer* next;
	mame_timer* prev;
	void (*callback)(int);
	void (*callback_ptr)(void*);
	int callback_param;
	void* callback_ptr_param;
	int tag;
	const char* file;
	int line;
	const char* func;
	UINT8 enabled;
	UINT8 temporary;
	UINT8 ptr;
	mame_time period;
	mame_time start;
	mame_time expire;
	UINT32 order; /* position in the list of the timers, updated only when saving */
};

/* callback of the temporary timers that can be saved */
struct timer_callback {
	void (*callback)(int);
	void (*callback_ptr)(void*);
	void* ptr_param;
	const char* file;
	const char* func;
	UINT32 id; /* identifier in the save state, never zero */
};

/* conversion constants */
subseconds_t subseconds_per_cycle[MAX_CPU];
UINT32 cycles_per_second[MAX_CPU];
double cycles_to_sec[MAX_CPU];
double sec_to_cycles[MAX_CPU];

/* list of active timers */
static mame_timer timers[MAX_TIMERS];
static mame_timer* timer_head;
static mame_timer* timer_free_head;
static mame_timer* timer_free_tail;

/* registered callbacks */
static struct timer_callback callbacks[MAX_CALLBACKS];
static int callback_count;

/* temporary timers in the save state, the unused entries have a zero identifier */
static UINT32 temp_id[MAX_TIMERS];
static INT32 temp_param[MAX_TIMERS];
static INT32 temp_start_seconds[MAX_TIMERS];
static INT64 temp_start_subseconds[MAX_TIMERS];
static INT32 temp_expire_seconds[MAX_TIMERS];
static INT64 temp_expire_subseconds[MAX_TIMERS];
static UINT32 temp_order[MAX_TIMERS];

/* other internal states */
static mame_time global_basetime;
static mame_timer* callback_timer;
static int callback_timer_modified;
static mame_time callback_timer_expire_time;

/* other constant times */
mame_time time_zero;
mame_time time_never;

INLINE mame_timer* _mame_timer_alloc_common(void (*callback)(int), void (*callback_ptr)(void*), void* param, const char* file, int line, const char* func, int temp);
static void timer_presave(void);
static void timer_postload(void);
static void timer_logtimers(void);
static void mame_timer_remove(mame_timer* which);

/**
 * Return the current time
 */
INLINE mame_time get_current_time(void)
{
	int activecpu;

	/* if we're executing as a particular CPU, use its local time as a base */
	activecpu = cpu_getactivecpu();
	if (activecpu >= 0)
		return cpunum_get_localtime(activecpu);

	/* if we're currently in a callback, use the timer's expiration time as a base */
	if (callback_timer)
		return callback_timer_expire_time;

	/* otherwise, return the current global base time */
	return global_basetime;
}

/**
 * Allocate a new timer
 */
INLINE mame_timer* timer_new(void)
{
	mame_timer* timer;

	/* remove an empty entry */
	if (!timer_free_head) {
		timer_logtimers();
		fatalerror("Out of timers!");
		return NULL;
	}
	timer = timer_free_head;
	timer_free_head = timer->next;
	if (!timer_free_head)
		timer_free_tail = NULL;

	return timer;
}

/**
 * Insert a new timer into the list at the appropriate location
 */
INLINE void timer_list_insert(mame_timer* timer)
{
	mame_time expire = timer->enabled ? timer->expire : time_never;
	mame_timer* t, * lt = NULL;

	/* sanity checks for the debug build */
#ifdef MAME_DEBUG
	{
		int tnum = 0;

		/* loop over the timer list */
		for (t = timer_head; t; t = t->next, tnum++) {
			if (t == timer)
				fatalerror("This timer is already inserted in the list!");
			if (tnum == MAX_TIMERS - 1)
				fatalerror("Timer list is full!");
		}
	}
#endif

	/* loop over the timer list */
	for (t = timer_head; t; lt = t, t = t->next) {
		/* if the current list entry expires after us, we should be inserted before it */
		if (compare_mame_times(t->expire, expire) > 0) {
			/* link the new guy in before the current list entry */
			timer->prev = t->prev;
			timer->next = t;

			if (t->prev)
				t->prev->next = timer;
			else
				timer_head = timer;
			t->prev = timer;
			return;
		}
	}

	/* need to insert after the last one */
	if (lt)
		lt->next = timer;
	else
		timer_head = timer;
	timer->prev = lt;
	timer->next = NULL;
}

/**
 * Remove a timer from the linked list
 */
INLINE void timer_list_remove(mame_timer* timer)
{
	/* sanity checks for the debug build */
#ifdef MAME_DEBUG
	{
		mame_timer* t;

		/* loop over the timer list */
		for (t = timer_head; t && t != timer; t = t->next) ;
		if (t == NULL)
			fatalerror("timer (%s from %s:%d) not found in list", timer->func, timer->file, timer->line);
	}
#endif

	/* remove it from the list */
	if (timer->prev)
		timer->prev->next = timer->next;
	else
		timer_head = timer->next;
	if (timer->next)
		timer->next->prev = timer->prev;
}

/**
 * Initialize the timer system
 */
void timer_init(void)
{
	int i;

	/* init the constant times */
	time_zero.seconds = time_zero.subseconds = 0;
	time_never.seconds = MAX_SECONDS;
	time_never.subseconds = MAX_SUBSECONDS - 1;

	/* we need to wait until the first call to timer_cyclestorun before using real CPU times */
	global_basetime = time_zero;
	callback_timer = NULL;
	callback_timer_modified = FALSE;

	/* register with the save state system */
	state_save_push_tag(0);
	state_save_register_item("timer", 0, global_basetime.seconds);
	state_save_register_item("timer", 0, global_basetime.subseconds);
	state_save_register_item_array("timer", 0, temp_id);
	state_save_register_item_array("timer", 0, temp_param);
	state_save_register_item_array("timer", 0, temp_start_seconds);
	state_save_register_item_array("timer", 0, temp_start_subseconds);
	state_save_register_item_array("timer", 0, temp_expire_seconds);
	state_save_register_item_array("timer", 0, temp_expire_subseconds);
	state_save_register_item_array("timer", 0, temp_order);
	state_save_register_func_presave(timer_presave);
	state_save_register_func_postload(timer_postload);
	state_save_pop_tag();

	callback_count = 0;

	/* reset the timers */
	memset(timers, 0, sizeof(timers));

	/* initialize the lists */
	timer_head = NULL;
	timer_free_head = &timers[0];
	for (i = 0; i < MAX_TIMERS - 1; i++) {
		timers[i].tag = -1;
		timers[i].next = &timers[i + 1];
	}
	timers[MAX_TIMERS - 1].next = NULL;
	timer_free_tail = &timers[MAX_TIMERS - 1];
}

/**
 * Remove all timers on the current resource tag
 */
void timer_free(void)
{
	int tag = get_resource_tag();
	mame_timer* timer, * next;

	/* scan the list */
	for (timer = timer_head; timer != NULL; timer = next) {
		/* prefetch the next timer in case we remove this one */
		next = timer->next;

		/* if this tag matches, remove it */
		if (timer->tag == tag)
			mame_timer_remove(timer);
	}
}

/**
 * Return the time when the next timer will fire
 */
mame_time mame_timer_next_fire_time(void)
{
	return timer_head->expire;
}

/**
 * timer_adjust_global_time - adjust the global
 * time; this is also where we fire the timers
 */
void mame_timer_set_global_time(mame_time newbase)
{
	mame_timer* timer;

	/* set the new global offset */
	global_basetime = newbase;

	LOG(("mame_timer_set_global_time: new=%.9f head->expire=%.9f\n", mame_time_to_double(newbase), mame_time_to_double(timer_head->expire)));

	/* now process any timers that are overdue */
	while (compare_mame_times(timer_head->expire, global_basetime) <= 0) {
		int was_enabled = timer_head->enabled;

		/* if this is a one-shot timer, disable it now */
		timer = timer_head;
		if (compare_mame_times(timer->period, time_zero) == 0 || compare_mame_times(timer->period, time_never) == 0)
			timer->enabled = FALSE;

		/* set the global state of which callback we're in */
		callback_timer_modified = FALSE;
		callback_timer = timer;
		callback_timer_expire_time = timer->expire;

		/* call the callback */
		if (was_enabled) {
			if (!timer->ptr && timer->callback) {
				LOG(("Timer %s:%d[%s] fired (expire=%.9f)\n", timer->file, timer->line, timer->func, mame_time_to_double(timer->expire)));
				profiler_mark(PROFILER_TIMER_CALLBACK);
				(*timer->callback)(timer->callback_param);
				profiler_mark(PROFILER_END);
			} else if (timer->ptr && timer->callback_ptr) {
				LOG(("Timer %s:%d[%s] fired (expire=%.9f)\n", timer->file, timer->line, timer->func, mame_time_to_double(timer->expire)));
				profiler_mark(PROFILER_TIMER_CALLBACK);
				(*timer->callback_ptr)(timer->callback_ptr_param);
				profiler_mark(PROFILER_END);
			}
		}

		/* clear the callback timer global */
		callback_timer = NULL;

		/* reset or remove the timer, but only if it wasn't modified during the callback */
		if (!callback_timer_modified) {
			/* if the timer is temporary, remove it now */
			if (timer->temporary)
				mame_timer_remove(timer);

			/* otherwise, reschedule it */
			else {
				timer->start = timer->expire;
				timer->expire = add_mame_times(timer->expire, timer->period);

				timer_list_remove(timer);
				timer_list_insert(timer);
			}
		}
	}
}

/**
 * Register ourself with the save state system
 */
static void timer_register_save(mame_timer* timer)
{
	char buf[256];
	int count = 0;
	mame_timer* t;

	/* find other timers that match our func name */
	for (t = timer_head; t; t = t->next)
		if (!strcmp(t->func, timer->func))
			count++;

	/* make up a name */
	sprintf(buf, "timer.%s", timer->func);

	/* use different instances to differentiate the bits */
	state_save_push_tag(0);
	state_save_register_item(buf, count, timer->callback_param);
	state_save_register_item(buf, count, timer->enabled);
	state_save_register_item(buf, count, timer->period.seconds);
	state_save_register_item(buf, count, timer->period.subseconds);
	state_save_register_item(buf, count, timer->start.seconds);
	state_save_register_item(buf, count, timer->start.subseconds);
	state_save_register_item(buf, count, timer->expire.seconds);
	state_save_register_item(buf, count, timer->expire.subseconds);
	state_save_register_item(buf, count, timer->order);
	state_save_pop_tag();
}

/**
 * Find the registration of the callback of a timer
 */
static struct timer_callback* timer_find_callback(mame_timer* timer)
{
	int i;

	for (i = 0; i < callback_count; ++i) {
		struct timer_callback* c = &callbacks[i];
		if (timer->ptr) {
			if (c->callback_ptr == timer->callback_ptr && c->ptr_param == timer->callback_ptr_param)
				return c;
		} else {
			if (c->callback == timer->callback)
				return c;
		}
	}

	return 0;
}

/**
 * Register a callback, to save the temporary timers that use it
 *
 * The address of the callback is different in each process, then it's identified by the
 * source file and by the name, and by the order for the ones with a different pointer.
 * The same callback can be registered more times.
 */
static void timer_register_callback_common(void (*callback)(int), void (*callback_ptr)(void*), void* param, const char* file, const char* func)
{
	struct timer_callback* c;
	const char* name;
	int instance = 0;
	int i;

	for (i = 0; i < callback_count; ++i) {
		c = &callbacks[i];
		if (c->callback == callback && c->callback_ptr == callback_ptr) {
			if (c->ptr_param == param)
				return;
			++instance;
		}
	}

	if (callback_count == MAX_CALLBACKS)
		fatalerror("Too many timer callbacks registered");

	/* the directory depends on how the emulator is compiled */
	name = strrchr(file, '/');
	name = name ? name + 1 : file;

	c = &callbacks[callback_count++];
	c->callback = callback;
	c->callback_ptr = callback_ptr;
	c->ptr_param = param;
	c->file = name;
	c->func = func;
	c->id = crc32(crc32(instance, (const unsigned char*)name, strlen(name)), (const unsigned char*)func, strlen(func)) | 1;
}

void _timer_register_callback(void (*callback)(int), const char* file, const char* func)
{
	timer_register_callback_common(callback, 0, 0, file, func);
}

void _timer_register_callback_ptr(void (*callback)(void*), void* param, const char* file, const char* func)
{
	timer_register_callback_common(0, callback, param, file, func);
}

/**
 * Before saving a state, note the order of the timers, and the temporary ones
 */
static void timer_presave(void)
{
	mame_timer* t;
	UINT32 order = 0;
	int count = 0;

	memset(temp_id, 0, sizeof(temp_id));
	memset(temp_param, 0, sizeof(temp_param));
	memset(temp_start_seconds, 0, sizeof(temp_start_seconds));
	memset(temp_start_subseconds, 0, sizeof(temp_start_subseconds));
	memset(temp_expire_seconds, 0, sizeof(temp_expire_seconds));
	memset(temp_expire_subseconds, 0, sizeof(temp_expire_subseconds));
	memset(temp_order, 0, sizeof(temp_order));

	for (t = timer_head; t; t = t->next) {
		t->order = order++;

		if (t->temporary) {
			struct timer_callback* c = timer_find_callback(t);

			/* the state is not saved if there is any other temporary timer */
			if (!c)
				continue;

			temp_id[count] = c->id;
			temp_param[count] = t->callback_param;
			temp_start_seconds[count] = t->start.seconds;
			temp_start_subseconds[count] = t->start.subseconds;
			temp_expire_seconds[count] = t->expire.seconds;
			temp_expire_subseconds[count] = t->expire.subseconds;
			temp_order[count] = t->order;
			++count;
		}
	}
}

/**
 * Insert a timer in a list sorted by the saved order
 */
static void timer_order_insert(mame_timer** list, mame_timer* t)
{
	while (*list && (*list)->order <= t->order)
		list = &(*list)->next;
	t->next = *list;
	*list = t;
}

/**
 * After loading a save state
 */
static void timer_postload(void)
{
	mame_timer* privlist = NULL;
	mame_timer* t;
	int i, j;

	/* remove all timers and make a private list */
	while (timer_head) {
		t = timer_head;

		/* temporary timers go away entirely */
		if (t->temporary)
			mame_timer_remove(t);

		/* permanent ones get added to our private list */
		else {
			timer_list_remove(t);
			timer_order_insert(&privlist, t);
		}
	}

	/* create again the temporary timers of the state */
	for (i = 0; i < MAX_TIMERS && temp_id[i] != 0; ++i) {
		struct timer_callback* c = 0;

		for (j = 0; j < callback_count; ++j)
			if (callbacks[j].id == temp_id[i])
				c = &callbacks[j];
		if (!c) {
			logerror("Unknown callback %08x of a temporary timer\n", temp_id[i]);
			continue;
		}

		t = _mame_timer_alloc_common(c->callback, c->callback_ptr, c->ptr_param, c->file, 0, c->func, TRUE);
		timer_list_remove(t);
		t->enabled = TRUE;
		t->callback_param = temp_param[i];
		t->start = make_mame_time(temp_start_seconds[i], temp_start_subseconds[i]);
		t->expire = make_mame_time(temp_expire_seconds[i], temp_expire_subseconds[i]);
		t->order = temp_order[i];
		timer_order_insert(&privlist, t);
	}

	/* now add them all back in; this effectively re-sorts them by time, */
	/* and the timers with the same time keep the saved order */
	while (privlist) {
		t = privlist;
		privlist = t->next;
		timer_list_insert(t);
	}
}

/**
 * Count the number of anonymous (non-saveable) timers.
 * The temporary timers with a registered callback are saved.
 */
int timer_count_anonymous(void)
{
	mame_timer* t;
	int count = 0;

	logerror("timer_count_anonymous:\n");
	for (t = timer_head; t; t = t->next)
		if (t->temporary && t != callback_timer && !timer_find_callback(t)) {
			count++;
			logerror("  Temp. timer %p, file %s:%d[%s]\n", (void*)t, t->file, t->line, t->func);
		}
	logerror("%d temporary timers found\n", count);

	return count;
}

/**
 * timer_alloc - allocate a permament timer that
 * isn't primed yet
 */
INLINE mame_timer* _mame_timer_alloc_common(void (*callback)(int), void (*callback_ptr)(void*), void* param, const char* file, int line, const char* func, int temp)
{
	mame_time time = get_current_time();
	mame_timer* timer = timer_new();

	/* fail if we can't allocate a new entry */
	if (!timer)
		return NULL;

	/* fill in the record */
	timer->callback = callback;
	timer->callback_ptr = callback_ptr;
	timer->callback_param = 0;
	timer->callback_ptr_param = param;
	timer->enabled = FALSE;
	timer->temporary = temp;
	timer->ptr = (callback_ptr != NULL);
	timer->tag = get_resource_tag();
	timer->period = time_zero;
	timer->file = file;
	timer->line = line;
	timer->func = func;

	/* compute the time of the next firing and insert into the list */
	timer->start = time;
	timer->expire = time_never;
	timer_list_insert(timer);

	/* if we're not temporary, register ourselve with the save state system */
	if (!temp)
		timer_register_save(timer);

	/* return a handle */
	return timer;
}

mame_timer* _mame_timer_alloc(void (*callback)(int), const char* file, int line, const char* func)
{
	return _mame_timer_alloc_common(callback, NULL, NULL, file, line, func, FALSE);
}

mame_timer* _mame_timer_alloc_ptr(void (*callback_ptr)(void*), void* param, const char* file, int line, const char* func)
{
	return _mame_timer_alloc_common(NULL, callback_ptr, param, file, line, func, FALSE);
}

/**
 * Remove a timer from the system
 */
static void mame_timer_remove(mame_timer* which)
{
	/* error if this is an inactive timer */
	if (which->tag == -1) {
		printf("timer_remove: removing an inactive timer! (%s from %s:%d)\n", which->func, which->file, which->line);
		logerror("timer_remove: removed an inactive timer!\n");
		return;
	}

	/* if this is a callback timer, note that */
	if (which == callback_timer)
		callback_timer_modified = TRUE;

	/* remove it from the list */
	timer_list_remove(which);

	/* mark it as dead */
	which->tag = -1;

	/* free it up by adding it back to the free list */
	if (timer_free_tail)
		timer_free_tail->next = which;
	else
		timer_free_head = which;
	which->next = NULL;
	timer_free_tail = which;
}

/**
 * timer_adjust - adjust the time when this
 * timer will fire, and whether or not it will
 * fire periodically
 */
INLINE void mame_timer_adjust_common(mame_timer* which, mame_time duration, INT32 param, mame_time period)
{
	mame_time time = get_current_time();

	/* error if this is an inactive timer */
	if (which->tag == -1) {
		printf("mame_timer_adjust: adjusting an inactive timer!\n");
		logerror("mame_timer_adjust: adjusting an inactive timer!\n");
		return;
	}

	/* if this is the callback timer, mark it modified */
	if (which == callback_timer)
		callback_timer_modified = TRUE;

	/* compute the time of the next firing and insert into the list */
	which->callback_param = param;
	which->enabled = TRUE;

	/* clamp negative times to 0 */
	if (duration.seconds < 0)
		duration = time_zero;

	/* set the start and expire times */
	which->start = time;
	which->expire = add_mame_times(time, duration);
	which->period = period;

	/* remove and re-insert the timer in its new order */
	timer_list_remove(which);
	timer_list_insert(which);

	/* if this was inserted as the head, abort the current timeslice and resync */
	LOG(("timer_adjust %s.%s:%d to expire @ %.9f\n", which->file, which->func, which->line, mame_time_to_double(which->expire)));
	if (which == timer_head && cpu_getexecutingcpu() >= 0)
		activecpu_abort_timeslice();
}

void mame_timer_adjust(mame_timer* which, mame_time duration, INT32 param, mame_time period)
{
	if (which->ptr)
		fatalerror("mame_timer_adjust called on a ptr timer!");
	mame_timer_adjust_common(which, duration, param, period);
}

void mame_timer_adjust_ptr(mame_timer* which, mame_time duration, mame_time period)
{
	if (!which->ptr)
		fatalerror("mame_timer_adjust_ptr called on a non-ptr timer!");
	mame_timer_adjust_common(which, duration, 0, period);
}

/**
 * timer_pulse - allocate a pulse timer, which
 * repeatedly calls the callback using the given
 * period
 */
void _mame_timer_pulse(mame_time period, INT32 param, void (*callback)(int), const char* file, int line, const char* func)
{
	mame_timer* timer = _mame_timer_alloc_common(callback, NULL, NULL, file, line, func, FALSE);

	/* fail if we can't allocate */
	if (!timer)
		return;

	/* adjust to our liking */
	mame_timer_adjust(timer, period, param, period);
}

void _mame_timer_pulse_ptr(mame_time period, void* param, void (*callback)(void*), const char* file, int line, const char* func)
{
	mame_timer* timer = _mame_timer_alloc_common(NULL, callback, param, file, line, func, FALSE);

	/* fail if we can't allocate */
	if (!timer)
		return;

	/* adjust to our liking */
	mame_timer_adjust_ptr(timer, period, period);
}

/**
 * timer_set - allocate a one-shot timer, which
 * calls the callback after the given duration
 */
void _mame_timer_set(mame_time duration, INT32 param, void (*callback)(int), const char* file, int line, const char* func)
{
	mame_timer* timer = _mame_timer_alloc_common(callback, NULL, NULL, file, line, func, TRUE);

	/* fail if we can't allocate */
	if (!timer)
		return;

	/* adjust to our liking */
	mame_timer_adjust(timer, duration, param, time_zero);
}

void _mame_timer_set_ptr(mame_time duration, void* param, void (*callback)(void*), const char* file, int line, const char* func)
{
	mame_timer* timer = _mame_timer_alloc_common(NULL, callback, param, file, line, func, TRUE);

	/* fail if we can't allocate */
	if (!timer)
		return;

	/* adjust to our liking */
	mame_timer_adjust_ptr(timer, duration, time_zero);
}

/**
 * timer_reset - reset the timing on a timer
 */
void mame_timer_reset(mame_timer* which, mame_time duration)
{
	/* error if this is an inactive timer */
	if (which->tag == -1) {
		printf("mame_timer_reset: resetting an inactive timer!\n");
		logerror("mame_timer_reset: resetting an inactive timer!\n");
		return;
	}

	/* adjust the timer */
	if (!which->ptr)
		mame_timer_adjust(which, duration, which->callback_param, which->period);
	else
		mame_timer_adjust_ptr(which, duration, which->period);
}

/**
 * timer_enable - enable/disable a timer
 */
int mame_timer_enable(mame_timer* which, int enable)
{
	int old;

	/* set the enable flag */
	old = which->enabled;
	which->enabled = enable;

	/* remove the timer and insert back into the list */
	timer_list_remove(which);
	timer_list_insert(which);

	return old;
}

/**
 * timer_timeelapsed - return the time since the
 * last trigger
 */
mame_time mame_timer_timeelapsed(mame_timer* which)
{
	return sub_mame_times(get_current_time(), which->start);
}

/**
 * timer_timeleft - return the time until the
 * next trigger
 */
mame_time mame_timer_timeleft(mame_timer* which)
{
	return sub_mame_times(which->expire, get_current_time());
}

/**
 * timer_get_time - return the current time
 */
mame_time mame_timer_get_time(void)
{
	return get_current_time();
}

/**
 * timer_starttime - return the time when this
 * timer started counting
 */
mame_time mame_timer_starttime(mame_timer* which)
{
	return which->start;
}

/**
 * timer_firetime - return the time when this
 * timer will fire next
 */
mame_time mame_timer_firetime(mame_timer* which)
{
	return which->expire;
}

/**
 * Log all the timers
 */
static void timer_logtimers(void)
{
	mame_timer* t;

	logerror("===============\n");
	logerror("TIMER LOG START\n");
	logerror("===============\n");

	logerror("Enqueued timers:\n");
	for (t = timer_head; t; t = t->next)
		logerror("  Start=%15.6f Exp=%15.6f Per=%15.6f Ena=%d Tmp=%d (%s:%d[%s])\n",
			mame_time_to_double(t->start), mame_time_to_double(t->expire), mame_time_to_double(t->period), t->enabled, t->temporary, t->file, t->line, t->func);

	logerror("Free timers:\n");
	for (t = timer_free_head; t; t = t->next)
		logerror("  Start=%15.6f Exp=%15.6f Per=%15.6f Ena=%d Tmp=%d (%s:%d[%s])\n",
			mame_time_to_double(t->start), mame_time_to_double(t->expire), mame_time_to_double(t->period), t->enabled, t->temporary, t->file, t->line, t->func);

	logerror("==============\n");
	logerror("TIMER LOG STOP\n");
	logerror("==============\n");
}

