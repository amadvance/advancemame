// license:BSD-3-Clause
// copyright-holders:Ted Green

#include "includes/iteagle.h"
#include "cpu/mips/mips3.h"
#include "streams.h"

#define SAMPLE_RATE 22050
#define CONTROL (0x00 / 4)
#define STATUS (0x04 / 4)
#define PAGE (0x0c / 4)
#define SRC (0x10 / 4)
#define CODEC (0x14 / 4)
#define SERIAL (0x20 / 4)
#define COUNT (0x24 / 4)
#define HOST (0x30 / 4)

static struct {
	UINT32 base;
	UINT16 length, position;
	UINT32 count;
	UINT32 word;
	UINT8 lane;
} channel[3];

static sound_stream* stream;
static UINT32 regs[16], cache[64];
static UINT16 src_ram[128], codec[128];
static int bus_master;

static void update_irq(void)
{
	if (regs[STATUS] & 7)
		regs[STATUS] |= 0x80000000;
	else
		regs[STATUS] &= 0x7fffffff;
	cpunum_set_input_line(0, MIPS3_IRQ3, regs[STATUS] >> 31 ? ASSERT_LINE : CLEAR_LINE);
}

static void sample_done(int index)
{
	if (channel[index].count++ == (regs[COUNT + index] & 0xffff)) {
		if (!(regs[SERIAL] & (0x2000 << index)))
			channel[index].count = 0;
		if (regs[SERIAL] & (0x100 << index))
			regs[STATUS] |= 4 >> index;
	}
}

static void audio_update(void* param, stream_sample_t** inputs, stream_sample_t** outputs, int samples)
{
	int i, index;
	UINT32 old_status = regs[STATUS];

	for (i = 0; i < samples; i++) {
		int left = 0, right = 0;

		for (index = 0; index < 3; index++) {
			int format = (regs[SERIAL] >> (2 * index)) & 3;
			UINT32 word;

			if (!(regs[CONTROL] & (0x40 >> index)) ||
				(index < 2 && (regs[SERIAL] & (0x800 << index))) ||
				channel[index].count > (regs[COUNT + index] & 0xffff))
				continue;

			if (index == 2) {
				if (bus_master && ++channel[index].lane == (4 >> ((format + 1) / 2))) {
					iteagle_pci_dma_w(channel[index].base + 4 * channel[index].position, 0);
					if (channel[index].position++ == channel[index].length)
						channel[index].position = 0;
					channel[index].lane = 0;
				}
			} else if (bus_master) {
				if (!channel[index].lane) {
					channel[index].word = iteagle_pci_dma_r(channel[index].base + 4 * channel[index].position);
					if (channel[index].position++ == channel[index].length)
						channel[index].position = 0;
				}

				word = channel[index].word >> (8 * channel[index].lane);
				switch (format) {
				case 0 :
					left += (((int)word & 0xff) - 128) * 256;
					right += (((int)word & 0xff) - 128) * 256;
					break;
				case 1 :
					left += (((int)word & 0xff) - 128) * 256;
					right += (((int)(word >> 8) & 0xff) - 128) * 256;
					break;
				case 2 :
					left += (INT16)word;
					right += (INT16)word;
					break;
				case 3 :
					left += (INT16)word;
					right += (INT16)(word >> 16);
					break;
				}
				channel[index].lane = (channel[index].lane + (1 << ((format + 1) / 2))) & 3;
			}
			sample_done(index);
		}

		outputs[0][i] = left;
		outputs[1][i] = right;
	}

	if (old_status != regs[STATUS])
		update_irq();
}

static void audio_tick(int param)
{
	if (regs[CONTROL] & 0x70)
		stream_update(stream, 0);
}

static void* audio_start(int clock, const struct CustomSound_interface* config)
{
	stream = stream_create(0, 2, SAMPLE_RATE, NULL, audio_update);
	/* Service sample-count interrupts even between mixer updates. */
	timer_pulse(TIME_IN_HZ(SAMPLE_RATE / 16), 0, audio_tick);
	return stream;
}

static void audio_reset(void* token)
{
	stream_update(stream, 0);
	memset(regs, 0, sizeof(regs));
	memset(channel, 0, sizeof(channel));
	memset(cache, 0, sizeof(cache));
	memset(src_ram, 0, sizeof(src_ram));
	memset(codec, 0, sizeof(codec));
	codec[0] = 0x0800;
	bus_master = 0;
	update_irq();
}

const struct CustomSound_interface iteagle_es1373_interface =
{
	audio_start, NULL, audio_reset
};

static int host_channel(offs_t offset)
{
	switch (regs[PAGE] & 15) {
	case 12 : return (offset - HOST) / 2;
	case 13 : if (offset < HOST + 2) return 2;
	}
	return -1;
}

READ32_HANDLER(iteagle_es1373_r)
{
	int index;

	stream_update(stream, 0);
	if (offset >= HOST) {
		index = host_channel(offset);
		if (index >= 0)
			return offset & 1 ? ((UINT32)channel[index].position << 16) | channel[index].length : channel[index].base;
		return cache[((regs[PAGE] & 15) << 2) | (offset - HOST)];
	}
	if (offset >= COUNT && offset < HOST)
		return ((regs[offset] - channel[offset - COUNT].count) << 16) | (regs[offset] & 0xffff);
	return regs[offset];
}

WRITE32_HANDLER(iteagle_es1373_w)
{
	UINT32 value;
	int index;

	stream_update(stream, 0);
	if (offset == STATUS)
		return;

	if (offset >= HOST) {
		UINT32* entry = &cache[((regs[PAGE] & 15) << 2) | (offset - HOST)];
		COMBINE_DATA(entry);
		index = host_channel(offset);
		if (index >= 0) {
			if (offset & 1) {
				channel[index].length = *entry;
				channel[index].position = *entry >> 16;
				channel[index].lane = 0;
			} else
				channel[index].base = *entry;
		}
		return;
	}

	COMBINE_DATA(&regs[offset]);
	value = regs[offset];
	switch (offset) {
	case SRC :
		index = (value >> 25) & 127;
		if (value & 0x01000000)
			src_ram[index] = value;
		else
			regs[SRC] = (value & 0xffff0000) | src_ram[index];
		break;
	case CODEC :
		index = (value >> 16) & 127;
		if (value & 0x00800000)
			regs[CODEC] = (value & 0xffff0000) | codec[index] | 0x80000000;
		else
			codec[index] = value;
		break;
	case SERIAL :
		for (index = 0; index < 3; index++)
			if (!(value & (0x100 << index)))
				regs[STATUS] &= ~(4 >> index);
		update_irq();
		break;
	case COUNT :
	case COUNT + 1 :
	case COUNT + 2 :
		channel[offset - COUNT].count = 0;
		break;
	}
}

void iteagle_es1373_bus_master(int enable)
{
	stream_update(stream, 0);
	bus_master = enable;
}

/**
 * Register the state of the sound hardware
 */
void iteagle_sound_state_save_register(void)
{
	int i;

	for (i = 0; i < 3; ++i) {
		state_save_register_item("channel", i, channel[i].base);
		state_save_register_item("channel", i, channel[i].length);
		state_save_register_item("channel", i, channel[i].position);
		state_save_register_item("channel", i, channel[i].count);
		state_save_register_item("channel", i, channel[i].word);
		state_save_register_item("channel", i, channel[i].lane);
	}
	state_save_register_global_array(regs);
	state_save_register_global_array(cache);
	state_save_register_global_array(src_ram);
	state_save_register_global_array(codec);
	state_save_register_global(bus_master);
}

