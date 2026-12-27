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

#include "portable.h"

#include "clip.h"
#include "common.h"

#ifdef USE_CLIP_THREAD
#include <pthread.h>
#include <signal.h>
#ifdef _WIN32
#include <windows.h>
#endif
#endif

using namespace std;

// Max number of threads
#define CLIP_THREAD_MAX 16

// Stack of the threads. The default one depends on the system, and it may be too small.
#define CLIP_THREAD_STACK (2 * 1024 * 1024)

// -------------------------------------------------------------------------
// Clip Stream

// Decoded frame
struct clip_frame {
	unsigned width;
	unsigned height;
	unsigned pixel;
	vector<unsigned char> dat; // rows without any padding
	vector<unsigned char> pal; // empty if RGB
	double delay; // duration in seconds
};

/*
 * File and decoder of a clip, with the queue of the decoded frames.
 *
 * The decoder is used only by the step() function, called by a single thread
 * at time, the one that set the busy flag.
 * The queue is a circular buffer. The frames in the queue are used only by the
 * main thread, and the first free one only by the thread with the busy flag.
 * Only the number of frames and the flags are accessed by both, and they are
 * protected by the mutex of the pool.
 */
class clip_stream {
	friend class clip_pool;
	friend class clip_data;

	// protected by the mutex
	unsigned head; // first frame in the queue
	unsigned count; // number of frames in the queue
	bool busy; // a thread is decoding
	bool end; // nothing more to decode
	unsigned long long turn; // last time it was decoded

	// written before setting the end flag, and read after
	const char* error; // reason of the end, 0 if the clip is complete

	clip_frame queue[CLIP_QUEUE_MAX];

	// used only by step()
	adv_fz* f;
	unsigned size; // size of the MP4 file, 0 if it's a MNG
	adv_mng* mng_context;
#ifdef USE_MP4
	adv_mp4* mp4_context;
	adv_fz* memory; // MP4 file loaded in memory
#endif

	clip_stream(const clip_stream&);
	clip_stream& operator=(const clip_stream&);

	int step(clip_frame& frame);

public:
	clip_stream(adv_fz* Af, unsigned Asize);
	~clip_stream();
};

clip_stream::clip_stream(adv_fz* Af, unsigned Asize)
{
	head = 0;
	count = 0;
	busy = false;
	end = false;
	turn = 0;
	error = 0;
	f = Af;
	size = Asize;
	mng_context = 0;
#ifdef USE_MP4
	mp4_context = 0;
	memory = 0;
#endif
}

clip_stream::~clip_stream()
{
	if (mng_context)
		adv_mng_done(mng_context);
#ifdef USE_MP4
	if (mp4_context)
		adv_mp4_done(mp4_context);
	if (memory)
		fzclose(memory);
#endif
	fzclose(f);
}

/*
 * Decode the next frame, opening the decoder the first time.
 * It's called from the threads. It cannot use the log, error_set(), and any
 * other function with a global state. The errors are returned in the error
 * variable.
 *
 * The file is opened by the main thread, and it remains locked by it, see
 * fopen_lock() in fz.c. From here it's possible to read it with fzread(), but
 * a fzseek() or a fzclose() would wait forever. The MNG files are only read in
 * sequence. The MP4 ones also require to seek, and then they are loaded in
 * memory, because they are small.
 *
 * Return == 0 if ok, == 1 at the end of the clip, < 0 on error.
 */
int clip_stream::step(clip_frame& frame)
{
	unsigned pix_pixel;
	unsigned char* dat_ptr;
	unsigned dat_size;
	unsigned char* pix_ptr;
	unsigned pix_scanline;
	unsigned char* pal_ptr = 0;
	unsigned pal_size = 0;
	unsigned tick;
	int r;

#ifdef USE_MP4
	if (size) {
		if (!mp4_context) {
			unsigned char* data = (unsigned char*)malloc(size);
			if (!data) {
				error = "Low memory";
				return -1;
			}

			if (fzread(data, size, 1, f) != 1) {
				error = "Error reading the MP4 file";
				free(data);
				return -1;
			}

			memory = fzopenmemoryown(data, size);
			if (!memory) {
				error = "Low memory";
				free(data);
				return -1;
			}

			mp4_context = adv_mp4_init_r(memory, &error);
			if (!mp4_context)
				return -1;
		}

		r = adv_mp4_read_r(mp4_context, &frame.width, &frame.height, &pix_pixel, &dat_ptr, &dat_size, &pix_ptr, &pix_scanline, &tick, memory, &error);
		if (r != 0)
			return r;

		frame.delay = tick / (double)adv_mp4_frequency_get(mp4_context);
	} else
#endif
	{
		if (!mng_context) {
			mng_context = adv_mng_init_r(f, &error);
			if (!mng_context)
				return -1;
		}

		r = adv_mng_read_r(mng_context, &frame.width, &frame.height, &pix_pixel, &dat_ptr, &dat_size, &pix_ptr, &pix_scanline, &pal_ptr, &pal_size, &tick, f, &error);
		if (r != 0)
			return r;

		frame.delay = tick / (double)adv_mng_frequency_get(mng_context);
	}

	if (frame.width == 0 || frame.height == 0) {
		error = "Invalid frame size";
		free(pal_ptr);
		return -1;
	}

	// copy the frame, because the decoder reuses its buffer for the next one
	unsigned row = frame.width * pix_pixel;
	frame.pixel = pix_pixel;
	frame.dat.resize((size_t)row * frame.height);
	for (unsigned y = 0; y < frame.height; ++y)
		memcpy(&frame.dat[(size_t)row * y], pix_ptr + (size_t)pix_scanline * y, row);

	frame.pal.assign(pal_ptr, pal_ptr + pal_size);
	free(pal_ptr);

	return 0;
}

// -------------------------------------------------------------------------
// Clip Pool

#ifdef USE_CLIP_THREAD
struct clip_pool::sync {
	pthread_mutex_t mutex;
	pthread_cond_t cond; // signaled when there is something to decode, or to exit
	pthread_cond_t done; // signaled when a thread completes a frame
	pthread_t thread_map[CLIP_THREAD_MAX];
	unsigned thread_mac; // threads running
	unsigned thread_max; // threads allowed
	unsigned long long turn; // counter of the decoded frames
};

static unsigned clip_processor_count()
{
#ifdef _WIN32
	SYSTEM_INFO info;
	GetSystemInfo(&info);
	return info.dwNumberOfProcessors;
#elif defined(_SC_NPROCESSORS_ONLN)
	long count = sysconf(_SC_NPROCESSORS_ONLN);
	return count > 0 ? count : 1;
#else
	return 1;
#endif
}
#endif

clip_pool::clip_pool()
{
	s = 0;
	selected = 0;
	stopping = false;

#ifdef USE_CLIP_THREAD
	s = new struct sync;
	s->thread_mac = 0;
	s->thread_max = clip_processor_count();
	if (s->thread_max > CLIP_THREAD_MAX)
		s->thread_max = CLIP_THREAD_MAX;
	s->turn = 0;

	if (pthread_mutex_init(&s->mutex, 0) != 0) {
		delete s;
		s = 0;
	} else if (pthread_cond_init(&s->cond, 0) != 0) {
		pthread_mutex_destroy(&s->mutex);
		delete s;
		s = 0;
	} else if (pthread_cond_init(&s->done, 0) != 0) {
		pthread_cond_destroy(&s->cond);
		pthread_mutex_destroy(&s->mutex);
		delete s;
		s = 0;
	}
#endif
}

clip_pool::~clip_pool()
{
	stop();
}

void clip_pool::lock()
{
#ifdef USE_CLIP_THREAD
	if (s)
		pthread_mutex_lock(&s->mutex);
#endif
}

void clip_pool::unlock()
{
#ifdef USE_CLIP_THREAD
	if (s)
		pthread_mutex_unlock(&s->mutex);
#endif
}

// Wake a thread, after inserting a clip or making space in its queue
void clip_pool::wake()
{
#ifdef USE_CLIP_THREAD
	if (s)
		pthread_cond_signal(&s->cond);
#endif
}

// Choose the next clip to decode. It must be called with the mutex locked.
// The selected clip is always the first, and then the ones with less frames in
// the queue. If equal, the one that is waiting from more time, to be fair with
// all the clips when the processor is too slow.
clip_stream* clip_pool::pick()
{
	clip_stream* best = 0;

	for (list<clip_stream*>::iterator i = bag.begin(); i != bag.end(); ++i) {
		clip_stream* stream = *i;

		if (stream->busy || stream->end || stream->count == CLIP_QUEUE_MAX)
			continue;

		if (stream == selected)
			return stream;

		if (!best || stream->count < best->count || (stream->count == best->count && stream->turn < best->turn))
			best = stream;
	}

	return best;
}

#ifdef USE_CLIP_THREAD
void clip_pool::run()
{
	lock();

	while (!stopping) {
		clip_stream* stream = pick();

		if (!stream) {
			pthread_cond_wait(&s->cond, &s->mutex);
			continue;
		}

		clip_frame& frame = stream->queue[(stream->head + stream->count) % CLIP_QUEUE_MAX];
		stream->busy = true;
		stream->turn = ++s->turn;

		unlock();

		int r = stream->step(frame);

		lock();

		if (r == 0)
			++stream->count;
		else
			stream->end = true;

		// from now the main thread can delete it
		stream->busy = false;

		pthread_cond_signal(&s->done);
	}

	unlock();
}

#if defined(_WIN32) && defined(__i386__)
// In Windows at 32 bit the threads start with the stack aligned only at 4 bytes
__attribute__((force_align_arg_pointer))
#endif
void* clip_pool::thread_entry(void* arg)
{
	static_cast<clip_pool*>(arg)->run();
	return 0;
}

// Start another thread, if there are more clips than threads
void clip_pool::grow()
{
	if (!s || s->thread_mac >= s->thread_max || s->thread_mac >= bag.size())
		return;

	pthread_attr_t attr;
	if (pthread_attr_init(&attr) != 0)
		return;
	pthread_attr_setstacksize(&attr, CLIP_THREAD_STACK);

#ifndef _WIN32
	// the threads inherit the signal mask, and the signals must be handled only by the main thread
	sigset_t block;
	sigset_t restore;
	sigfillset(&block);
	pthread_sigmask(SIG_SETMASK, &block, &restore);
#endif

	int r = pthread_create(&s->thread_map[s->thread_mac], &attr, thread_entry, this);

#ifndef _WIN32
	pthread_sigmask(SIG_SETMASK, &restore, 0);
#endif

	pthread_attr_destroy(&attr);

	if (r != 0) {
		log_std(("ERROR:clip: error calling pthread_create()\n"));

		// go on with the threads already running. Without any, decode in the main one
		s->thread_max = s->thread_mac;
		if (!s->thread_mac) {
			pthread_cond_destroy(&s->done);
			pthread_cond_destroy(&s->cond);
			pthread_mutex_destroy(&s->mutex);
			delete s;
			s = 0;
		}
		return;
	}

	++s->thread_mac;
}
#else
void clip_pool::grow()
{
}
#endif

// Start to decode a clip
void clip_pool::insert(clip_stream* stream)
{
	lock();
	bag.push_back(stream);
	unlock();

	// the bag is changed only by the main thread, so here it can be read without the mutex
	grow();
	wake();
}

// Stop to decode a clip. It's deleted later by reap(), because a thread may be
// using it, and because deleting all the clips of a page takes a visible time.
void clip_pool::remove(clip_stream* stream)
{
	lock();
	bag.remove(stream);
	if (selected == stream)
		selected = 0;
	unlock();

	dead_bag.push_back(stream);
}

// Select the clip to decode before the others
void clip_pool::select(const clip_stream* stream)
{
	lock();
	selected = stream;
	unlock();
}

// Wait until there is a frame in the queue, or the clip ends.
// Without threads the frame is decoded here.
// Return false at the end of the clip, or on error.
bool clip_pool::wait(clip_stream* stream)
{
#ifdef USE_CLIP_THREAD
	if (s) {
		lock();
		while (stream->count == 0 && !stream->end)
			pthread_cond_wait(&s->done, &s->mutex);
		bool ready = stream->count != 0;
		unlock();

		return ready;
	}
#endif

	if (stream->count == 0 && !stream->end) {
		if (stream->step(stream->queue[stream->head]) == 0)
			stream->count = 1;
		else
			stream->end = true;
	}

	return stream->count != 0;
}

bool clip_pool::is_busy(const clip_stream* stream)
{
	lock();
	bool busy = stream->busy;
	unlock();

	return busy;
}

// Delete the removed clips not used anymore by the threads.
// It must be called periodically, and every time it uses only few milliseconds.
void clip_pool::reap()
{
	target_clock_t stop = target_clock() + TARGET_CLOCKS_PER_SEC / 500;

	for (list<clip_stream*>::iterator i = dead_bag.begin(); i != dead_bag.end(); ) {
		clip_stream* stream = *i;

		if (is_busy(stream)) {
			++i;
		} else {
			i = dead_bag.erase(i);
			delete stream;

			if (target_clock() > stop)
				break;
		}
	}
}

// Stop all the threads, waiting for the frames in progress.
// The next clips are decoded in the main thread.
void clip_pool::stop()
{
#ifdef USE_CLIP_THREAD
	if (s) {
		lock();
		stopping = true;
		pthread_cond_broadcast(&s->cond);
		unlock();

		for (unsigned i = 0; i < s->thread_mac; ++i)
			pthread_join(s->thread_map[i], 0);

		pthread_cond_destroy(&s->done);
		pthread_cond_destroy(&s->cond);
		pthread_mutex_destroy(&s->mutex);
		delete s;
		s = 0;
	}
#endif

	// without threads nothing is busy
	for (list<clip_stream*>::iterator i = dead_bag.begin(); i != dead_bag.end(); ++i)
		delete *i;
	dead_bag.clear();
}

// -------------------------------------------------------------------------
// Clip

clip_data::clip_data(clip_pool& Apool, const resource& Ares) : pool(Apool)
{
	stream = 0;
	active = true;
	running = false;
	waiting = true;
	res = Ares;
	wait = 0;
	count = 0;
}

clip_data::~clip_data()
{
	close();
}

// Open the file, and start to decode it
void clip_data::open()
{
	adv_fz* f = res.open();
	if (!f) {
		log_std(("ERROR:clip: error opening %s\n", res.path_get().c_str()));
		active = false;
		return;
	}

	unsigned size = 0;
	if (file_is_clip_mp4(res.path_get())) {
		off_t file_size = fzsize(f);
		if (file_size <= 0 || file_size > 0x7fffffff) {
			log_std(("ERROR:clip: invalid size of %s\n", res.path_get().c_str()));
			fzclose(f);
			active = false;
			return;
		}
		size = file_size;
	}

	stream = new clip_stream(f, size);
	count = 0;

	pool.insert(stream);
}

void clip_data::close()
{
	if (stream) {
		pool.remove(stream);
		stream = 0;
	}
}

void clip_data::rewind()
{
	close();

	active = true;
	running = false;
	waiting = true;
}

void clip_data::start()
{
	waiting = false;

	if (!active)
		return;
	if (running)
		return;

	if (!stream)
		open();

	running = true;
	wait = target_clock(); // reset the start time
}

// Decode this clip before the others
void clip_data::select()
{
	pool.select(stream);
}

// Start to decode the clip before showing it
void clip_data::prepare()
{
	if (active && !running && !stream)
		open();
}

adv_bitmap* clip_data::import(clip_frame& frame, adv_color_rgb* rgb_map, unsigned* rgb_max)
{
	return adv_bitmap_import_palette(rgb_map, rgb_max, frame.width, frame.height, frame.pixel, 0, 0, &frame.dat[0], frame.width * frame.pixel, frame.pal.empty() ? 0 : &frame.pal[0], frame.pal.size());
}

// Get the first frame, without removing it from the queue, waiting for its decoding.
// It's used as image of the cell before the start of the clip.
// Return 0 if the clip is not prepared, already started, or on error.
// Otherwise the bitmap must be released with adv_bitmap_free() before calling
// any other function.
adv_bitmap* clip_data::first_load(adv_color_rgb* rgb_map, unsigned* rgb_max)
{
	if (!stream || count != 0)
		return 0;

	if (!pool.wait(stream))
		return 0;

	return import(stream->queue[stream->head], rgb_map, rgb_max);
}

// Check if it's the time to show another frame, and if it's available.
// If it's not yet decoded the previous one is kept, without skipping any frame.
bool clip_data::is_old()
{
	if (!active || !running || !stream)
		return false;

	if (count != 0 && target_clock() <= wait)
		return false;

	// without threads it's decoded by load()
	if (!pool.s)
		return true;

	pool.lock();
	bool ready = stream->count != 0 || stream->end;
	pool.unlock();

	return ready;
}

// Get the next frame. It must be called only if is_old() returns true.
// Return 0 at the end of the clip, or on error. Otherwise the bitmap must be
// released with unload() before calling any other function.
adv_bitmap* clip_data::load(adv_color_rgb* rgb_map, unsigned* rgb_max)
{
	// with threads it never waits, because is_old() already checked it
	if (!pool.wait(stream)) {
		if (stream->error)
			log_std(("ERROR:clip: error reading %s, %s\n", res.path_get().c_str(), stream->error));

		// without any frame it's damaged or not supported, don't retry it at every loop
		if (count == 0)
			active = false;

		close();
		running = false;
		return 0;
	}

	clip_frame& frame = stream->queue[stream->head];

	// the first frame defines the start time
	if (count == 0)
		wait = target_clock();

	wait += (target_clock_t)(frame.delay * TARGET_CLOCKS_PER_SEC);

	// limit the late time to 1/10 second
	if (target_clock() - wait > TARGET_CLOCKS_PER_SEC / 10)
		wait = target_clock() - TARGET_CLOCKS_PER_SEC / 10;

	++count;

	return import(frame, rgb_map, rgb_max);
}

// Release the frame returned by load()
void clip_data::unload(adv_bitmap* bitmap)
{
	adv_bitmap_free(bitmap);

	pool.lock();
	stream->head = (stream->head + 1) % CLIP_QUEUE_MAX;
	--stream->count;
	pool.unlock();

	pool.wake();
}

