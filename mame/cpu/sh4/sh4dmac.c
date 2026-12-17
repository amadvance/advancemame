// license:BSD-3-Clause
// copyright-holders:R. Belmont
/*
 * SHA3/4 DMA Controller
 */

/* Included by sh4.c. */

static const int dmasize[8] = { 8, 1, 2, 4, 32, 0, 0, 0 };

static void sh4_dmac_callback(int param)
{
	int channel = param;

	LOG(("SH4 '%s': DMA %d complete\n", "SH4", channel));
	sh4.dma_timer_active[channel] = 0;
	switch (channel) {
	case 0 :
		sh4.SH4_DMATCR0 = 0;
		sh4.SH4_CHCR0 |= CHCR_TE;
		if (sh4.SH4_CHCR0 & CHCR_IE)
			sh4_exception_request(SH4_INTC_DMTE0);
		break;
	case 1 :
		sh4.SH4_DMATCR1 = 0;
		sh4.SH4_CHCR1 |= CHCR_TE;
		if (sh4.SH4_CHCR1 & CHCR_IE)
			sh4_exception_request(SH4_INTC_DMTE1);
		break;
	case 2 :
		sh4.SH4_DMATCR2 = 0;
		sh4.SH4_CHCR2 |= CHCR_TE;
		if (sh4.SH4_CHCR2 & CHCR_IE)
			sh4_exception_request(SH4_INTC_DMTE2);
		break;
	case 3 :
		sh4.SH4_DMATCR3 = 0;
		sh4.SH4_CHCR3 |= CHCR_TE;
		if (sh4.SH4_CHCR3 & CHCR_IE)
			sh4_exception_request(SH4_INTC_DMTE3);
		break;
	}
}

static int sh4_dma_transfer(int channel, int timermode, UINT32 chcr, UINT32* sar, UINT32* dar, UINT32* dmatcr)
{
	int incs, incd, size;
	UINT32 src, dst, count;

	incd = (chcr & CHCR_DM) >> 14;
	incs = (chcr & CHCR_SM) >> 12;

	size = dmasize[(chcr & CHCR_TS) >> 4];
	if (incd == 3 || incs == 3) {
		logerror("SH4: DMA: bad increment values (%d, %d, %d, %04x)\n", incd, incs, size, chcr);
		return 0;
	}
	src = *sar;
	dst = *dar;
	count = *dmatcr;
	if (!count)
		count = 0x1000000;

	LOG(("SH4: DMA %d start %x, %x, %x, %04x, %d, %d, %d\n", channel, src, dst, count, chcr, incs, incd, size));

	if (timermode == 1) { /* timer actvated after a time based on the number of words to transfer */
		sh4.dma_timer_active[channel] = 1;
		sh4_adjust_timer(sh4.dma_timer[channel], TIME_IN_CYCLES(2 * count + 1, sh4.cpunum), channel);
	} else if (timermode == 2) { /* timer activated immediately */
		sh4.dma_timer_active[channel] = 1;
		sh4_adjust_timer(sh4.dma_timer[channel], TIME_NOW, channel);
	}

	src &= AM;
	dst &= AM;

	switch (size) {
	case 1 : /* 8 bit */
		for (; count > 0; count--) {
			if (incs == 2)
				src--;
			if (incd == 2)
				dst--;
			program_write_byte_64le(dst, program_read_byte_64le(src));
			if (incs == 1)
				src++;
			if (incd == 1)
				dst++;
		}
		break;
	case 2 : /* 16 bit */
		src &= ~1;
		dst &= ~1;
		for (; count > 0; count--) {
			if (incs == 2)
				src -= 2;
			if (incd == 2)
				dst -= 2;
			program_write_word_64le(dst, program_read_word_64le(src));
			if (incs == 1)
				src += 2;
			if (incd == 1)
				dst += 2;
		}
		break;
	case 8 : /* 64 bit */
		src &= ~7;
		dst &= ~7;
		for (; count > 0; count--) {
			if (incs == 2)
				src -= 8;
			if (incd == 2)
				dst -= 8;
			program_write_qword_64le(dst, program_read_qword_64le(src));
			if (incs == 1)
				src += 8;
			if (incd == 1)
				dst += 8;

		}
		break;
	case 4 : /* 32 bit */
		src &= ~3;
		dst &= ~3;
		for (; count > 0; count--) {
			if (incs == 2)
				src -= 4;
			if (incd == 2)
				dst -= 4;
			program_write_dword_64le(dst, program_read_dword_64le(src));
			if (incs == 1)
				src += 4;
			if (incd == 1)
				dst += 4;

		}
		break;
	case 32 :
		src &= ~31;
		dst &= ~31;
		for (; count > 0; count--) {
			if (incs == 2)
				src -= 32;
			if (incd == 2)
				dst -= 32;
			program_write_qword_64le(dst, program_read_qword_64le(src));
			program_write_qword_64le(dst + 8, program_read_qword_64le(src + 8));
			program_write_qword_64le(dst + 16, program_read_qword_64le(src + 16));
			program_write_qword_64le(dst + 24, program_read_qword_64le(src + 24));
			if (incs == 1)
				src += 32;
			if (incd == 1)
				dst += 32;
		}
		break;
	}
	*sar = (*sar & !AM) | src;
	*dar = (*dar & !AM) | dst;
	*dmatcr = count;
	return 1;
}

static int sh4_dma_transfer_device(int channel, UINT32 chcr, UINT32* sar, UINT32* dar, UINT32* dmatcr)
{
	int incs, incd, size, mod;
	UINT32 src, dst, count;

	incd = (chcr & CHCR_DM) >> 14;
	incs = (chcr & CHCR_SM) >> 12;

	size = dmasize[(chcr & CHCR_TS) >> 4];
	mod = ((chcr & CHCR_RS) >> 8);
	if (incd == 3 || incs == 3) {
		logerror("SH4: DMA: bad increment values (%d, %d, %d, %04x)\n", incd, incs, size, chcr);
		return 0;
	}
	src = *sar;
	dst = *dar;
	count = *dmatcr;
	if (!count)
		count = 0x1000000;

	LOG(("SH4: DMA %d start device<->memory %x, %x, %x, %04x, %d, %d, %d\n", channel, src, dst, count, chcr, incs, incd, size));

	sh4.dma_timer_active[channel] = 1;

	src &= AM;
	dst &= AM;

	/* remember parameters */
	sh4.dma_source[channel] = src;
	sh4.dma_destination[channel] = dst;
	sh4.dma_count[channel] = count;
	sh4.dma_wordsize[channel] = size;
	sh4.dma_source_increment[channel] = incs;
	sh4.dma_destination_increment[channel] = incd;
	sh4.dma_mode[channel] = mod;

	/* inform device its ready to transfer */
	io_write_dword_64le(SH4_IOPORT_DMA, channel | (mod << 16));
	return 1;
}

static void sh4_dmac_check(int channel)
{
	UINT32 dmatcr, chcr, sar, dar;

	switch (channel) {
	case 0 :
		sar = sh4.SH4_SAR0;
		dar = sh4.SH4_DAR0;
		chcr = sh4.SH4_CHCR0;
		dmatcr = sh4.SH4_DMATCR0;
		break;
	case 1 :
		sar = sh4.SH4_SAR1;
		dar = sh4.SH4_DAR1;
		chcr = sh4.SH4_CHCR1;
		dmatcr = sh4.SH4_DMATCR1;
		break;
	case 2 :
		sar = sh4.SH4_SAR2;
		dar = sh4.SH4_DAR2;
		chcr = sh4.SH4_CHCR2;
		dmatcr = sh4.SH4_DMATCR2;
		break;
	case 3 :
		sar = sh4.SH4_SAR3;
		dar = sh4.SH4_DAR3;
		chcr = sh4.SH4_CHCR3;
		dmatcr = sh4.SH4_DMATCR3;
		break;
	default :
		return;
	}
	if (chcr & sh4.SH4_DMAOR & DMAOR_DME) {
		if ((((chcr & CHCR_RS) >> 8) < 2) || (((chcr & CHCR_RS) >> 8) > 6))
			return;
		if (!sh4.dma_timer_active[channel] && !(chcr & CHCR_TE) && !(sh4.SH4_DMAOR & (DMAOR_AE | DMAOR_NMIF))) {
			if (((chcr & CHCR_RS) >> 8) > 3)
				sh4_dma_transfer(channel, 1, chcr, &sar, &dar, &dmatcr);
			else if ((sh4.SH4_DMAOR & DMAOR_DDT) == 0)
				sh4_dma_transfer_device(channel, chcr, &sar, &dar, &dmatcr); /* tell device we are ready to transfer */
		}
	} else {
		if (sh4.dma_timer_active[channel]) {
			logerror("SH4: DMA %d cancelled in-flight but all data transferred", channel);
			sh4_adjust_timer(sh4.dma_timer[channel], TIME_NEVER, channel);
			sh4.dma_timer_active[channel] = 0;
		}
	}
}

/**
 * Called by drivers to transfer data in a cpu<->device dma. 'device' must be a SH4 cpu
 */
static int sh4_do_dma_data(struct sh4_device_dma* s)
{
	UINT32 pos, len, siz;
	int channel = s->channel;
	void* data = s->buffer;

	if (!sh4.dma_timer_active[channel])
		return 0;

	if (sh4.dma_mode[channel] == 2) {
		/* device receives data */
		len = sh4.dma_count[channel];
		if (s->length < len)
			len = s->length;
		siz = sh4.dma_wordsize[channel];
		for (pos = 0; pos < len; pos++) {
			switch (siz) {
			case 8 :
				if (sh4.dma_source_increment[channel] == 2)
					sh4.dma_source[channel] -= 8;
				*(UINT64*)data = program_read_qword_64le(sh4.dma_source[channel] & ~7);
				if (sh4.dma_source_increment[channel] == 1)
					sh4.dma_source[channel] += 8;
				break;
			case 1 :
				if (sh4.dma_source_increment[channel] == 2)
					sh4.dma_source[channel]--;
				*(UINT8*)data = program_read_byte_64le(sh4.dma_source[channel]);
				if (sh4.dma_source_increment[channel] == 1)
					sh4.dma_source[channel]++;
				break;
			case 2 :
				if (sh4.dma_source_increment[channel] == 2)
					sh4.dma_source[channel] -= 2;
				*(UINT16*)data = program_read_word_64le(sh4.dma_source[channel] & ~1);
				if (sh4.dma_source_increment[channel] == 1)
					sh4.dma_source[channel] += 2;
				break;
			case 4 :
				if (sh4.dma_source_increment[channel] == 2)
					sh4.dma_source[channel] -= 4;
				*(UINT32*)data = program_read_dword_64le(sh4.dma_source[channel] & ~3);
				if (sh4.dma_source_increment[channel] == 1)
					sh4.dma_source[channel] += 4;
				break;
			case 32 :
				if (sh4.dma_source_increment[channel] == 2)
					sh4.dma_source[channel] -= 32;
				*(UINT64*)data = program_read_qword_64le(sh4.dma_source[channel] & ~31);
				*((UINT64*)data + 1) = program_read_qword_64le((sh4.dma_source[channel] & ~31) + 8);
				*((UINT64*)data + 2) = program_read_qword_64le((sh4.dma_source[channel] & ~31) + 16);
				*((UINT64*)data + 3) = program_read_qword_64le((sh4.dma_source[channel] & ~31) + 24);
				if (sh4.dma_source_increment[channel] == 1)
					sh4.dma_source[channel] += 32;
				break;
			}
			sh4.dma_count[channel]--;
		}
		if (sh4.dma_count[channel] == 0) { /* all data transferred ? */
			sh4_adjust_timer(sh4.dma_timer[channel], TIME_NOW, channel);
			return 2;
		}
		return 1;
	} else if (sh4.dma_mode[channel] == 3) {
		/* device sends data */
		len = sh4.dma_count[channel];
		if (s->length < len)
			len = s->length;
		siz = sh4.dma_wordsize[channel];
		for (pos = 0; pos < len; pos++) {
			switch (siz) {
			case 8 :
				if (sh4.dma_destination_increment[channel] == 2)
					sh4.dma_destination[channel] -= 8;
				program_write_qword_64le(sh4.dma_destination[channel] & ~7, *(UINT64*)data);
				if (sh4.dma_destination_increment[channel] == 1)
					sh4.dma_destination[channel] += 8;
				break;
			case 1 :
				if (sh4.dma_destination_increment[channel] == 2)
					sh4.dma_destination[channel]--;
				program_write_byte_64le(sh4.dma_destination[channel], *(UINT8*)data);
				if (sh4.dma_destination_increment[channel] == 1)
					sh4.dma_destination[channel]++;
				break;
			case 2 :
				if (sh4.dma_destination_increment[channel] == 2)
					sh4.dma_destination[channel] -= 2;
				program_write_word_64le(sh4.dma_destination[channel] & ~1, *(UINT16*)data);
				if (sh4.dma_destination_increment[channel] == 1)
					sh4.dma_destination[channel] += 2;
				break;
			case 4 :
				if (sh4.dma_destination_increment[channel] == 2)
					sh4.dma_destination[channel] -= 4;
				program_write_dword_64le(sh4.dma_destination[channel] & ~3, *(UINT32*)data);
				if (sh4.dma_destination_increment[channel] == 1)
					sh4.dma_destination[channel] += 4;
				break;
			case 32 :
				if (sh4.dma_destination_increment[channel] == 2)
					sh4.dma_destination[channel] -= 32;
				program_write_qword_64le(sh4.dma_destination[channel] & ~31, *(UINT64*)data);
				program_write_qword_64le((sh4.dma_destination[channel] & ~31) + 8, *((UINT64*)data + 1));
				program_write_qword_64le((sh4.dma_destination[channel] & ~31) + 16, *((UINT64*)data + 2));
				program_write_qword_64le((sh4.dma_destination[channel] & ~31) + 24, *((UINT64*)data + 3));
				if (sh4.dma_destination_increment[channel] == 1)
					sh4.dma_destination[channel] += 32;
				break;
			}
			sh4.dma_count[channel]--;
		}

		if (sh4.dma_count[channel] == 0) { /* all data transferred ? */
			sh4_adjust_timer(sh4.dma_timer[channel], TIME_NOW, channel);
			return 2;
		}
		return 1;
	} else
		return 0;
}

/**
 * Called by drivers to transfer data in a DDT dma.
 */
static void sh4_do_dma_ddt(struct sh4_ddt_dma* s)
{
	UINT32 chcr;
	UINT32* p32bits;
	UINT64* p32bytes;
	UINT32 pos, len, siz;

	if (sh4.dma_timer_active[s->channel])
		return;
	if (s->mode >= 0) {
		switch (s->channel) {
		case 0 :
			if (s->mode & 1)
				s->source = sh4.SH4_SAR0;
			if (s->mode & 2)
				sh4.SH4_SAR0 = s->source;
			if (s->mode & 4)
				s->destination = sh4.SH4_DAR0;
			if (s->mode & 8)
				sh4.SH4_DAR0 = s->destination;
			break;
		case 1 :
			if (s->mode & 1)
				s->source = sh4.SH4_SAR1;
			if (s->mode & 2)
				sh4.SH4_SAR1 = s->source;
			if (s->mode & 4)
				s->destination = sh4.SH4_DAR1;
			if (s->mode & 8)
				sh4.SH4_DAR1 = s->destination;
			break;
		case 2 :
			if (s->mode & 1)
				s->source = sh4.SH4_SAR2;
			if (s->mode & 2)
				sh4.SH4_SAR2 = s->source;
			if (s->mode & 4)
				s->destination = sh4.SH4_DAR2;
			if (s->mode & 8)
				sh4.SH4_DAR2 = s->destination;
			break;
		case 3 :
		default :
			if (s->mode & 1)
				s->source = sh4.SH4_SAR3;
			if (s->mode & 2)
				sh4.SH4_SAR3 = s->source;
			if (s->mode & 4)
				s->destination = sh4.SH4_DAR3;
			if (s->mode & 8)
				sh4.SH4_DAR3 = s->destination;
			break;
		}
		switch (s->channel) {
		case 0 :
			chcr = sh4.SH4_CHCR0;
			len = sh4.SH4_DMATCR0;
			break;
		case 1 :
			chcr = sh4.SH4_CHCR1;
			len = sh4.SH4_DMATCR1;
			break;
		case 2 :
			chcr = sh4.SH4_CHCR2;
			len = sh4.SH4_DMATCR2;
			break;
		case 3 :
		default :
			chcr = sh4.SH4_CHCR3;
			len = sh4.SH4_DMATCR3;
			break;
		}
		if ((s->direction) == 0) {
			chcr = (chcr & 0xffff3fff) | ((s->mode & 0x30) << 10);
		} else {
			chcr = (chcr & 0xffffcfff) | ((s->mode & 0x30) << 8);
		}

		/* siz = dmasize[(chcr & CHCR_TS) >> 4]; */
		siz = dmasize[(chcr >> 4) & 7];
		if (siz && (s->size))
			if ((len * siz) != (s->length * s->size))
				return;
		sh4_dma_transfer(s->channel, 0, chcr, &s->source, &s->destination, &len);
	} else {
		if (s->size == 4) {
			if ((s->direction) == 0) {
				len = s->length;
				p32bits = (UINT32*)(s->buffer);
				for (pos = 0; pos < len; pos++) {
					*p32bits = program_read_dword_64le(s->source);
					p32bits++;
					s->source = s->source + 4;
				}
			} else {
				len = s->length;
				p32bits = (UINT32*)(s->buffer);
				for (pos = 0; pos < len; pos++) {
					program_write_dword_64le(s->destination, *p32bits);
					p32bits++;
					s->destination = s->destination + 4;
				}
			}
		}
		if (s->size == 32) {
			if ((s->direction) == 0) {
				len = s->length * 4;
				p32bytes = (UINT64*)(s->buffer);
				for (pos = 0; pos < len; pos++) {
					*p32bytes = program_read_qword_64le(s->source);
					p32bytes++;
					s->destination = s->destination + 8;
				}
			} else {
				len = s->length * 4;
				p32bytes = (UINT64*)(s->buffer);
				for (pos = 0; pos < len; pos++) {
					program_write_qword_64le(s->destination, *p32bytes);
					p32bytes++;
					s->destination = s->destination + 8;
				}
			}
		}
	}
}

static void sh4_handle_sar0_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_SAR0);
}

static void sh4_handle_sar1_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_SAR1);
}

static void sh4_handle_sar2_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_SAR2);
}

static void sh4_handle_sar3_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_SAR3);
}

static void sh4_handle_dar0_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_DAR0);
}

static void sh4_handle_dar1_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_DAR1);
}

static void sh4_handle_dar2_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_DAR2);
}

static void sh4_handle_dar3_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_DAR3);
}

static void sh4_handle_dmatcr0_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_DMATCR0);
}

static void sh4_handle_dmatcr1_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_DMATCR1);
}

static void sh4_handle_dmatcr2_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_DMATCR2);
}

static void sh4_handle_dmatcr3_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_DMATCR3);
}

static void sh4_handle_chcr0_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_CHCR0);
	sh4_dmac_check(0);
}

static void sh4_handle_chcr1_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_CHCR1);
	sh4_dmac_check(1);
}

static void sh4_handle_chcr2_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_CHCR2);
	sh4_dmac_check(2);
}

static void sh4_handle_chcr3_addr_w(UINT32 data, UINT32 mem_mask)
{
	COMBINE_DATA(&sh4.SH4_CHCR3);
	sh4_dmac_check(3);
}

static void sh4_handle_dmaor_addr_w(UINT32 data, UINT32 mem_mask)
{
	UINT32 old = sh4.SH4_DMAOR;
	COMBINE_DATA(&sh4.SH4_DMAOR);

	if ((sh4.SH4_DMAOR & DMAOR_AE) && (~old & DMAOR_AE))
		sh4.SH4_DMAOR &= ~DMAOR_AE;
	if ((sh4.SH4_DMAOR & DMAOR_NMIF) && (~old & DMAOR_NMIF))
		sh4.SH4_DMAOR &= ~DMAOR_NMIF;
	sh4_dmac_check(0);
	sh4_dmac_check(1);
	sh4_dmac_check(2);
	sh4_dmac_check(3);
}

