/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2026 Andrea Mazzoleni
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 * In addition, as a special exception, Andrea Mazzoleni
 * gives permission to link the code of this program with
 * the MAME library (or with modified versions of MAME that use the
 * same license as MAME), and distribute linked combinations including
 * the two.  You must obey the GNU General Public License in all
 * respects for all of the code used other than MAME.  If you modify
 * this file, you may extend this exception to your version of the
 * file, but you are not obligated to do so.  If you do not wish to
 * do so, delete this exception statement from your version.
 */

/** \file
 * Asynchronous work thread.
 *
 * The core queues functions with osd_async_run(), for example the rendering
 * of a batch of polygons, and continues the emulation while a single work
 * thread runs them in the queue order. The work thread parallelizes them
 * with its own OpenMP team. Without the thread the functions run
 * immediately, with the same result.
 */

#include "portable.h"
#include "osdepend.h"

#include "emu.h"

#include "log.h"

#ifdef USE_SMP
#include <pthread.h>
#endif

#ifdef _OPENMP
#include <omp.h>
#endif

#ifdef USE_SMP

/** Maximum number of queued functions. */
#define ASYNC_MAX 16

struct async_job {
	void (*func)(void*);
	void* arg;
};

static struct {
	adv_bool init_flag; /**< The work thread exists. */
	adv_bool active_flag; /**< The functions run in the work thread. */
	adv_bool used_flag; /**< At least one function was queued to the work thread. */
	adv_bool wait_flag; /**< At least one wait for a function queued to the work thread. */
	double wait_time; /**< Time waited since the last advance_async_wait_take(). */
	adv_bool exit_flag; /**< The work thread must exit after the queue. */
	int omp_threads; /**< OpenMP team size of the work thread. */
	pthread_t thread_id;
	pthread_mutex_t mutex;
	pthread_cond_t cond_job; /**< Signaled when a function is queued. */
	pthread_cond_t cond_done; /**< Signaled when a function is completed. */
	struct async_job job[ASYNC_MAX];
	unsigned submitted; /**< Number of queued functions. */
	unsigned completed; /**< Number of completed functions. */
} ASYNC;

/**
 * Work thread.
 * There is only one thread, so the next function is always the one after
 * the completed ones, and the functions complete in the queue order.
 */
static void* async_thread(void* void_arg)
{
#ifdef _OPENMP
	int omp_threads = 0;
#endif

	(void)void_arg;

	pthread_mutex_lock(&ASYNC.mutex);

	while (1) {
		struct async_job job;
#ifdef _OPENMP
		int threads;
#endif

		while (ASYNC.completed == ASYNC.submitted && !ASYNC.exit_flag)
			pthread_cond_wait(&ASYNC.cond_job, &ASYNC.mutex);

		/* exit only with the queue empty, as the waiters count on the completion */
		if (ASYNC.completed == ASYNC.submitted)
			break;

		job = ASYNC.job[ASYNC.completed % ASYNC_MAX];
#ifdef _OPENMP
		threads = ASYNC.omp_threads;
#endif

		pthread_mutex_unlock(&ASYNC.mutex);

#ifdef _OPENMP
		/* the team size is a property of the thread that starts the parallel region */
		if (omp_threads != threads) {
			omp_threads = threads;
			omp_set_num_threads(omp_threads);
		}
#endif

		job.func(job.arg);

		/* the mutex also publishes the memory written by the function to the waiters */
		pthread_mutex_lock(&ASYNC.mutex);
		++ASYNC.completed;
		pthread_cond_broadcast(&ASYNC.cond_done);
	}

	pthread_mutex_unlock(&ASYNC.mutex);

	return 0;
}

/**
 * Wait for the completion of all the queued functions.
 * The mutex must be locked.
 */
static void async_drain(void)
{
	while (ASYNC.completed != ASYNC.submitted)
		pthread_cond_wait(&ASYNC.cond_done, &ASYNC.mutex);
}

#endif

unsigned osd_async_run(void (*func)(void*), void* arg)
{
#ifdef USE_SMP
	unsigned id;

	if (ASYNC.init_flag) {
		pthread_mutex_lock(&ASYNC.mutex);
		if (ASYNC.active_flag) {
			/* wait for a free slot */
			while (ASYNC.submitted - ASYNC.completed == ASYNC_MAX)
				pthread_cond_wait(&ASYNC.cond_done, &ASYNC.mutex);

			ASYNC.used_flag = 1;
			ASYNC.job[ASYNC.submitted % ASYNC_MAX].func = func;
			ASYNC.job[ASYNC.submitted % ASYNC_MAX].arg = arg;
			id = ++ASYNC.submitted;
			pthread_cond_signal(&ASYNC.cond_job);
			pthread_mutex_unlock(&ASYNC.mutex);
			return id;
		}
		pthread_mutex_unlock(&ASYNC.mutex);
	}
#endif

	/* without the work thread, run immediately; the queue is already empty */
	func(arg);

	return 0;
}

void osd_async_wait(unsigned id)
{
#ifdef USE_SMP
	/* the identifier 0 is of a function already run immediately */
	if (!ASYNC.init_flag || id == 0)
		return;

	pthread_mutex_lock(&ASYNC.mutex);
	ASYNC.wait_flag = 1;
	/* the identifiers wrap, so compare the distance */
	if ((int)(ASYNC.completed - id) < 0) {
		/* read the timer only when blocking, the common case of a completed function stays free */
		double start = advance_timer();
		while ((int)(ASYNC.completed - id) < 0)
			pthread_cond_wait(&ASYNC.cond_done, &ASYNC.mutex);
		ASYNC.wait_time += advance_timer() - start;
	}
	pthread_mutex_unlock(&ASYNC.mutex);
#else
	(void)id;
#endif
}

/**
 * Wait the completion of a function from the video thread.
 * Like osd_async_wait(), but it isn't counted as a wait of the emulation.
 */
void advance_async_join(unsigned id)
{
#ifdef USE_SMP
	if (!ASYNC.init_flag || id == 0)
		return;

	pthread_mutex_lock(&ASYNC.mutex);
	while ((int)(ASYNC.completed - id) < 0)
		pthread_cond_wait(&ASYNC.cond_done, &ASYNC.mutex);
	pthread_mutex_unlock(&ASYNC.mutex);
#else
	(void)id;
#endif
}

adv_bool advance_async_wait_is_used(void)
{
#ifdef USE_SMP
	return ASYNC.wait_flag;
#else
	return 0;
#endif
}

/**
 * Return and reset the time waited for the work thread.
 */
double advance_async_wait_take(void)
{
#ifdef USE_SMP
	double time;

	if (!ASYNC.init_flag)
		return 0;

	pthread_mutex_lock(&ASYNC.mutex);
	time = ASYNC.wait_time;
	ASYNC.wait_time = 0;
	pthread_mutex_unlock(&ASYNC.mutex);

	return time;
#else
	return 0;
#endif
}

void osd_async_drain(void)
{
#ifdef USE_SMP
	if (!ASYNC.init_flag)
		return;

	pthread_mutex_lock(&ASYNC.mutex);
	async_drain();
	pthread_mutex_unlock(&ASYNC.mutex);
#endif
}

adv_error advance_async_init(void)
{
#ifdef USE_SMP
	log_std(("osd: advance_async_init\n"));

	ASYNC.active_flag = 0;
	ASYNC.used_flag = 0;
	ASYNC.wait_flag = 0;
	ASYNC.wait_time = 0;
	ASYNC.exit_flag = 0;
	ASYNC.omp_threads = 1;
	ASYNC.submitted = 0;
	ASYNC.completed = 0;

	if (pthread_mutex_init(&ASYNC.mutex, 0) != 0
		|| pthread_cond_init(&ASYNC.cond_job, 0) != 0
		|| pthread_cond_init(&ASYNC.cond_done, 0) != 0) {
		log_std(("ERROR:advance: error initializing the async thread sync\n"));
		return -1;
	}

	if (pthread_create(&ASYNC.thread_id, 0, async_thread, 0) != 0) {
		log_std(("ERROR:advance: error calling pthread_create()\n"));
		return -1;
	}

	ASYNC.init_flag = 1;
#endif

	return 0;
}

void advance_async_done(void)
{
#ifdef USE_SMP
	if (!ASYNC.init_flag)
		return;

	log_std(("osd: advance_async_done\n"));

	pthread_mutex_lock(&ASYNC.mutex);
	ASYNC.exit_flag = 1;
	pthread_cond_signal(&ASYNC.cond_job);
	pthread_mutex_unlock(&ASYNC.mutex);

	/* the thread exits after completing the queue */
	pthread_join(ASYNC.thread_id, 0);

	/* the next functions run immediately */
	ASYNC.init_flag = 0;

	pthread_cond_destroy(&ASYNC.cond_done);
	pthread_cond_destroy(&ASYNC.cond_job);
	pthread_mutex_destroy(&ASYNC.mutex);
#endif
}

void advance_async_configure(adv_bool active, int omp_threads)
{
#ifdef USE_SMP
	if (!ASYNC.init_flag)
		return;

	pthread_mutex_lock(&ASYNC.mutex);

	/* the functions queued before must complete before running the next immediately */
	if (!active)
		async_drain();

	ASYNC.active_flag = active;
	ASYNC.omp_threads = omp_threads;

	pthread_mutex_unlock(&ASYNC.mutex);

	log_std(("osd: async thread %s, OpenMP threads %d\n", active ? "active" : "inactive", omp_threads));
#else
	(void)active;
	(void)omp_threads;
#endif
}

/**
 * Check if the emulation is using the work thread.
 * The thread exists in SMP mode for all the drivers, but only the ones
 * that render asynchronously queue functions to it.
 */
adv_bool advance_async_is_used(void)
{
#ifdef USE_SMP
	adv_bool used;

	if (!ASYNC.init_flag)
		return 0;

	/* active_flag changes in advance_async_configure(), always with the mutex */
	pthread_mutex_lock(&ASYNC.mutex);
	used = ASYNC.active_flag && ASYNC.used_flag;
	pthread_mutex_unlock(&ASYNC.mutex);

	return used;
#else
	return 0;
#endif
}

