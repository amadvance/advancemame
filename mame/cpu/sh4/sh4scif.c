// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
/*
 * SH-4 SCIF (serial port with FIFO).
 *
 * Differences from Flycast:
 * Included in the SH-4 core, with the state in the CPU context. The
 * device connected to the port is a set of callbacks instead of a class.
 * The transfer and the break use MAME timers. The serial console is not
 * present.
 */

/* SCFSR2 bits */
#define SCIF_DR 0x0001
#define SCIF_RDF 0x0002
#define SCIF_PER 0x0004
#define SCIF_FER 0x0008
#define SCIF_BRK 0x0010
#define SCIF_TDFE 0x0020
#define SCIF_TEND 0x0040
#define SCIF_ER 0x0080

/* SCSCR2 bits */
#define SCIF_REIE 0x0008
#define SCIF_RE 0x0010
#define SCIF_TE 0x0020
#define SCIF_RIE 0x0040
#define SCIF_TIE 0x0080

/* SCFCR2 bits */
#define SCIF_RFRST 0x0002
#define SCIF_TFRST 0x0004

static void sh4_scif_interrupt(int exception, int state)
{
	if (state)
		sh4_exception_request(exception);
	else
		sh4_exception_unrequest(exception);
}

static void sh4_scif_update_interrupts(void)
{
	UINT32 sr = sh4.m[SCFSR2];
	UINT32 cr = sh4.m[SCSCR2];

	sh4_scif_interrupt(SH4_INTC_SCIFTXI, (sr & SCIF_TDFE) && (cr & SCIF_TIE));
	sh4_scif_interrupt(SH4_INTC_SCIFRXI, (sr & (SCIF_RDF | SCIF_DR)) && (cr & SCIF_RIE));
	sh4_scif_interrupt(SH4_INTC_SCIFBRI, (sr & SCIF_BRK) && (cr & (SCIF_RIE | SCIF_REIE)));
	sh4_scif_interrupt(SH4_INTC_SCIFERI, (sr & (SCIF_ER | SCIF_FER | SCIF_PER)) && (cr & (SCIF_RIE | SCIF_REIE)));
}

static void sh4_scif_set_status(UINT32 bit)
{
	sh4.scif_status_last_read &= ~bit;
	sh4.m[SCFSR2] |= bit;
}

static int sh4_scif_tdfe(void)
{
	return sh4.scif_tx_count <= (1 << (3 - ((sh4.m[SCFCR2] >> 4) & 3)));
}

static int sh4_scif_rdf(void)
{
	static const UINT8 levels[4] = { 1, 4, 8, 14 };
	return sh4.scif_rx_count >= levels[(sh4.m[SCFCR2] >> 6) & 3];
}

static double sh4_scif_frame_time(void)
{
	UINT32 smr = sh4.m[SCSMR2];
	/* 1 start bit, 7 or 8 data bits, optional parity bit, 1 or 2 stop bits */
	unsigned frame = 1 + 8 - ((smr >> 6) & 1) + ((smr >> 5) & 1) + 1 + ((smr >> 3) & 1);
	double bauds = (double)sh4.pm_clock / (32 * ((sh4.m[SCBRR2] & 0xff) + 1) * (1 << ((smr & 3) * 2)));
	return frame / bauds;
}

/**
 * Moves the next byte of the transmit FIFO to the device, returns 0 when the transmission is complete
 */
static int sh4_scif_tx_done(void)
{
	UINT8 data;

	if (!sh4.scif_transmitting || (sh4.m[SCFCR2] & SCIF_TFRST))
		return 0;

	if (sh4.scif_tx_count == 0) {
		sh4_scif_set_status(SCIF_TEND);
		sh4.scif_transmitting = 0;
		return 0;
	}

	data = sh4.scif_tx[0];
	memmove(sh4.scif_tx, sh4.scif_tx + 1, --sh4.scif_tx_count);
	if (sh4.scif_pipe)
		sh4.scif_pipe->write(data);
	if (sh4_scif_tdfe()) {
		sh4_scif_set_status(SCIF_TDFE);
		sh4_scif_update_interrupts();
	}
	return 1;
}

/**
 * Moves the next byte of the device to the receive FIFO
 */
static void sh4_scif_rx(void)
{
	if (!sh4.scif_pipe)
		return;

	if (sh4.scif_pipe->available() > 0) {
		UINT8 data = sh4.scif_pipe->read();
		if (!(sh4.m[SCSCR2] & SCIF_RE) || (sh4.m[SCFCR2] & SCIF_RFRST))
			return;
		if (sh4.scif_rx_count == 16) {
			/* overrun */
			sh4.m[SCLSR2] |= 1;
			sh4_scif_update_interrupts();
		} else {
			sh4.scif_rx[sh4.scif_rx_count++] = data;
			if (sh4_scif_rdf()) {
				sh4_scif_set_status(SCIF_RDF);
				sh4_scif_update_interrupts();
			}
		}
	} else if (sh4.scif_rx_count != 0) {
		sh4_scif_set_status(SCIF_DR);
		sh4_scif_update_interrupts();
	}
}

static void sh4_scif_schedule(void)
{
	sh4_adjust_timer(sh4.scif_timer, sh4_scif_frame_time(), 0);
}

static void sh4_scif_timer_callback(int param)
{
	int busy;

	if (param != 0) {
		/* break */
		if (sh4.scif_pipe && sh4.scif_pipe->send_break)
			sh4.scif_pipe->send_break();
		return;
	}

	busy = sh4_scif_tx_done();
	sh4_scif_rx();
	/* a connected device is polled at the frame rate, as the real line */
	if (busy || sh4.scif_pipe)
		sh4_scif_schedule();
}

static void sh4_scif_set_break(int on)
{
	if (on) {
		if (!sh4.scif_break)
			sh4_adjust_timer(sh4.scif_break_timer, sh4_scif_frame_time(), 1);
		sh4.scif_break = 1;
	} else {
		if (sh4.scif_break)
			sh4_adjust_timer(sh4.scif_break_timer, TIME_NEVER, 1);
		sh4.scif_break = 0;
	}
}

static void sh4_scif_w(UINT32 offset, UINT32 old, UINT32 data)
{
	switch (offset) {
	case SCSMR2 :
		sh4.m[SCSMR2] = data & 0x007b;
		sh4_scif_schedule();
		break;
	case SCBRR2 :
		sh4.m[SCBRR2] = data & 0xff;
		sh4_scif_schedule();
		break;
	case SCSCR2 :
		sh4.m[SCSCR2] = data & 0x00fa;
		if (!(data & SCIF_TE)) {
			sh4_scif_set_status(SCIF_TEND);
			/* TE must be cleared to send a break */
			sh4_scif_set_break((sh4.m[SCSPTR2] & 3) == 2);
		} else {
			sh4_scif_set_break(0);
		}
		sh4_scif_update_interrupts();
		break;
	case SCFTDR2 :
		data &= 0xff;
		if (sh4.m[SCFCR2] & SCIF_TFRST)
			break;
		if (sh4.m[SCSMR2] & 0x40)
			data &= 0x7f;
		if (sh4.scif_tx_count == 0 && !sh4.scif_transmitting && (sh4.m[SCSCR2] & SCIF_TE)) {
			if (sh4.scif_pipe)
				sh4.scif_pipe->write(data);
			sh4.scif_transmitting = 1;
			sh4_scif_schedule();
			/* the data moves at once to the shift register */
			sh4_scif_set_status(SCIF_TDFE);
			sh4_scif_update_interrupts();
		} else if (sh4.scif_tx_count < 16) {
			sh4.scif_tx[sh4.scif_tx_count++] = data;
		}
		break;
	case SCFSR2 :
		/* a flag is cleared by writing 0 after reading it as 1 */
		data = (data & 0xffff) | ~0x00f3 | ~sh4.scif_status_last_read;
		/* RDF and TDFE cannot be reset until the trigger level is reached */
		if (sh4_scif_rdf())
			data |= SCIF_RDF;
		if (sh4_scif_tdfe())
			data |= SCIF_TDFE;
		if (sh4.scif_rx_count != 0)
			data |= SCIF_DR;
		sh4.m[SCFSR2] = old & data;
		sh4.scif_status_last_read &= data;
		sh4_scif_update_interrupts();
		break;
	case SCFCR2 :
		if ((old & SCIF_TFRST) && !(data & SCIF_TFRST)) {
			sh4_scif_set_status(SCIF_TEND);
			sh4_scif_set_status(SCIF_TDFE);
			sh4_scif_update_interrupts();
		}
		sh4.m[SCFCR2] = data & 0x00ff;
		if (data & SCIF_TFRST) {
			sh4.scif_tx_count = 0;
			sh4.scif_transmitting = 0;
		}
		if (data & SCIF_RFRST)
			sh4.scif_rx_count = 0;
		break;
	case SCSPTR2 :
		sh4.m[SCSPTR2] = data & 0x00f3;
		if (data & 2)
			sh4_scif_set_break(!(data & 1) && !(sh4.m[SCSCR2] & SCIF_TE));
		else
			sh4_scif_set_break(0);
		break;
	case SCLSR2 :
		sh4.m[SCLSR2] = old & data & 1;
		break;
	}
}

static UINT32 sh4_scif_r(UINT32 offset)
{
	UINT8 data;

	switch (offset) {
	case SCFSR2 :
		sh4.scif_status_last_read = sh4.m[SCFSR2];
		return sh4.m[SCFSR2];
	case SCFDR2 :
		return sh4.scif_rx_count | (sh4.scif_tx_count << 8);
	case SCFRDR2 :
		if (sh4.scif_rx_count == 0)
			return 0;
		data = sh4.scif_rx[0];
		memmove(sh4.scif_rx, sh4.scif_rx + 1, --sh4.scif_rx_count);
		return data;
	case SCSPTR2 :
		/* CTS active low */
		return sh4.m[SCSPTR2] & ~0x10;
	}
	return sh4.m[offset];
}

static void sh4_scif_reset(void)
{
	sh4.m[SCSMR2] = 0;
	sh4.m[SCBRR2] = 0xff;
	sh4.m[SCSCR2] = 0;
	sh4.m[SCFSR2] = SCIF_TEND | SCIF_TDFE;
	sh4.m[SCFCR2] = 0;
	sh4.m[SCSPTR2] = 0;
	sh4.m[SCLSR2] = 0;
	sh4.scif_tx_count = sh4.scif_rx_count = 0;
	sh4.scif_transmitting = 0;
	sh4.scif_status_last_read = 0;
	sh4.scif_break = 0;
	sh4_adjust_timer(sh4.scif_break_timer, TIME_NEVER, 1);
	sh4_scif_schedule();
}

/**
 * The received data is polled by the transfer timer, no notification is needed
 */
void sh4_scif_set_pipe(int cpunum, const struct sh4_scif_pipe* pipe)
{
	cpuintrf_push_context(cpunum);
	sh4.scif_pipe = pipe;
	sh4_scif_schedule();
	cpuintrf_pop_context();
}

/**
 * A break from the device
 */
void sh4_scif_receive_break(int cpunum)
{
	cpuintrf_push_context(cpunum);
	sh4_scif_set_status(SCIF_BRK);
	sh4_scif_update_interrupts();
	cpuintrf_pop_context();
}

