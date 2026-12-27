/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 1999, 2000, 2001, 2002, 2003 Andrea Mazzoleni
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
 */

#ifndef __CLIP_H
#define __CLIP_H

#include "resource.h"
#include "resize.h"

#include "advance.h"

#include <list>
#include <vector>

/**
 * Number of frames decoded in advance for each clip.
 *
 * With many clips a single frame is enough, because the threads are always one
 * frame behind the screen. But a big clip shown alone takes almost the time of
 * a frame to be decoded, and on a Raspberry Pi 4 it stutters with less than 3.
 */
#define CLIP_QUEUE_MAX 3

class clip_data;
class clip_stream;
struct clip_frame;

/**
 * Threads decoding the clips, and resizing the frames.
 *
 * When a thread is resizing a frame, another one can already decode the next frame
 * of the same clip. Otherwise a big clip shown alone would be too slow.
 *
 * All the functions must be called from the main thread, that is also the only
 * one that writes in the log, and draws. The files are opened by the threads,
 * because with the data not in memory it's slow, and closed by the main thread.
 * The threads are started when the first clips are opened, at most one for each
 * processor. Without threads the frames are prepared when they are requested.
 */
class clip_pool {
	friend class clip_data;

	struct sync;

	struct sync* s; ///< Mutex, condition and threads. It's 0 if the threads are not available.
	std::list<clip_stream*> bag; ///< Clips to decode. Protected by the mutex.
	std::list<clip_stream*> dead_bag; ///< Clips closed and not yet deleted. Used only by the main thread.
	const clip_stream* selected; ///< Clip to decode before the others. Protected by the mutex.
	bool stopping; ///< The threads must exit. Protected by the mutex.

	clip_pool(const clip_pool&);
	clip_pool& operator=(const clip_pool&);

	void lock();
	void unlock();
	void wake();
	clip_stream* pick();
	void run();
	void grow();
	bool is_busy(const clip_stream* stream);
	bool is_available(const clip_stream* stream);
	static void* thread_entry(void* arg);

public:
	clip_pool();
	~clip_pool();

	bool is_threaded() const { return s != 0; }
	void insert(clip_stream* stream);
	void remove(clip_stream* stream);
	void select(const clip_stream* stream);
	bool wait(clip_stream* stream);
	unsigned long long completed();
	void wait_completed(unsigned long long mark);
	void reap();
	void stop();
};

/**
 * Clip shown in a cell.
 */
class clip_data {
	clip_pool& pool;
	clip_stream* stream; ///< Decoder, 0 if closed.
	bool active;
	bool running;
	bool waiting;
	resource res;
	resize_format format; ///< Format of the frames.
	target_clock_t wait;
	unsigned count;

	clip_data();
	clip_data(const clip_data&);

	void open(bool ahead);
	void close();

public:
	clip_data(clip_pool& Apool, const resource& Ares, const resize_format& Aformat);
	~clip_data();

	void start();
	void rewind();
	void select();
	void prepare(bool ahead = false);
	void take(clip_data* other);

	bool is_prepared() const { return stream != 0 && count == 0; }
	bool is_first_ready();
	adv_bitmap* first_load();
	const adv_bitmap* load();
	void unload();
	bool is_waiting() const { return waiting; }
	bool is_old();
	bool is_first() const { return count == 1; }
	bool is_active() const { return active && running; }
	const resource& res_get() const { return res; }
	const resize_format& format_get() const { return format; }
};

#endif

