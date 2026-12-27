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
#include <sys/time.h>
#ifdef _WIN32
#include <windows.h>
#endif
#endif

using namespace std;

// Max number of threads
#define CLIP_THREAD_MAX 16

// Max time in microseconds waiting for a thread. It's also how often the keys are checked in the meantime.
#define CLIP_WAIT_MAX 5000

// Stack of the threads. The default one depends on the system, and it may be too small.
#define CLIP_THREAD_STACK (2 * 1024 * 1024)

// -------------------------------------------------------------------------
// Clip Stream

// Frame in the queue
struct clip_frame {
	bool ready; // it can be shown. Protected by the mutex

	// decoded frame, with the size of the clip
	unsigned width;
	unsigned height;
	unsigned pixel;
	vector<unsigned char> dat; // rows without any padding
	vector<unsigned char> pal; // empty if RGB
	double delay; // duration in seconds

	adv_bitmap* bitmap; // resized frame, with the format of the screen. Allocated when used the first time
};

/*
 * File and decoder of a clip, with the queue of the decoded frames.
 *
 * The decoder is used only by the step() function, called by a single thread
 * at time, the one that set the decoding flag.
 * The queue is a circular buffer. The first free frame is used only by the
 * thread that is decoding. When decoded it's added to the queue, but it's still
 * used only by the same thread to resize it, and then only by the main one when
 * it's ready.
 * The number of frames and the flags are accessed by all the threads, and they
 * are protected by the mutex of the pool.
 */
class clip_stream {
	friend class clip_pool;
	friend class clip_data;

	// protected by the mutex
	unsigned head; // first frame in the queue
	unsigned count; // number of frames in the queue
	unsigned busy; // number of threads using it
	bool decoding; // a thread is decoding
	bool end; // nothing more to decode
	bool ahead; // not yet shown, only the first frame is required
	unsigned long long turn; // last time it was decoded

	// written before setting the end flag, and read after
	const char* error; // reason of the end, 0 if the clip is complete

	clip_frame queue[CLIP_QUEUE_MAX];

	resize_format format; // format of the resized frames. Never changed

	// used only by step()
	resource res;
	adv_fz* f; // 0 if not yet opened
	adv_mng* mng_context;
#ifdef USE_MP4
	adv_mp4* mp4_context;
#endif

	clip_stream(const clip_stream&);
	clip_stream& operator=(const clip_stream&);

	int step(clip_frame& frame);
	void resize(clip_frame& frame, struct video_heap_struct* heap);

public:
	clip_stream(const resource& Ares, const resize_format& Aformat, bool Aahead);
	~clip_stream();
};

clip_stream::clip_stream(const resource& Ares, const resize_format& Aformat, bool Aahead) : format(Aformat), res(Ares)
{
	head = 0;
	count = 0;
	busy = 0;
	decoding = false;
	end = false;
	ahead = Aahead;
	turn = 0;
	error = 0;
	f = 0;
	mng_context = 0;
#ifdef USE_MP4
	mp4_context = 0;
#endif
	for (unsigned i = 0; i < CLIP_QUEUE_MAX; ++i) {
		queue[i].ready = false;
		queue[i].bitmap = 0;
	}
}

clip_stream::~clip_stream()
{
	for (unsigned i = 0; i < CLIP_QUEUE_MAX; ++i)
		adv_bitmap_free(queue[i].bitmap);
	if (mng_context)
		adv_mng_done(mng_context);
#ifdef USE_MP4
	if (mp4_context)
		adv_mp4_done(mp4_context);
#endif
	if (f) {
		fzlock(f);
		fzclose(f);
	}
}

/*
 * Decode the next frame, opening the file and the decoder the first time.
 * It's called from the threads. It cannot use the log, error_set(), and any
 * other function with a global state. The errors are returned in the error
 * variable.
 *
 * Only the data of the decoded frames is read from the file, to show quickly
 * the first one.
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

	if (!f) {
		f = res.open();
		if (!f) {
			error = "Error opening the file";
			return -1;
		}

		// the next frames may be decoded by other threads
		fzunlock(f);
	}

#ifdef USE_MP4
	if (file_is_clip_mp4(res.path_get())) {
		if (!mp4_context) {
			mp4_context = adv_mp4_init_r(f, &error);
			if (!mp4_context)
				return -1;
		}

		r = adv_mp4_read_r(mp4_context, &frame.width, &frame.height, &pix_pixel, &dat_ptr, &dat_size, &pix_ptr, &pix_scanline, &tick, f, &error);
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

/*
 * Resize a decoded frame to the format of the screen.
 * It's called from the threads, with the same limits of step(). It can run
 * at the same time of step(), because they always use different frames.
 */
void clip_stream::resize(clip_frame& frame, struct video_heap_struct* heap)
{
	adv_bitmap src;
	adv_color_rgb rgb_map[256];
	unsigned rgb_max = frame.pal.size() / 3;

	if (!frame.bitmap)
		frame.bitmap = resize_alloc(format);

	src.size_x = frame.width;
	src.size_y = frame.height;
	src.bytes_per_pixel = frame.pixel;
	src.bytes_per_scanline = frame.width * frame.pixel;
	src.ptr = &frame.dat[0];
	src.heap = 0;

	for (unsigned i = 0; i < rgb_max; ++i) {
		rgb_map[i].red = frame.pal[3 * i];
		rgb_map[i].green = frame.pal[3 * i + 1];
		rgb_map[i].blue = frame.pal[3 * i + 2];
		rgb_map[i].alpha = 0;
	}

	resize_run(frame.bitmap, &src, rgb_map, rgb_max, format, heap);
}

// -------------------------------------------------------------------------
// Clip Pool

#ifdef USE_CLIP_THREAD
struct clip_pool::sync {
	pthread_mutex_t mutex;
	pthread_cond_t cond; // signaled when there is something to decode, or to exit
	pthread_cond_t done; // signaled when a frame is ready, or a clip ends
	pthread_t thread_map[CLIP_THREAD_MAX];
	unsigned thread_mac; // threads running
	unsigned thread_max; // threads allowed
	unsigned long long turn; // counter of the started frames
	unsigned long long completed; // counter of the frames ready, and of the clips ended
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
	s->completed = 0;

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
// the queue. The clips not yet shown are after the ones without any frame, but
// before filling the queues. If equal, the one that is waiting from more time,
// to be fair with all the clips when the processor is too slow.
clip_stream* clip_pool::pick()
{
	clip_stream* best = 0;
	unsigned best_level = 0;

	for (list<clip_stream*>::iterator i = bag.begin(); i != bag.end(); ++i) {
		clip_stream* stream = *i;

		if (stream->decoding || stream->end || stream->count == CLIP_QUEUE_MAX)
			continue;

		if (stream->ahead && stream->count != 0)
			continue;

		if (stream == selected)
			return stream;

		unsigned level;
		if (stream->ahead)
			level = 1;
		else
			level = stream->count ? stream->count + 1 : 0;

		if (!best || level < best_level || (level == best_level && stream->turn < best->turn)) {
			best = stream;
			best_level = level;
		}
	}

	return best;
}

#ifdef USE_CLIP_THREAD
void clip_pool::run()
{
	struct video_heap_struct* heap = video_heap_init();

	lock();

	while (!stopping) {
		clip_stream* stream = pick();

		if (!stream) {
			pthread_cond_wait(&s->cond, &s->mutex);
			continue;
		}

		clip_frame& frame = stream->queue[(stream->head + stream->count) % CLIP_QUEUE_MAX];
		stream->turn = ++s->turn;
		stream->decoding = true;
		++stream->busy;

		unlock();

		int r = stream->step(frame);

		lock();

		stream->decoding = false;

		if (r == 0) {
			++stream->count;

			// now another thread can decode the next frame
			pthread_cond_signal(&s->cond);

			unlock();

			// resize it now, to complete the frame before starting another one
			stream->resize(frame, heap);

			lock();

			frame.ready = true;
		} else {
			stream->end = true;
		}

		++s->completed;
		pthread_cond_signal(&s->done);

		// from now the main thread can delete it
		--stream->busy;
	}

	unlock();

	video_heap_done(heap);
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

// Check if the next frame is ready, or if the clip is ended.
// It must be called with the mutex locked.
bool clip_pool::is_available(const clip_stream* stream)
{
	if (stream->count == 0)
		return stream->end;

	return stream->queue[stream->head].ready;
}

// Wait until the next frame is ready, or the clip ends.
// Without threads the frame is decoded and resized here.
// Return false at the end of the clip, or on error.
bool clip_pool::wait(clip_stream* stream)
{
#ifdef USE_CLIP_THREAD
	if (s) {
		lock();
		while (!is_available(stream))
			pthread_cond_wait(&s->done, &s->mutex);
		bool ready = stream->count != 0;
		unlock();

		return ready;
	}
#endif

	clip_frame& frame = stream->queue[stream->head];

	if (stream->count == 0 && !stream->end) {
		if (stream->step(frame) == 0)
			stream->count = 1;
		else
			stream->end = true;
	}

	if (stream->count != 0 && !frame.ready) {
		stream->resize(frame, 0);
		frame.ready = true;
	}

	return stream->count != 0;
}

// Get the counter to use with wait_completed()
unsigned long long clip_pool::completed()
{
#ifdef USE_CLIP_THREAD
	if (s) {
		lock();
		unsigned long long mark = s->completed;
		unlock();

		return mark;
	}
#endif

	return 0;
}

// Wait until something is decoded after the call to completed() that returned
// the specified counter, or for a short time.
void clip_pool::wait_completed(unsigned long long mark)
{
#ifdef USE_CLIP_THREAD
	if (s) {
		struct timeval now;
		struct timespec stop;

		gettimeofday(&now, 0);
		now.tv_usec += CLIP_WAIT_MAX;
		stop.tv_sec = now.tv_sec + now.tv_usec / 1000000;
		stop.tv_nsec = now.tv_usec % 1000000 * 1000;

		lock();
		while (s->completed == mark) {
			if (pthread_cond_timedwait(&s->done, &s->mutex, &stop) != 0)
				break;
		}
		unlock();
	}
#endif
}

bool clip_pool::is_busy(const clip_stream* stream)
{
	lock();
	bool busy = stream->busy != 0;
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

clip_data::clip_data(clip_pool& Apool, const resource& Ares, const resize_format& Aformat) : pool(Apool), format(Aformat)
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

// Start to decode the clip
void clip_data::open(bool ahead)
{
	stream = new clip_stream(res, format, ahead);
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
		open(false);

	running = true;
	wait = target_clock(); // reset the start time
}

// Decode this clip before the others
void clip_data::select()
{
	pool.select(stream);
}

// Start to decode the clip before showing it.
// If ahead, it's for a page not yet shown, and only the first frame is decoded,
// giving the precedence to the clips already in the screen.
void clip_data::prepare(bool ahead)
{
	if (active && !running && !stream)
		open(ahead);
}

// Continue the decoding started ahead by another clip of the same file, if it has the same format
void clip_data::take(clip_data* other)
{
	if (!active || running || stream || !other->is_prepared() || !(other->format == format))
		return;

	stream = other->stream;
	count = 0;
	other->stream = 0;

	pool.lock();
	stream->ahead = false;
	pool.unlock();

	pool.wake();
}

// Check if first_load() returns without waiting for the threads
bool clip_data::is_first_ready()
{
	// without threads it's decoded by first_load()
	if (!is_prepared() || !pool.s)
		return true;

	pool.lock();
	bool ready = pool.is_available(stream);
	pool.unlock();

	return ready;
}

// Get a copy of the first frame, without removing it from the queue, waiting for it.
// It's used as image of the cell before the start of the clip.
// Return 0 if the clip is not prepared, already started, or on error.
adv_bitmap* clip_data::first_load()
{
	if (!is_prepared())
		return 0;

	if (!pool.wait(stream))
		return 0;

	return adv_bitmap_dup(stream->queue[stream->head].bitmap);
}

// Check if it's the time to show another frame, and if it's available.
// If it's not yet ready the previous one is kept, without skipping any frame.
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
	bool ready = pool.is_available(stream);
	pool.unlock();

	return ready;
}

// Get the next frame. It must be called only if is_old() returns true.
// Return 0 at the end of the clip, or on error. Otherwise the bitmap must be
// released with unload() before calling any other function.
const adv_bitmap* clip_data::load()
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

	return frame.bitmap;
}

// Release the frame returned by load()
void clip_data::unload()
{
	pool.lock();
	stream->queue[stream->head].ready = false;
	stream->head = (stream->head + 1) % CLIP_QUEUE_MAX;
	--stream->count;
	pool.unlock();

	pool.wake();
}

