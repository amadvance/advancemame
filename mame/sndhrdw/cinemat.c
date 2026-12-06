// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Andrea Mazzoleni
/***************************************************************************

    Cinematronics vector hardware

    Special thanks to Neil Bradley, Zonn Moore, and Jeff Mitchell of the
    Retrocade Alliance

    Update:
    6/27/99 Jim Hernandez -- 1st Attempt at Fixing Drone Star Castle sound and
                             pitch adjustments.
    6/30/99 MLR added Rip Off, Solar Quest, Armor Attack (no samples yet)

    Bugs: Sometimes the death explosion (small explosion) does not trigger.

***************************************************************************/

/*
    Differences from MAME:

    Speed Freak and Boxing Bugs are synthesized here: MAME emulates their
    sound boards with netlists (nl_speedfrk.cpp, nl_boxingb.cpp). Speed
    Freak approximates the counter and noise outputs, without the analog
    mixing. Boxing Bugs follows the digital wiring of the netlist, with
    approximations of its analog voices.
*/

#include "driver.h"
#include "cpu/ccpu/ccpu.h"
#include "cpu/z80/z80daisy.h"
#include "machine/z80ctc.h"
#include "cinemat.h"
#include "sound/samples.h"
#include "sound/ay8910.h"
#include "sound/custom.h"
#include "streams.h"
#include <math.h>


/*************************************
 *
 *  Macros
 *
 *************************************/

#define RISING_EDGE(bit, changed, val)	(((changed) & (bit)) && ((val) & (bit)))
#define FALLING_EDGE(bit, changed, val)	(((changed) & (bit)) && !((val) & (bit)))

#define SOUNDVAL_RISING_EDGE(bit)		RISING_EDGE(bit, bits_changed, sound_val)
#define SOUNDVAL_FALLING_EDGE(bit)		FALLING_EDGE(bit, bits_changed, sound_val)

#define SHIFTREG_RISING_EDGE(bit)		RISING_EDGE(bit, (last_shift ^ current_shift), current_shift)
#define SHIFTREG_FALLING_EDGE(bit)		FALLING_EDGE(bit, (last_shift ^ current_shift), current_shift)

#define SHIFTREG2_RISING_EDGE(bit)		RISING_EDGE(bit, (last_shift2 ^ current_shift), current_shift)
#define SHIFTREG2_FALLING_EDGE(bit)		FALLING_EDGE(bit, (last_shift2 ^ current_shift), current_shift)



/*************************************
 *
 *  Global variables
 *
 *************************************/

static void (*sound_handler)(UINT8 sound_val, UINT8 bits_changed);
static UINT8 sound_control;

/* general shift register variables */
static UINT32 current_shift;
static UINT32 last_shift;
static UINT32 last_shift2;
static UINT32 current_pitch;
static UINT32 last_frame;

/* Rockola sound variables */
static UINT8 sound_fifo[16];
static UINT8 sound_fifo_in;
static UINT8 sound_fifo_out;
static UINT8 last_portb_write;



/*************************************
 *
 *  Generic sound write
 *
 *************************************/

WRITE8_HANDLER( cinemat_sound_control_w )
{
	UINT8 oldval = sound_control;

	/* form an 8-bit value with the new bit */
	sound_control = (sound_control & ~(1 << offset)) | ((data & 1) << offset);

	/* if something changed, call the sound subroutine */
	if ((sound_control != oldval) && sound_handler)
		(*sound_handler)(sound_control, sound_control ^ oldval);
}



/*************************************
 *
 *  Generic sound init
 *
 *************************************/

static void generic_init(void (*callback)(UINT8, UINT8))
{
	/* call the standard init */
	machine_reset_cinemat();

	/* set the sound handler */
	sound_handler = callback;

	/* reset sound control */
	sound_control = 0x9f;

	/* reset shift register values */
    current_shift = 0xffff;
    last_shift = 0xffff;
    last_shift2 = 0xffff;

	/* reset frame counters */
    last_frame = 0;

	/* reset Star Castle pitch */
    current_pitch = 0x20000;

    /* register for save states */
    state_save_register_global(sound_control);
    state_save_register_global(current_shift);
    state_save_register_global(last_shift);
    state_save_register_global(last_shift2);
    state_save_register_global(current_pitch);
    state_save_register_global(last_frame);
    state_save_register_global_array(sound_fifo);
    state_save_register_global(sound_fifo_in);
    state_save_register_global(sound_fifo_out);
    state_save_register_global(last_portb_write);
}



/*************************************
 *
 *  Space Wars
 *
 *************************************/

static const char *spacewar_sample_names[] =
{
	"*spacewar",
	"explode1.wav",
	"fire1.wav",
	"idle.wav",
	"thrust1.wav",
	"thrust2.wav",
	"pop.wav",
	"explode2.wav",
	"fire2.wav",
    0
};

static struct Samplesinterface spacewar_samples_interface =
{
	8,
	spacewar_sample_names
};

static void spacewar_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	/* Explosion - rising edge */
	if (SOUNDVAL_RISING_EDGE(0x01))
		sample_start(0, (mame_rand() & 1) ? 0 : 6, 0);

	/* Fire sound - rising edge */
	if (SOUNDVAL_RISING_EDGE(0x02))
		sample_start(1, (mame_rand() & 1) ? 1 : 7, 0);

	/* Player 1 thrust - 0=on, 1=off */
	if (SOUNDVAL_FALLING_EDGE(0x04))
		sample_start(3, 3, 1);
	if (SOUNDVAL_RISING_EDGE(0x04))
		sample_stop(3);

	/* Player 2 thrust - 0=on, 1-off */
	if (SOUNDVAL_FALLING_EDGE(0x08))
		sample_start(4, 4, 1);
	if (SOUNDVAL_RISING_EDGE(0x08))
		sample_stop(4);

	/* Mute - 0=off, 1=on */
	if (SOUNDVAL_FALLING_EDGE(0x10))
		sample_start(2, 2, 1);	/* play idle sound */
	if (SOUNDVAL_RISING_EDGE(0x10))
	{
        int i;

		/* turn off all but the idle sound */
		for (i = 0; i < 5; i++)
			if (i != 2)
				sample_stop(i);

		/* Pop when board is shut off */
		sample_start(2, 5, 0);
	}
}

static MACHINE_RESET( spacewar )
{
	generic_init(spacewar_sound_w);
}

MACHINE_DRIVER_START( spacewar_sound )
	MDRV_MACHINE_RESET(spacewar)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(spacewar_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Barrier
 *
 *************************************/

static const char *barrier_sample_names[] =
{
	"*barrier",
	"playrdie.wav",
	"playmove.wav",
	"enemmove.wav",
    0
};

static struct Samplesinterface barrier_samples_interface =
{
	3,
	barrier_sample_names
};

static void barrier_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	/* Player die - rising edge */
	if (SOUNDVAL_RISING_EDGE(0x01))
		sample_start(0, 0, 0);

	/* Player move - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x02))
		sample_start(1, 1, 0);

	/* Enemy move - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x04))
		sample_start(2, 2, 0);
}

static MACHINE_RESET( barrier )
{
	generic_init(barrier_sound_w);
}

MACHINE_DRIVER_START( barrier_sound )
	MDRV_MACHINE_RESET(barrier)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(barrier_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Speed Freak
 *
 *************************************/

/* Approximate the counter and noise outputs; the analog mixing is not modeled. */
static sound_stream *speedfrk_stream;
static UINT64 speedfrk_engine_phase;
static UINT32 speedfrk_noise_phase;
static UINT32 speedfrk_horn_phase;
static UINT32 speedfrk_noise;
static UINT8 speedfrk_noise_volume;
static UINT8 speedfrk_audio_control;

static void speedfrk_update(void *param, stream_sample_t **inputs, stream_sample_t **outputs, int length)
{
	stream_sample_t *buffer = outputs[0];
	UINT32 rate = Machine->sample_rate ? Machine->sample_rate : 44100;
	UINT32 divisor = 4096 - (current_shift & 0x0fff);

	while (length--)
	{
		int output = 0;

		if (!(speedfrk_audio_control & 0x01) && (speedfrk_audio_control & 0x02))
		{
			speedfrk_engine_phase += 1000000;
			while (speedfrk_engine_phase >= (UINT64)rate * divisor * 16)
				speedfrk_engine_phase -= (UINT64)rate * divisor * 16;
			output += speedfrk_engine_phase < (UINT64)rate * divisor * 8 ? 4500 : -4500;
		}

		speedfrk_noise_phase += 19000;
		while (speedfrk_noise_phase >= rate)
		{
			speedfrk_noise_phase -= rate;
			speedfrk_noise = (speedfrk_noise << 1) | (((speedfrk_noise >> 15) ^ (speedfrk_noise >> 12) ^ (speedfrk_noise >> 3) ^ speedfrk_noise ^ 1) & 1);
		}
		output += (speedfrk_noise & 0x8000 ? 1 : -1) * speedfrk_noise_volume * 250;

		if (!(speedfrk_audio_control & 0x80))
		{
			speedfrk_horn_phase += 244;
			if (speedfrk_horn_phase >= rate * 2)
				speedfrk_horn_phase -= rate * 2;
			output += speedfrk_horn_phase < rate ? 2500 : -2500;
		}
		*buffer++ = output;
	}
}

static void *speedfrk_sound_start(int clock, const struct CustomSound_interface *config)
{
	speedfrk_stream = stream_create(0, 1, Machine->sample_rate ? Machine->sample_rate : 44100, NULL, speedfrk_update);
	return auto_malloc(1);
}

static struct CustomSound_interface speedfrk_sound_interface =
{
	speedfrk_sound_start, NULL, NULL, NULL
};

static const char *speedfrk_sample_names[] =
{
	"*speedfrk",
	"offroad.wav",
    NULL
};

static struct Samplesinterface speedfrk_samples_interface =
{
	1,
	speedfrk_sample_names
};

static void speedfrk_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	stream_update(speedfrk_stream, 0);
	speedfrk_audio_control = sound_val;

	if (SOUNDVAL_FALLING_EDGE(0x08))
		current_shift = ((current_shift << 1) | ((~sound_val >> 2) & 1)) & 0xffff;
	if (sound_val & 0x02)
		speedfrk_noise_volume = (current_shift >> 12) & 0x0f;

	if (SOUNDVAL_RISING_EDGE(0x10))
		sample_start(0, 0, 1);
	if (SOUNDVAL_FALLING_EDGE(0x10))
		sample_stop(0);

	set_led_status(0, ~sound_val & 0x02);
}

static MACHINE_RESET( speedfrk )
{
	generic_init(speedfrk_sound_w);
	speedfrk_engine_phase = 0;
	speedfrk_noise_phase = 0;
	speedfrk_horn_phase = 0;
	speedfrk_noise = 0;
	speedfrk_noise_volume = 0;
	speedfrk_audio_control = 0x9f;
}

MACHINE_DRIVER_START( speedfrk_sound )
	MDRV_MACHINE_RESET(speedfrk)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(speedfrk_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)

	MDRV_SOUND_ADD(CUSTOM, 0)
	MDRV_SOUND_CONFIG(speedfrk_sound_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Star Hawk
 *
 *************************************/

static const char *starhawk_sample_names[] =
{
	"*starhawk",
	"explode.wav",
	"rlaser.wav",
	"llaser.wav",
	"k.wav",
	"master.wav",
	"kexit.wav",
    NULL
};

static struct Samplesinterface starhawk_samples_interface =
{
	5,
	starhawk_sample_names
};

static void starhawk_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	/* explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x01))
		sample_start(0, 0, 0);

	/* right laser - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x02))
		sample_start(1, 1, 0);

	/* left laser - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x04))
		sample_start(2, 2, 0);

	/* K - 0=on, 1=off */
	if (SOUNDVAL_FALLING_EDGE(0x08))
		sample_start(3, 3, 1);
	if (SOUNDVAL_RISING_EDGE(0x08))
		sample_stop(3);

	/* master - 0=on, 1=off */
	if (SOUNDVAL_FALLING_EDGE(0x10))
		sample_start(4, 4, 1);
	if (SOUNDVAL_RISING_EDGE(0x10))
		sample_stop(4);

	/* K exit - 1=on, 0=off */
	if (SOUNDVAL_RISING_EDGE(0x80))
		sample_start(3, 5, 1);
	if (SOUNDVAL_FALLING_EDGE(0x80))
		sample_stop(3);
}

static MACHINE_RESET( starhawk )
{
	generic_init(starhawk_sound_w);
}

MACHINE_DRIVER_START( starhawk_sound )
	MDRV_MACHINE_RESET(starhawk)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(starhawk_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Sundance
 *
 *************************************/

static const char *sundance_sample_names[] =
{
	"*sundance",
	"bong.wav",
	"whoosh.wav",
	"explsion.wav",
	"ping1.wav",
	"ping2.wav",
	"hatch.wav",
    0
};

static struct Samplesinterface sundance_samples_interface =
{
	6,
	sundance_sample_names
};

static void sundance_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	/* bong - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x01))
		sample_start(0, 0, 0);

	/* whoosh - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x02))
		sample_start(1, 1, 0);

	/* explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x04))
		sample_start(2, 2, 0);

	/* ping - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x08))
		sample_start(3, 3, 0);

	/* ping - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x10))
		sample_start(4, 4, 0);

	/* hatch - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x80))
		sample_start(5, 5, 0);
}

static MACHINE_RESET( sundance )
{
	generic_init(sundance_sound_w);
}

MACHINE_DRIVER_START( sundance_sound )
	MDRV_MACHINE_RESET(sundance)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(sundance_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Tail Gunner
 *
 *************************************/

static const char *tailg_sample_names[] =
{
	"*tailg",
	"sexplode.wav",
	"thrust1.wav",
	"slaser.wav",
	"shield.wav",
	"bounce.wav",
	"hypersp.wav",
    NULL
};

static struct Samplesinterface tailg_samples_interface =
{
	6,
	tailg_sample_names
};

static void tailg_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	/* the falling edge of bit 0x10 clocks bit 0x08 into the mux selected by bits 0x07 */
	if (SOUNDVAL_FALLING_EDGE(0x10))
	{
		/* update the shift register (actually just a simple mux) */
		current_shift = (current_shift & ~(1 << (sound_val & 7))) | (((sound_val >> 3) & 1) << (sound_val & 7));

		/* explosion - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x01))
			sample_start(0, 0, 0);

		/* rumble - 0=on, 1=off */
		if (SHIFTREG_FALLING_EDGE(0x02))
			sample_start(1, 1, 1);
		if (SHIFTREG_RISING_EDGE(0x02))
			sample_stop(1);

		/* laser - 0=on, 1=off */
		if (SHIFTREG_FALLING_EDGE(0x04))
			sample_start(2, 2, 1);
		if (SHIFTREG_RISING_EDGE(0x04))
			sample_stop(2);

		/* shield - 0=on, 1=off */
		if (SHIFTREG_FALLING_EDGE(0x08))
			sample_start(3, 3, 1);
		if (SHIFTREG_RISING_EDGE(0x08))
			sample_stop(3);

		/* bounce - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x10))
			sample_start(4, 4, 0);

		/* hyperspace - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x20))
			sample_start(5, 5, 0);

		/* LED */
		set_led_status(0, current_shift & 0x40);

		/* remember the previous value */
		last_shift = current_shift;
	}
}

static MACHINE_RESET( tailg )
{
	generic_init(tailg_sound_w);
}

MACHINE_DRIVER_START( tailg_sound )
	MDRV_MACHINE_RESET(tailg)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(tailg_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Warrior
 *
 *************************************/

static const char *warrior_sample_names[] =
{
	"*warrior",
	"bgmhum1.wav",
	"bgmhum2.wav",
	"killed.wav",
	"fall.wav",
	"appear.wav",
    NULL
};

static struct Samplesinterface warrior_samples_interface =
{
	5,
	warrior_sample_names
};

static void warrior_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	/* normal level - 0=on, 1=off */
	if (SOUNDVAL_FALLING_EDGE(0x01))
		sample_start(0, 0, 1);
	if (SOUNDVAL_RISING_EDGE(0x01))
		sample_stop(0);

	/* hi level - 0=on, 1=off */
	if (SOUNDVAL_FALLING_EDGE(0x02))
		sample_start(1, 1, 1);
	if (SOUNDVAL_RISING_EDGE(0x02))
		sample_stop(1);

	/* explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x04))
		sample_start(2, 2, 0);

	/* fall - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x08))
		sample_start(3, 3, 0);

	/* appear - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x10))
		sample_start(4, 4, 0);
}

static MACHINE_RESET( warrior )
{
	generic_init(warrior_sound_w);
}

MACHINE_DRIVER_START( warrior_sound )
	MDRV_MACHINE_RESET(warrior)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(warrior_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Armor Attack
 *
 *************************************/

static const char *armora_sample_names[] =
{
	"*armora",
    "loexp.wav",
    "jeepfire.wav",
	"hiexp.wav",
	"tankfire.wav",
	"tankeng.wav",
	"beep.wav",
	"chopper.wav",
    NULL
};

static struct Samplesinterface armora_samples_interface =
{
	7,
	armora_sample_names
};

static void armora_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	/* on the rising edge of bit 0x10, clock bit 0x80 into the shift register */
	if (SOUNDVAL_RISING_EDGE(0x10))
		current_shift = ((current_shift >> 1) & 0x7f) | (sound_val & 0x80);

	/* execute on the rising edge of bit 0x01 */
	if (SOUNDVAL_RISING_EDGE(0x01))
	{
		/* bits 0-4 control the tank sound speed */

		/* lo explosion - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x10))
			sample_start(0, 0, 0);

		/* jeep fire - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x20))
			sample_start(1, 1, 0);

		/* hi explosion - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x40))
			sample_start(2, 2, 0);

		/* tank fire - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x80))
			sample_start(3, 3, 0);

		/* remember the previous value */
		last_shift = current_shift;
	}

	/* tank sound - 0=on, 1=off */
	/* still not totally correct - should be multiple speeds based on remaining bits in shift reg */
	if (SOUNDVAL_FALLING_EDGE(0x02))
		sample_start(4, 4, 1);
	if (SOUNDVAL_RISING_EDGE(0x02))
		sample_stop(4);

	/* beep sound - 0=on, 1=off */
	if (SOUNDVAL_FALLING_EDGE(0x04))
		sample_start(5, 5, 1);
	if (SOUNDVAL_RISING_EDGE(0x04))
		sample_stop(5);

	/* chopper sound - 0=on, 1=off */
	if (SOUNDVAL_FALLING_EDGE(0x08))
		sample_start(6, 6, 1);
	if (SOUNDVAL_RISING_EDGE(0x08))
		sample_stop(6);
}

static MACHINE_RESET( armora )
{
	generic_init(armora_sound_w);
}

MACHINE_DRIVER_START( armora_sound )
	MDRV_MACHINE_RESET(armora)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(armora_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Ripoff
 *
 *************************************/

static const char *ripoff_sample_names[] =
{
	"*ripoff",
	"bonuslvl.wav",
	"eattack.wav",
	"shipfire.wav",
    "efire.wav",
	"explosn.wav",
	"bg1.wav",
	"bg2.wav",
	"bg3.wav",
	"bg4.wav",
	"bg5.wav",
	"bg6.wav",
	"bg7.wav",
	"bg8.wav",
    NULL
};

static struct Samplesinterface ripoff_samples_interface =
{
	6,
	ripoff_sample_names
};

static void ripoff_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	/* on the rising edge of bit 0x02, clock bit 0x01 into the shift register */
	if (SOUNDVAL_RISING_EDGE(0x02))
		current_shift = ((current_shift >> 1) & 0x7f) | ((sound_val << 7) & 0x80);

	/* execute on the rising edge of bit 0x04 */
	if (SOUNDVAL_RISING_EDGE(0x04))
	{
		/* background - 0=on, 1=off, selected by bits 0x38 */
		if ((((current_shift ^ last_shift) & 0x38) && !(current_shift & 0x04)) || SHIFTREG_FALLING_EDGE(0x04))
			sample_start(5, 5 + ((current_shift >> 3) & 7), 1);
		if (SHIFTREG_RISING_EDGE(0x04))
			sample_stop(5);

		/* beep - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x02))
			sample_start(0, 0, 0);

		/* motor - 0=on, 1=off */
		if (SHIFTREG_FALLING_EDGE(0x01))
			sample_start(1, 1, 1);
		if (SHIFTREG_RISING_EDGE(0x01))
			sample_stop(1);

		/* remember the previous value */
		last_shift = current_shift;
	}

	/* torpedo - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x08))
		sample_start(2, 2, 0);

	/* laser - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x10))
		sample_start(3, 3, 0);

	/* explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x80))
		sample_start(4, 4, 0);
}

static MACHINE_RESET( ripoff )
{
	generic_init(ripoff_sound_w);
}

MACHINE_DRIVER_START( ripoff_sound )
	MDRV_MACHINE_RESET(ripoff)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(ripoff_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Star Castle
 *
 *************************************/

static const char *starcas_sample_names[] =
{
	"*starcas",
	"cfire.wav",
	"shield.wav",
	"star.wav",
	"thrust.wav",
	"drone.wav",
	"lexplode.wav",
	"sexplode.wav",
	"pfire.wav",
    0
};

static struct Samplesinterface starcas_samples_interface =
{
	8,
	starcas_sample_names
};

static void starcas_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
    UINT32 target_pitch;

	/* on the rising edge of bit 0x10, clock bit 0x80 into the shift register */
	if (SOUNDVAL_RISING_EDGE(0x10))
		current_shift = ((current_shift >> 1) & 0x7f) | (sound_val & 0x80);

	/* execute on the rising edge of bit 0x01 */
	if (SOUNDVAL_RISING_EDGE(0x01))
	{
		/* fireball - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x80))
			sample_start(0, 0, 0);

		/* shield hit - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x40))
			sample_start(1, 1, 0);

		/* star sound - 0=off, 1=on */
		if (SHIFTREG_RISING_EDGE(0x20))
			sample_start(2, 2, 1);
		if (SHIFTREG_FALLING_EDGE(0x20))
			sample_stop(2);

		/* thrust sound - 1=off, 0=on*/
		if (SHIFTREG_FALLING_EDGE(0x10))
			sample_start(3, 3, 1);
		if (SHIFTREG_RISING_EDGE(0x10))
			sample_stop(3);

		/* drone - 1=off, 0=on */
		if (SHIFTREG_FALLING_EDGE(0x08))
			sample_start(4, 4, 1);
		if (SHIFTREG_RISING_EDGE(0x08))
			sample_stop(4);

		/* latch the drone pitch */
		target_pitch = (current_shift & 7) + ((current_shift & 2) << 2);
        target_pitch = 0x10000 + (target_pitch << 12);

        /* once per frame slide the pitch toward the target */
        if (cpu_getcurrentframe() > last_frame)
        {
            if (current_pitch > target_pitch)
                current_pitch -= 300;
            if (current_pitch < target_pitch)
                current_pitch += 200;
            sample_set_freq(4, current_pitch);
            last_frame = cpu_getcurrentframe();
        }

		/* remember the previous value */
		last_shift = current_shift;
	}

	/* loud explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x02))
		sample_start(5, 5, 0);

	/* soft explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x04))
		sample_start(6, 6, 0);

	/* player fire - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x08))
		sample_start(7, 7, 0);
}

static MACHINE_RESET( starcas )
{
	generic_init(starcas_sound_w);
}

MACHINE_DRIVER_START( starcas_sound )
	MDRV_MACHINE_RESET(starcas)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(starcas_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.5)
MACHINE_DRIVER_END



/*************************************
 *
 *  Solar Quest
 *
 *************************************/

static const char *solarq_sample_names[] =
{
	"*solarq",
    "bigexpl.wav",
	"smexpl.wav",
	"lthrust.wav",
	"slaser.wav",
	"pickup.wav",
	"nuke2.wav",
	"nuke1.wav",
    "music.wav",
    NULL
};

static struct Samplesinterface solarq_samples_interface =
{
	8,
	solarq_sample_names
};

static void solarq_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
    static float target_volume, current_volume;

	/* on the rising edge of bit 0x10, clock bit 0x80 into the shift register */
	if (SOUNDVAL_RISING_EDGE(0x10))
		current_shift = ((current_shift >> 1) & 0x7fff) | ((sound_val << 8) & 0x8000);

	/* execute on the rising edge of bit 0x02 */
	if (SOUNDVAL_RISING_EDGE(0x02))
	{
		/* only the upper 8 bits matter */
		current_shift >>= 8;

		/* loud explosion - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x80))
			sample_start(0, 0, 0);

		/* soft explosion - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x40))
			sample_start(1, 1, 0);

		/* thrust - 0=on, 1=off */
		if (SHIFTREG_FALLING_EDGE(0x20))
		{
			target_volume = 1.0;
			if (!sample_playing(2))
				sample_start(2, 2, 1);
		}
		if (SHIFTREG_RISING_EDGE(0x20))
			target_volume = 0;

		/* ramp the thrust volume */
        if (sample_playing(2) && cpu_getcurrentframe() > last_frame)
        {
            if (current_volume > target_volume)
                current_volume -= 0.078;
            if (current_volume < target_volume)
                current_volume += 0.078;
            if (current_volume > 0)
                sample_set_volume(2, current_volume);
            else
                sample_stop(2);
            last_frame = cpu_getcurrentframe();
        }

		/* fire - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x10))
			sample_start(3, 3, 0);

		/* capture - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x08))
			sample_start(4, 4, 0);

		/* nuke - 1=on, 0=off */
		if (SHIFTREG_RISING_EDGE(0x04))
			sample_start(5, 5, 1);
		if (SHIFTREG_FALLING_EDGE(0x04))
			sample_stop(5);

		/* photon - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x02))
			sample_start(6, 6, 0);

		/* remember the previous value */
		last_shift = current_shift;
	}

	/* clock music data on the rising edge of bit 0x01 */
	if (SOUNDVAL_RISING_EDGE(0x01))
	{
		int freq, vol;

		/* start/stop the music sample on the high bit */
		if (SHIFTREG2_RISING_EDGE(0x8000))
			sample_start(7, 7, 1);
		if (SHIFTREG2_FALLING_EDGE(0x8000))
			sample_stop(7);

		/* set the frequency */
		freq = 56818.181818 / (4096 - (current_shift & 0xfff));
		sample_set_freq(7, 44100 * freq / 1050);

		/* set the volume */
		vol = (~current_shift >> 12) & 7;
		sample_set_volume(7, vol / 7.0);

		/* remember the previous value */
		last_shift2 = current_shift;
    }
}

static MACHINE_RESET( solarq )
{
	generic_init(solarq_sound_w);
}

MACHINE_DRIVER_START( solarq_sound )
	MDRV_MACHINE_RESET(solarq)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(solarq_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.5)
MACHINE_DRIVER_END



/*************************************
 *
 *  Boxing Bugs
 *
 *************************************/

/*
 * Digital wiring and analog voice approximations based on Aaron Giles's
 * Boxing Bugs netlist (MAME, nl_boxingb.cpp, CC0-1.0).
 */
enum
{
	/* The first eight voices follow the bit order of U47. */
	BOXINGB_BEETLE,
	BOXINGB_DYING,
	BOXINGB_PUSH_B,
	BOXINGB_PUSH_A,
	BOXINGB_EGG,
	BOXINGB_CHIRP,
	BOXINGB_LOUD_EXPLOSION,
	BOXINGB_SOFT_EXPLOSION,
	BOXINGB_CANNON,
	BOXINGB_BOUNCE,
	BOXINGB_BELL,
	BOXINGB_MUSIC,
	BOXINGB_VOICES
};

static const struct
{
	float gain;
	float release;
	float start_hz;
	float end_hz;
	float sweep;
} boxingb_voice[BOXINGB_VOICES] =
{
	{  780, 0.003f, 270,  795, 0.037f }, /* beetle */
	{ 1550, 0.004f, 1740, 710, 0.037f }, /* dying bug */
	{  650, 0.025f, 106.3f, 106.3f, 0 }, /* pushing B */
	{  650, 0.025f, 212.6f, 212.6f, 0 }, /* pushing A */
	{ 1470, 0.002f, 2750, 760, 0.030f }, /* egg cracking */
	{ 2900, 0.002f, 190, 2700, 0.055f }, /* chirping birds */
	{ 6000, 0.230f, 0,      0, 0      }, /* loud explosion */
	{ 2700, 0.130f, 0,      0, 0      }, /* soft explosion */
	{ 2850, 0.002f, 450, 1260, 0.013f }, /* cannon */
	{ 1900, 0.300f, 145,   69, 0.085f }, /* bounce */
	{ 2800, 0.190f, 1700, 1700, 0     }, /* bell (also 2446 Hz) */
	{    0, 0.008f, 0,      0, 0      }  /* music (programmable) */
};

static sound_stream *boxingb_stream;
static float boxingb_sample_period;
static float boxingb_attack;
static float boxingb_release[BOXINGB_VOICES];
static float boxingb_sweep[BOXINGB_VOICES];
static float boxingb_noise_fast;
static float boxingb_noise_slow;
static float boxingb_noise_gain;

static struct
{
	UINT16 music;
	UINT8 effects;
	UINT8 direct;
	UINT8 chirp_shift;
	UINT32 chirp_clock;
	UINT32 noise_shift;
	float noise_fast;
	float noise_slow;
	float bell_phase;
	float level[BOXINGB_VOICES];
	float phase[BOXINGB_VOICES];
	float sweep[BOXINGB_VOICES];
} boxingb;

static float boxingb_phase_step(float phase, float step)
{
	phase += step;
	return phase - (int)phase;
}

/* Integrate the square wave over one sample, including any edge or wrap. */
static float boxingb_square(float phase, float next, float step)
{
	float before = phase < 0.5f ? phase : 1.0f - phase;
	float after = next < 0.5f ? next : 1.0f - next;

	return (after - before) / step;
}

static void boxingb_sound_update(void *param, stream_sample_t **inputs, stream_sample_t **outputs, int length)
{
	static const float music_gain[4] = { 4550, 1870, 2680, 0 };
	stream_sample_t *buffer = outputs[0];
	unsigned active = boxingb.effects ^ 0xf3;
	float music_step = (20000000.0f / (4 * 9 * 2 * 4)) * boxingb_sample_period / (4096 - (boxingb.music & 0x0fff));
	int voice, sample;

	if (!(boxingb.music & 0x4000))
		active |= 1 << BOXINGB_CANNON;
	if (!(boxingb.direct & 0x04))
		active |= 1 << BOXINGB_BOUNCE;
	if (!(boxingb.direct & 0x08))
		active |= 1 << BOXINGB_BELL;
	if (boxingb.music & 0x8000)
		active |= 1 << BOXINGB_MUSIC;

	memset(buffer, 0, length * sizeof(*buffer));

	/* The two explosion gates feed the same noise source through the
	   board's low-pass network and have different discharge times. */
	if ((active & 0xc0) || boxingb.level[BOXINGB_LOUD_EXPLOSION] > 0.25f || boxingb.level[BOXINGB_SOFT_EXPLOSION] > 0.25f)
	{
		float loud = active & 0x40 ? boxingb_voice[BOXINGB_LOUD_EXPLOSION].gain : 0;
		float soft = active & 0x80 ? boxingb_voice[BOXINGB_SOFT_EXPLOSION].gain : 0;
		float loud_rate = loud ? boxingb_attack : boxingb_release[BOXINGB_LOUD_EXPLOSION];
		float soft_rate = soft ? boxingb_attack : boxingb_release[BOXINGB_SOFT_EXPLOSION];

		for (sample = 0; sample < length; ++sample)
		{
			float noise = boxingb.noise_shift & 1 ? 1.0f : -1.0f;
			boxingb.noise_shift = (boxingb.noise_shift >> 1) ^ (boxingb.noise_shift & 1 ? 0x80200003U : 0);
			boxingb.noise_fast += (noise - boxingb.noise_fast) * boxingb_noise_fast;
			boxingb.noise_slow += (boxingb.noise_fast - boxingb.noise_slow) * boxingb_noise_slow;
			boxingb.level[BOXINGB_LOUD_EXPLOSION] += (loud - boxingb.level[BOXINGB_LOUD_EXPLOSION]) * loud_rate;
			boxingb.level[BOXINGB_SOFT_EXPLOSION] += (soft - boxingb.level[BOXINGB_SOFT_EXPLOSION]) * soft_rate;
			buffer[sample] = boxingb.noise_slow * boxingb_noise_gain * (boxingb.level[BOXINGB_LOUD_EXPLOSION] + boxingb.level[BOXINGB_SOFT_EXPLOSION]);
		}
	}

	for (voice = 0; voice < BOXINGB_VOICES; ++voice)
	{
		int enabled = (active >> voice) & 1;
		float target = enabled ? boxingb_voice[voice].gain : 0;
		float rate = enabled ? boxingb_attack : boxingb_release[voice];
		float start_step = boxingb_voice[voice].start_hz * boxingb_sample_period;
		float sweep_step = (boxingb_voice[voice].end_hz - boxingb_voice[voice].start_hz) * boxingb_sample_period;

		if (voice == BOXINGB_LOUD_EXPLOSION || voice == BOXINGB_SOFT_EXPLOSION)
			continue;

		if (voice == BOXINGB_MUSIC)
		{
			/* MEN gates the divide-by-4096 preset counter. The two
			   attenuator switches have different resistor values. */
			target = enabled ? music_gain[(boxingb.music >> 12) & 3] : 0;
			start_step = music_step;
			if (music_step >= 0.5f)
				target = 0;
			rate = target < boxingb.level[voice] ? boxingb_release[voice] : boxingb_attack;
		}

		if (!target && boxingb.level[voice] <= 0.25f)
		{
			boxingb.level[voice] = 0;
			boxingb.sweep[voice] = 0;
			continue;
		}

		for (sample = 0; sample < length; ++sample)
		{
			float step, next, wave;

			boxingb.level[voice] += (target - boxingb.level[voice]) * rate;
			boxingb.sweep[voice] += (enabled - boxingb.sweep[voice]) * boxingb_sweep[voice];
			step = start_step + sweep_step * boxingb.sweep[voice];
			if (voice == BOXINGB_CHIRP)
			{
				/* U11 clocks from the divide-by-16 sound timebase. */
				boxingb.chirp_clock += 106;
				if (boxingb.chirp_clock >= Machine->sample_rate)
				{
					UINT8 bits = boxingb.chirp_shift;
					boxingb.chirp_clock -= Machine->sample_rate;
					boxingb.chirp_shift = (bits << 1) | (((bits >> 7) ^ (bits >> 3) ^ (bits >> 2) ^ (bits >> 1) ^ 1) & 1);
				}
				if (!(boxingb.chirp_shift & 0x80))
					step *= 0.8f;
			}

			next = boxingb_phase_step(boxingb.phase[voice], step);
			if (voice == BOXINGB_DYING || voice == BOXINGB_EGG)
			{
				/* The three counter outputs are summed through a resistor ladder. */
				wave = ((int)(8 * next) * 2 - 7) * (1.0f / 7.0f);
			}
			else
				wave = boxingb_square(boxingb.phase[voice], next, step);

			boxingb.phase[voice] = next;

			if (voice == BOXINGB_CHIRP && !(boxingb.chirp_shift & 0x80))
				wave *= 0.2f;

			if (voice == BOXINGB_BELL)
			{
				float bell_step = 2446 * boxingb_sample_period;
				float bell_next = boxingb_phase_step(boxingb.bell_phase, bell_step);
				wave += boxingb_square(boxingb.bell_phase, bell_next, bell_step);
				boxingb.bell_phase = bell_next;
			}

			buffer[sample] += wave * boxingb.level[voice];
		}
	}
}

static void *boxingb_sound_start(int clock, const struct CustomSound_interface *config)
{
	int rate = Machine->sample_rate;
	int voice;

	boxingb_sample_period = 1.0f / rate;
	boxingb_attack = 1.0f - expf(-boxingb_sample_period / 0.001f);
	boxingb_noise_fast = 1.0f - expf(-boxingb_sample_period / 0.0006f);
	boxingb_noise_slow = 1.0f - expf(-boxingb_sample_period / 0.0016f);
	/* Compensate for the bandwidth of the noise source changing with sample rate. */
	boxingb_noise_gain = 0.8f * sqrtf(2 * rate * (0.0006f + 0.0016f));
	for (voice = 0; voice < BOXINGB_VOICES; ++voice)
	{
		boxingb_release[voice] = 1.0f - expf(-boxingb_sample_period / boxingb_voice[voice].release);
		boxingb_sweep[voice] = boxingb_voice[voice].sweep ? 1.0f - expf(-boxingb_sample_period / boxingb_voice[voice].sweep) : 0;
	}

	boxingb_stream = stream_create(0, 1, rate, NULL, boxingb_sound_update);
	state_save_register_global(boxingb.music);
	state_save_register_global(boxingb.effects);
	state_save_register_global(boxingb.direct);
	state_save_register_global(boxingb.chirp_shift);
	state_save_register_global(boxingb.chirp_clock);
	state_save_register_global(boxingb.noise_shift);
	state_save_register_global(boxingb.noise_fast);
	state_save_register_global(boxingb.noise_slow);
	state_save_register_global(boxingb.bell_phase);
	state_save_register_global_array(boxingb.level);
	state_save_register_global_array(boxingb.phase);
	state_save_register_global_array(boxingb.sweep);
	return &boxingb;
}

static void boxingb_sound_reset(void *token)
{
	stream_update(boxingb_stream, 0);
	memset(&boxingb, 0, sizeof(boxingb));
	boxingb.effects = 0xf3;
	boxingb.music = 0x7fff;
	boxingb.direct = 0x0c;
	boxingb.noise_shift = 1;
}

static const struct CustomSound_interface boxingb_sound_interface =
{
	boxingb_sound_start, NULL, boxingb_sound_reset, NULL
};

static void boxingb_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	UINT16 music = boxingb.music;
	UINT8 effects = boxingb.effects;
	UINT8 direct = sound_val & 0x0c;

	/* U49 and U39 are cascaded. Each strobe copies the corresponding
	   outputs to its own latch without consuming any serial bits. */
	if (SOUNDVAL_RISING_EDGE(0x10))
		current_shift = (current_shift >> 1) | ((sound_val & 0x80) << 8);
	if (SOUNDVAL_RISING_EDGE(0x02))
		effects = current_shift >> 8;
	if (SOUNDVAL_RISING_EDGE(0x01))
		music = current_shift;

	/* Output gates use the old values until this CPU write takes effect. */
	if (music != boxingb.music || effects != boxingb.effects || direct != boxingb.direct)
	{
		stream_update(boxingb_stream, 0);
		boxingb.music = music;
		boxingb.effects = effects;
		boxingb.direct = direct;
	}
}

static MACHINE_RESET( boxingb )
{
	generic_init(boxingb_sound_w);
}

MACHINE_DRIVER_START( boxingb_sound )
	MDRV_MACHINE_RESET(boxingb)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(CUSTOM, 0)
	MDRV_SOUND_CONFIG(boxingb_sound_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 1.0)
MACHINE_DRIVER_END



/*************************************
 *
 *  War of the Worlds (B&W)
 *
 *************************************/

static const char *wotw_sample_names[] =
{
	"*wotw",
	"cfire.wav",
	"shield.wav",
	"star.wav",
	"thrust.wav",
	"drone.wav",
	"lexplode.wav",
	"sexplode.wav",
	"pfire.wav",
    0
};

static struct Samplesinterface wotw_samples_interface =
{
	8,
	wotw_sample_names
};

static void wotw_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
    UINT32 target_pitch;

	/* on the rising edge of bit 0x10, clock bit 0x80 into the shift register */
	if (SOUNDVAL_RISING_EDGE(0x10))
		current_shift = ((current_shift >> 1) & 0x7f) | (sound_val & 0x80);

	/* execute on the rising edge of bit 0x01 */
	if (SOUNDVAL_RISING_EDGE(0x01))
	{
		/* fireball - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x80))
			sample_start(0, 0, 0);

		/* shield hit - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x40))
			sample_start(1, 1, 0);

		/* star sound - 0=off, 1=on */
		if (SHIFTREG_RISING_EDGE(0x20))
			sample_start(2, 2, 1);
		if (SHIFTREG_FALLING_EDGE(0x20))
			sample_stop(2);

		/* thrust sound - 1=off, 0=on*/
		if (SHIFTREG_FALLING_EDGE(0x10))
			sample_start(3, 3, 1);
		if (SHIFTREG_RISING_EDGE(0x10))
			sample_stop(3);

		/* drone - 1=off, 0=on */
		if (SHIFTREG_FALLING_EDGE(0x08))
			sample_start(4, 4, 1);
		if (SHIFTREG_RISING_EDGE(0x08))
			sample_stop(4);

		/* latch the drone pitch */
		target_pitch = (current_shift & 7) + ((current_shift & 2) << 2);
        target_pitch = 0x10000 + (target_pitch << 12);

        /* once per frame slide the pitch toward the target */
        if (cpu_getcurrentframe() > last_frame)
        {
            if (current_pitch > target_pitch)
                current_pitch -= 300;
            if (current_pitch < target_pitch)
                current_pitch += 200;
            sample_set_freq(4, current_pitch);
            last_frame = cpu_getcurrentframe();
        }

		/* remember the previous value */
		last_shift = current_shift;
	}

	/* loud explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x02))
		sample_start(5, 5, 0);

	/* soft explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x04))
		sample_start(6, 6, 0);

	/* player fire - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x08))
		sample_start(7, 7, 0);
}

static MACHINE_RESET( wotw )
{
	generic_init(wotw_sound_w);
}

MACHINE_DRIVER_START( wotw_sound )
	MDRV_MACHINE_RESET(wotw)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(wotw_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  War of the Worlds (color)
 *
 *************************************/

static const char *wotwc_sample_names[] =
{
	"*wotwc",
	"cfire.wav",
	"shield.wav",
	"star.wav",
	"thrust.wav",
	"drone.wav",
	"lexplode.wav",
	"sexplode.wav",
	"pfire.wav",
    0
};

static struct Samplesinterface wotwc_samples_interface =
{
	8,
	wotwc_sample_names
};

static void wotwc_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
    UINT32 target_pitch;

	/* on the rising edge of bit 0x10, clock bit 0x80 into the shift register */
	if (SOUNDVAL_RISING_EDGE(0x10))
		current_shift = ((current_shift >> 1) & 0x7f) | (sound_val & 0x80);

	/* execute on the rising edge of bit 0x01 */
	if (SOUNDVAL_RISING_EDGE(0x01))
	{
		/* fireball - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x80))
			sample_start(0, 0, 0);

		/* shield hit - falling edge */
		if (SHIFTREG_FALLING_EDGE(0x40))
			sample_start(1, 1, 0);

		/* star sound - 0=off, 1=on */
		if (SHIFTREG_RISING_EDGE(0x20))
			sample_start(2, 2, 1);
		if (SHIFTREG_FALLING_EDGE(0x20))
			sample_stop(2);

		/* thrust sound - 1=off, 0=on*/
		if (SHIFTREG_FALLING_EDGE(0x10))
			sample_start(3, 3, 1);
		if (SHIFTREG_RISING_EDGE(0x10))
			sample_stop(3);

		/* drone - 1=off, 0=on */
		if (SHIFTREG_FALLING_EDGE(0x08))
			sample_start(4, 4, 1);
		if (SHIFTREG_RISING_EDGE(0x08))
			sample_stop(4);

		/* latch the drone pitch */
		target_pitch = (current_shift & 7) + ((current_shift & 2) << 2);
        target_pitch = 0x10000 + (target_pitch << 12);

        /* once per frame slide the pitch toward the target */
        if (cpu_getcurrentframe() > last_frame)
        {
            if (current_pitch > target_pitch)
                current_pitch -= 300;
            if (current_pitch < target_pitch)
                current_pitch += 200;
            sample_set_freq(4, current_pitch);
            last_frame = cpu_getcurrentframe();
        }

		/* remember the previous value */
		last_shift = current_shift;
	}

	/* loud explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x02))
		sample_start(5, 5, 0);

	/* soft explosion - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x04))
		sample_start(6, 6, 0);

	/* player fire - falling edge */
	if (SOUNDVAL_FALLING_EDGE(0x08))
		sample_start(7, 7, 0);
}

static MACHINE_RESET( wotwc )
{
	generic_init(wotwc_sound_w);
}

MACHINE_DRIVER_START( wotwc_sound )
	MDRV_MACHINE_RESET(wotwc)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(SAMPLES, 0)
	MDRV_SOUND_CONFIG(wotwc_samples_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END



/*************************************
 *
 *  Demon
 *
 *************************************/

static void synced_sound_w(int param)
{
	sound_fifo[sound_fifo_in] = param;
	sound_fifo_in = (sound_fifo_in + 1) % 16;
}


static void demon_sound_w(UINT8 sound_val, UINT8 bits_changed)
{
	/* all inputs are inverted */
	sound_val = ~sound_val;

	/* watch for a 0->1 edge on bit 4 ("shift in") to clock in the new data */
	if ((bits_changed & 0x10) && (sound_val & 0x10))
		timer_set(TIME_NOW, sound_val & 0x0f, synced_sound_w);
}


static READ8_HANDLER( sound_porta_r )
{
	/* bits 0-3 are the sound data; bit 4 is the data ready */
	return sound_fifo[sound_fifo_out] | ((sound_fifo_in != sound_fifo_out) << 4);
}


static READ8_HANDLER( sound_portb_r )
{
	return last_portb_write;
}


static WRITE8_HANDLER( sound_portb_w )
{
	/* watch for a 0->1 edge on bit 0 ("shift out") to advance the data pointer */
	if ((data & 1) != (last_portb_write & 1) && (data & 1) != 0)
		sound_fifo_out = (sound_fifo_out + 1) % 16;

	/* watch for a 0->1 edge of bit 1 ("hard reset") to reset the FIFO */
	if ((data & 2) != (last_portb_write & 2) && (data & 2) != 0)
		sound_fifo_in = sound_fifo_out = 0;

	/* bit 2 controls the global mute */
	if ((data & 4) != (last_portb_write & 4))
		sound_global_enable(!(data & 4));

	/* remember the last value written */
	last_portb_write = data;
}


static WRITE8_HANDLER( sound_output_w )
{
	logerror("sound_output = %02X\n", data);
}


static struct AY8910interface demon_ay8910_interface_1 =
{
	sound_porta_r,
	sound_portb_r,
	0,
	sound_portb_w
};

static struct AY8910interface demon_ay8910_interface_3 =
{
	0,
	0,
	0,
	sound_output_w
};


static void ctc_interrupt(int state)
{
	cpunum_set_input_line(1, 0, state);
}


static z80ctc_interface demon_z80ctc_interface =
{
	0,               /* clock (filled in from the CPU clock) */
	0,               /* timer disables */
	ctc_interrupt,   /* interrupt handler */
	0,               /* ZC/TO0 callback */
	0,               /* ZC/TO1 callback */
	0                /* ZC/TO2 callback */
};


static MACHINE_RESET( demon_sound )
{
	/* generic init */
	generic_init(demon_sound_w);

	/* initialize the CTC interface */
	demon_z80ctc_interface.baseclock = Machine->drv->cpu[1].cpu_clock;
	z80ctc_init(0, &demon_z80ctc_interface);

	/* reset the FIFO */
	sound_fifo_in = sound_fifo_out = 0;
	last_portb_write = 0xff;

	/* turn off channel A on AY8910 #0 because it is used as a low-pass filter */
	AY8910_set_volume(0, 0, 0);
}


ADDRESS_MAP_START( demon_sound_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x0000, 0x1fff) AM_ROM
	AM_RANGE(0x3000, 0x33ff) AM_RAM
	AM_RANGE(0x4001, 0x4001) AM_READ(AY8910_read_port_0_r)
	AM_RANGE(0x4002, 0x4002) AM_WRITE(AY8910_write_port_0_w)
	AM_RANGE(0x4003, 0x4003) AM_WRITE(AY8910_control_port_0_w)
	AM_RANGE(0x5001, 0x5001) AM_READ(AY8910_read_port_1_r)
	AM_RANGE(0x5002, 0x5002) AM_WRITE(AY8910_write_port_1_w)
	AM_RANGE(0x5003, 0x5003) AM_WRITE(AY8910_control_port_1_w)
	AM_RANGE(0x6001, 0x6001) AM_READ(AY8910_read_port_2_r)
	AM_RANGE(0x6002, 0x6002) AM_WRITE(AY8910_write_port_2_w)
	AM_RANGE(0x6003, 0x6003) AM_WRITE(AY8910_control_port_2_w)
	AM_RANGE(0x7000, 0x7000) AM_WRITE(MWA8_NOP)  /* watchdog? */
ADDRESS_MAP_END


ADDRESS_MAP_START( demon_sound_ports, ADDRESS_SPACE_IO, 8 )
	ADDRESS_MAP_FLAGS( AMEF_ABITS(8) )
	AM_RANGE(0x00, 0x03) AM_WRITE(z80ctc_0_w)
	AM_RANGE(0x1c, 0x1f) AM_WRITE(z80ctc_0_w)
ADDRESS_MAP_END


static struct z80_irq_daisy_chain daisy_chain[] =
{
	{ z80ctc_reset, z80ctc_irq_state, z80ctc_irq_ack, z80ctc_irq_reti, 0 },
	{ 0,0,0,0,-1 }
};


MACHINE_DRIVER_START( demon_sound )

	/* basic machine hardware */
	MDRV_CPU_ADD(Z80, 3579545)
	/* audio CPU */
	MDRV_CPU_CONFIG(daisy_chain)
	MDRV_CPU_PROGRAM_MAP(demon_sound_map,0)
	MDRV_CPU_IO_MAP(demon_sound_ports,0)

	MDRV_MACHINE_RESET(demon_sound)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(AY8910, 3579545)
	MDRV_SOUND_CONFIG(demon_ay8910_interface_1)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.25)

	MDRV_SOUND_ADD(AY8910, 3579545)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.25)

	MDRV_SOUND_ADD(AY8910, 3579545)
	MDRV_SOUND_CONFIG(demon_ay8910_interface_3)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.25)
MACHINE_DRIVER_END



/*************************************
 *
 *  QB3
 *
 *************************************/

static WRITE8_HANDLER( qb3_sound_w )
{
	UINT16 rega = cpunum_get_reg(0, CCPU_A);
	demon_sound_w(0x00 | (~rega & 0x0f), 0x10);
}


static MACHINE_RESET( qb3_sound )
{
	machine_reset_demon_sound();
	memory_install_write8_handler(0, ADDRESS_SPACE_IO, 0x04, 0x04, 0, 0, qb3_sound_w);

	/* this patch prevents the sound ROM from eating itself when command $0A is sent */
	/* on a cube rotate */
	memory_region(REGION_CPU2)[0x11dc] = 0x09;
}


MACHINE_DRIVER_START( qb3_sound )
	MDRV_IMPORT_FROM(demon_sound)
	MDRV_MACHINE_RESET(qb3_sound)
MACHINE_DRIVER_END
