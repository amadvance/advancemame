// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Disassembler for the R5900 core.
 */

/*
 * Differences from MAME:
 *
 * MAME disassembles the instructions of the R5900 in the common MIPS III
 * disassembler. This one only handles the ones specific of the R5900.
 */

#include "cpuintrf.h"
#include "r5900.h"

unsigned dasmmips3(char* buffer, unsigned pc, UINT32 op);

static const char* const mmi0_name[32] = {
	"paddw", "psubw", "pcgtw", "pmaxw", "paddh", "psubh", "pcgth", "pmaxh",
	"paddb", "psubb", "pcgtb", 0, 0, 0, 0, 0,
	"paddsw", "psubsw", "pextlw", "ppacw", "paddsh", "psubsh", "pextlh", "ppach",
	"paddsb", "psubsb", "pextlb", "ppacb", 0, 0, "pext5", "ppac5"
};

static const char* const mmi1_name[32] = {
	0, "pabsw", "pceqw", "pminw", "padsbh", "pabsh", "pceqh", "pminh",
	0, 0, "pceqb", 0, 0, 0, 0, 0,
	"padduw", "psubuw", "pextuw", 0, "padduh", "psubuh", "pextuh", 0,
	"paddub", "psubub", "pextub", "qfsrv", 0, 0, 0, 0
};

static const char* const mmi2_name[32] = {
	"pmaddw", 0, "psllvw", "psrlvw", "pmsubw", 0, 0, 0,
	"pmfhi", "pmflo", "pinth", 0, "pmultw", "pdivw", "pcpyld", 0,
	"pmaddh", "phmadh", "pand", "pxor", "pmsubh", "phmsbh", 0, 0,
	0, 0, "pexeh", "prevh", "pmulth", "pdivbw", "pexew", "prot3w"
};

static const char* const mmi3_name[32] = {
	"pmadduw", 0, 0, "psravw", 0, 0, 0, 0,
	"pmthi", "pmtlo", "pinteh", 0, "pmultuw", "pdivuw", "pcpyud", 0,
	0, 0, "por", "pnor", 0, 0, 0, 0,
	0, 0, "pexch", "pcpyh", 0, 0, "pexcw", 0
};

static const char* const mmi_name[64] = {
	"madd", "maddu", 0, 0, "plzcw", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"mfhi1", "mthi1", "mflo1", "mtlo1", 0, 0, 0, 0, "mult1", "multu1", "div1", "divu1", 0, 0, 0, 0,
	"madd1", "maddu1", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"pmfhl", "pmthl", 0, 0, "psllh", 0, "psrlh", "psrah", 0, 0, 0, 0, "psllw", 0, "psrlw", "psraw"
};

static const char* const cop1_name[64] = {
	"add.s", "sub.s", "mul.s", "div.s", "sqrt.s", "abs.s", "mov.s", "neg.s",
	0, 0, 0, 0, 0, "trunc.w.s", 0, 0, 0, 0, 0, 0, 0, 0, "rsqrt.s", 0,
	"adda.s", "suba.s", "mula.s", 0, "madd.s", "msub.s", "madda.s", "msuba.s",
	0, 0, 0, 0, "cvt.w.s", 0, 0, 0, "max.s", "min.s", 0, 0, 0, 0, 0, 0,
	"c.f.s", 0, "c.eq.s", 0, "c.lt.s", 0, "c.le.s", 0, 0, 0, 0, 0, 0, 0, 0, 0
};

unsigned dasmr5900(char* buffer, unsigned pc, UINT32 op)
{
	int rs = (op >> 21) & 31;
	int rt = (op >> 16) & 31;
	int rd = (op >> 11) & 31;
	int sa = (op >> 6) & 31;
	int offset = (INT16)op;
	const char* name;

	switch (op >> 26) {
	case 0x00 :
		switch (op & 0x3f) {
		case 0x18 : sprintf(buffer, "mult   r%d,r%d,r%d", rd, rs, rt); return 4;
		case 0x19 : sprintf(buffer, "multu  r%d,r%d,r%d", rd, rs, rt); return 4;
		case 0x28 : sprintf(buffer, "mfsa   r%d", rd); return 4;
		case 0x29 : sprintf(buffer, "mtsa   r%d", rs); return 4;
		}
		break;
	case 0x01 :
		switch (rt) {
		case 0x18 : sprintf(buffer, "mtsab  r%d,%d", rs, op & 15); return 4;
		case 0x19 : sprintf(buffer, "mtsah  r%d,%d", rs, op & 7); return 4;
		}
		break;
	case 0x10 :
		if (op == 0x42000038) {
			sprintf(buffer, "ei");
			return 4;
		} else if (op == 0x42000039) {
			sprintf(buffer, "di");
			return 4;
		}
		break;
	case 0x11 :
		if (rs == 0x10 && cop1_name[op & 0x3f]) {
			sprintf(buffer, "%-9s f%d,f%d,f%d", cop1_name[op & 0x3f], sa, rd, rt);
			return 4;
		}
		break;
	case 0x12 :
		switch (rs) {
		case 0x01 : sprintf(buffer, "qmfc2  r%d,vf%d", rt, rd); return 4;
		case 0x02 : sprintf(buffer, "cfc2   r%d,vi%d", rt, rd); return 4;
		case 0x05 : sprintf(buffer, "qmtc2  r%d,vf%d", rt, rd); return 4;
		case 0x06 : sprintf(buffer, "ctc2   r%d,vi%d", rt, rd); return 4;
		case 0x08 : break;
		default : sprintf(buffer, "cop2   %07x", op & 0x1ffffff); return 4;
		}
		break;
	case 0x1c :
		switch (op & 0x3f) {
		case 0x08 : name = mmi0_name[sa]; break;
		case 0x28 : name = mmi1_name[sa]; break;
		case 0x09 : name = mmi2_name[sa]; break;
		case 0x29 : name = mmi3_name[sa]; break;
		case 0x34 :
		case 0x36 :
		case 0x37 :
		case 0x3c :
		case 0x3e :
		case 0x3f :
			sprintf(buffer, "%-6s r%d,r%d,%d", mmi_name[op & 0x3f], rd, rt, sa);
			return 4;
		case 0x30 :
			sprintf(buffer, "pmfhl.%d r%d", sa, rd);
			return 4;
		default : name = mmi_name[op & 0x3f]; break;
		}
		sprintf(buffer, "%-6s r%d,r%d,r%d", name ? name : "mmi?", rd, rs, rt);
		return 4;
	case 0x1e : sprintf(buffer, "lq     r%d,%d(r%d)", rt, offset, rs); return 4;
	case 0x1f : sprintf(buffer, "sq     r%d,%d(r%d)", rt, offset, rs); return 4;
	case 0x36 : sprintf(buffer, "lqc2   vf%d,%d(r%d)", rt, offset, rs); return 4;
	case 0x3e : sprintf(buffer, "sqc2   vf%d,%d(r%d)", rt, offset, rs); return 4;
	}

	return dasmmips3(buffer, pc, op);
}

