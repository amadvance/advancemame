// license:BSD-3-Clause
// copyright-holders:R. Belmont, David Haywood, Jesus Ramos, Andrea Mazzoleni
/*
 * Shared SLJIT emitters for integer SuperH instructions.
 */

/**
 * T from a condition of the flags just set
 */
static void jit_set_t(struct sljit_compiler* C, sljit_s32 cond)
{
	sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R1, 0, cond);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R2, 0, JSRREG, SLJIT_IMM, ~SR_T);
	sljit_emit_op2(C, SLJIT_OR32, JSRREG, SLJIT_R2, 0, SLJIT_R1, 0);
}

/**
 * Compare two operands, setting the flags of the condition
 */
static sljit_s32 jit_cmp(struct sljit_compiler* C, sljit_s32 cond, sljit_s32 a, sljit_sw aw, sljit_s32 b, sljit_sw bw)
{
	sljit_s32 setf = (cond == SLJIT_EQUAL) ? SLJIT_SET_Z : SLJIT_SET(cond & ~1);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, a, aw);
	sljit_emit_op2u(C, SLJIT_SUB32 | setf, SLJIT_R0, 0, b, bw);
	return cond;
}

/**
 * The compares and tests, which set only T: emit the compare and return the
 * condition of the flags true when T is set, or -1 for other instructions.
 * A conditional branch can jump on the flags without reading T from SR.
 */
static sljit_s32 jit_emit_compare(struct sljit_compiler* C, UINT16 op)
{
	int n = (op >> 8) & 15, m = (op >> 4) & 15;
	UINT32 i = op & 0xff;

	switch (op >> 12) {
	case 2 :
		if ((op & 15) != 8)
			return -1;
		/* TST */
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JR(n));
		sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, SLJIT_R0, 0, JR(m));
		return SLJIT_ZERO;
	case 3 :
		switch (op & 15) {
		case 0 : return jit_cmp(C, SLJIT_EQUAL, JR(n), JR(m));
		case 2 : return jit_cmp(C, SLJIT_GREATER_EQUAL, JR(n), JR(m));
		case 3 : return jit_cmp(C, SLJIT_SIG_GREATER_EQUAL, JR(n), JR(m));
		case 6 : return jit_cmp(C, SLJIT_GREATER, JR(n), JR(m));
		case 7 : return jit_cmp(C, SLJIT_SIG_GREATER, JR(n), JR(m));
		}
		return -1;
	case 4 :
		switch (op & 0x3f) {
		case 0x10 : /* DT */
			sljit_emit_op2(C, SLJIT_SUB32 | SLJIT_SET_Z, JR(n), JR(n), SLJIT_IMM, 1);
			return SLJIT_ZERO;
		case 0x11 : return jit_cmp(C, SLJIT_SIG_GREATER_EQUAL, JR(n), SLJIT_IMM, 0); /* CMP/PZ */
		case 0x15 : return jit_cmp(C, SLJIT_SIG_GREATER, JR(n), SLJIT_IMM, 0); /* CMP/PL */
		}
		return -1;
	case 8 :
		if (((op >> 8) & 15) != 8)
			return -1;
		return jit_cmp(C, SLJIT_EQUAL, JR(0), SLJIT_IMM, (sljit_s32)(INT8)i); /* CMP/EQ #imm,R0 */
	case 12 :
		if (((op >> 8) & 15) != 8)
			return -1;
		/* TST #imm,R0 */
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JR(0));
		sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_IMM, i);
		return SLJIT_ZERO;
	}
	return -1;
}

/**
 * T = low bit of R1 (0 or 1 already)
 */
static void jit_t_from_r1(struct sljit_compiler* C)
{
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R2, 0, JSRREG, SLJIT_IMM, ~SR_T);
	sljit_emit_op2(C, SLJIT_OR32, JSRREG, SLJIT_R2, 0, SLJIT_R1, 0);
}

/**
 * SHAD, SHLD
 */
static void jit_dyn_shift(struct sljit_compiler* C, int m, int n, int arith)
{
	struct sljit_jump* neg, * zero, * done1, * done2;

	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, JR(m));
	neg = sljit_emit_cmp(C, SLJIT_SIG_LESS | SLJIT_32, SLJIT_R1, 0, SLJIT_IMM, 0);
	/* left by Rm & 31 */
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 0x1f);
	sljit_emit_op2(C, SLJIT_SHL32, JR(n), JR(n), SLJIT_R1, 0);
	done1 = sljit_emit_jump(C, SLJIT_JUMP);
	sljit_set_label(neg, sljit_emit_label(C));
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R2, 0, SLJIT_R1, 0, SLJIT_IMM, 0x1f);
	zero = sljit_emit_cmp(C, SLJIT_EQUAL | SLJIT_32, SLJIT_R2, 0, SLJIT_IMM, 0);
	/* right by (~Rm & 31) + 1 */
	sljit_emit_op2(C, SLJIT_XOR32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, -1);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 0x1f);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 1);
	sljit_emit_op2(C, arith ? SLJIT_ASHR32 : SLJIT_LSHR32, JR(n), JR(n), SLJIT_R1, 0);
	done2 = sljit_emit_jump(C, SLJIT_JUMP);
	sljit_set_label(zero, sljit_emit_label(C));
	if (arith)
		sljit_emit_op2(C, SLJIT_ASHR32, JR(n), JR(n), SLJIT_IMM, 31);
	else
		sljit_emit_op1(C, SLJIT_MOV32, JR(n), SLJIT_IMM, 0);
	sljit_set_label(done1, sljit_emit_label(C));
	sljit_set_label(done2, sljit_emit_label(C));
}

/**
 * One step of non-restoring division. Q and M choose add or subtract.
 */
static void jit_div1(struct sljit_compiler* C, int m, int n)
{
	struct sljit_jump* add, * done;

	sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R2, 0, JR(n), SLJIT_IMM, 31);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, JSRREG, SLJIT_IMM, SR_T);
	sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, JR(n), SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, JSRREG, SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_XOR32, SLJIT_R1, 0, SLJIT_R1, 0, JSRREG);
	sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, SLJIT_R1, 0, SLJIT_IMM, SR_Q);
	add = sljit_emit_jump(C, SLJIT_NOT_ZERO);

	sljit_emit_op2(C, SLJIT_SUB32 | SLJIT_SET_CARRY, SLJIT_R0, 0, SLJIT_R0, 0, JR(m));
	sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_CARRY);
	done = sljit_emit_jump(C, SLJIT_JUMP);

	sljit_set_label(add, sljit_emit_label(C));
	sljit_emit_op2(C, SLJIT_ADD32 | SLJIT_SET_CARRY, SLJIT_R0, 0, SLJIT_R0, 0, JR(m));
	sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_CARRY);
	sljit_set_label(done, sljit_emit_label(C));
	sljit_emit_op1(C, SLJIT_MOV32, JR(n), SLJIT_R0, 0);

	/* New Q is the old dividend sign XOR carry XOR M. T is set when Q equals M. */
	sljit_emit_op2(C, SLJIT_XOR32, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_R1, 0);
	sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R2, 0, SLJIT_IMM, 8);
	sljit_emit_op2(C, SLJIT_XOR32, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, JSRREG, SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, SR_Q);
	sljit_emit_op2(C, SLJIT_XOR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_op2(C, SLJIT_OR32, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_R0, 0);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, JSRREG, SLJIT_IMM, ~(SR_Q | SR_T));
	sljit_emit_op2(C, SLJIT_OR32, JSRREG, SLJIT_R1, 0, SLJIT_R2, 0);
}

/**
 * Integer instructions shared by the SH-3 and SH-4 emitters
 */
static void jit_emit_alu(struct sljit_compiler* C, UINT16 op, UINT32 addr)
{
	int n = (op >> 8) & 15, m = (op >> 4) & 15;
	UINT32 i = op & 0xff;
	sljit_s32 cond = jit_emit_compare(C, op);

	if (cond >= 0) {
		jit_set_t(C, cond);
		return;
	}

	switch (op >> 12) {
	case 0 :
		switch (op & 0x3f) {
		case 0x02 : sljit_emit_op1(C, SLJIT_MOV32, JR(n), JSRREG); return; /* STC SR,Rn */
		case 0x07 : case 0x17 : case 0x27 : case 0x37 : /* MUL.L */
			sljit_emit_op2(C, SLJIT_MUL32, SLJIT_R0, 0, JR(n), JR(m));
			sljit_emit_op1(C, SLJIT_MOV32, JMACL, SLJIT_R0, 0);
			return;
		case 0x08 : sljit_emit_op2(C, SLJIT_AND32, JSRREG, JSRREG, SLJIT_IMM, ~SR_T); return;
		case 0x0a : sljit_emit_op1(C, SLJIT_MOV32, JR(n), JMACH); return;
		case 0x12 : sljit_emit_op1(C, SLJIT_MOV32, JR(n), JGBR); return;
		case 0x18 : sljit_emit_op2(C, SLJIT_OR32, JSRREG, JSRREG, SLJIT_IMM, SR_T); return;
		case 0x19 : sljit_emit_op2(C, SLJIT_AND32, JSRREG, JSRREG, SLJIT_IMM, ~(SR_M | SR_Q | SR_T)); return;
		case 0x1a : sljit_emit_op1(C, SLJIT_MOV32, JR(n), JMACL); return;
		case 0x22 : sljit_emit_op1(C, SLJIT_MOV32, JR(n), JVBR); return;
		case 0x28 :
			sljit_emit_op1(C, SLJIT_MOV32, JMACH, SLJIT_IMM, 0);
			sljit_emit_op1(C, SLJIT_MOV32, JMACL, SLJIT_IMM, 0);
			return;
		case 0x29 : sljit_emit_op2(C, SLJIT_AND32, JR(n), JSRREG, SLJIT_IMM, SR_T); return;
		case 0x2a : sljit_emit_op1(C, SLJIT_MOV32, JR(n), JPR); return;
		default : return; /* NOP and nothing */
		}

	case 2 :
		switch (op & 15) {
		case 9 : sljit_emit_op2(C, SLJIT_AND32, JR(n), JR(n), JR(m)); return;
		case 10 : sljit_emit_op2(C, SLJIT_XOR32, JR(n), JR(n), JR(m)); return;
		case 11 : sljit_emit_op2(C, SLJIT_OR32, JR(n), JR(n), JR(m)); return;
		case 13 : /* XTRCT */
			sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R0, 0, JR(n), SLJIT_IMM, 16);
			sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R1, 0, JR(m), SLJIT_IMM, 16);
			sljit_emit_op2(C, SLJIT_OR32, JR(n), SLJIT_R0, 0, SLJIT_R1, 0);
			return;
		case 14 : /* MULU.W */
			sljit_emit_op1(C, SLJIT_MOV32_U16, SLJIT_R0, 0, JR(n));
			sljit_emit_op1(C, SLJIT_MOV32_U16, SLJIT_R1, 0, JR(m));
			sljit_emit_op2(C, SLJIT_MUL32, JMACL, SLJIT_R0, 0, SLJIT_R1, 0);
			return;
		case 15 : /* MULS.W */
			sljit_emit_op1(C, SLJIT_MOV32_S16, SLJIT_R0, 0, JR(n));
			sljit_emit_op1(C, SLJIT_MOV32_S16, SLJIT_R1, 0, JR(m));
			sljit_emit_op2(C, SLJIT_MUL32, JMACL, SLJIT_R0, 0, SLJIT_R1, 0);
			return;
		case 7 : /* DIV0S: Q = sign of Rn, M = sign of Rm, T = Q ^ M */
			sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R0, 0, JR(n), SLJIT_IMM, 31);
			sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, JR(m), SLJIT_IMM, 31);
			sljit_emit_op2(C, SLJIT_XOR32, SLJIT_R2, 0, SLJIT_R0, 0, SLJIT_R1, 0);
			sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 8);
			sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 9);
			sljit_emit_op2(C, SLJIT_OR32, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_R0, 0);
			sljit_emit_op2(C, SLJIT_OR32, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_R1, 0);
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, JSRREG, SLJIT_IMM, ~(SR_M | SR_Q | SR_T));
			sljit_emit_op2(C, SLJIT_OR32, JSRREG, SLJIT_R1, 0, SLJIT_R2, 0);
			return;
		default : return; /* 3: nothing */
		}

	case 3 :
		switch (op & 15) {
		case 4 : jit_div1(C, m, n); return;
		case 8 : sljit_emit_op2(C, SLJIT_SUB32, JR(n), JR(n), JR(m)); return;
		case 10 : /* SUBC: Rn - Rm - T, T = the borrow of either subtraction */
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R2, 0, JSRREG, SLJIT_IMM, SR_T);
			sljit_emit_op2(C, SLJIT_SUB32 | SLJIT_SET_CARRY, SLJIT_R0, 0, JR(n), JR(m));
			sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_CARRY);
			sljit_emit_op2(C, SLJIT_SUB32 | SLJIT_SET_CARRY, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R2, 0);
			sljit_emit_op_flags(C, SLJIT_OR32, SLJIT_R1, 0, SLJIT_CARRY);
			sljit_emit_op1(C, SLJIT_MOV32, JR(n), SLJIT_R0, 0);
			jit_t_from_r1(C);
			return;
		case 12 : sljit_emit_op2(C, SLJIT_ADD32, JR(n), JR(n), JR(m)); return;
		case 14 : /* ADDC: Rn + Rm + T, T = the carry of either sum */
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R2, 0, JSRREG, SLJIT_IMM, SR_T);
			sljit_emit_op2(C, SLJIT_ADD32 | SLJIT_SET_CARRY, SLJIT_R0, 0, JR(n), JR(m));
			sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_CARRY);
			sljit_emit_op2(C, SLJIT_ADD32 | SLJIT_SET_CARRY, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R2, 0);
			sljit_emit_op_flags(C, SLJIT_OR32, SLJIT_R1, 0, SLJIT_CARRY);
			sljit_emit_op1(C, SLJIT_MOV32, JR(n), SLJIT_R0, 0);
			jit_t_from_r1(C);
			return;
		default : return; /* 1, 9: nothing */
		}

	case 4 :
		if ((op & 0x0f) == 0x0c) {
			jit_dyn_shift(C, m, n, 1); return;
		}
		if ((op & 0x0f) == 0x0d) {
			jit_dyn_shift(C, m, n, 0); return;
		}
		switch (op & 0x3f) {
		case 0x00 : case 0x20 : /* SHLL, SHAL */
			sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, JR(n), SLJIT_IMM, 31);
			jit_t_from_r1(C);
			sljit_emit_op2(C, SLJIT_SHL32, JR(n), JR(n), SLJIT_IMM, 1);
			return;
		case 0x01 : /* SHLR */
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, JR(n), SLJIT_IMM, 1);
			jit_t_from_r1(C);
			sljit_emit_op2(C, SLJIT_LSHR32, JR(n), JR(n), SLJIT_IMM, 1);
			return;
		case 0x21 : /* SHAR */
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, JR(n), SLJIT_IMM, 1);
			jit_t_from_r1(C);
			sljit_emit_op2(C, SLJIT_ASHR32, JR(n), JR(n), SLJIT_IMM, 1);
			return;
		case 0x04 : /* ROTL */
			sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, JR(n), SLJIT_IMM, 31);
			jit_t_from_r1(C);
			sljit_emit_op2(C, SLJIT_ROTL32, JR(n), JR(n), SLJIT_IMM, 1);
			return;
		case 0x05 : /* ROTR */
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, JR(n), SLJIT_IMM, 1);
			jit_t_from_r1(C);
			sljit_emit_op2(C, SLJIT_ROTR32, JR(n), JR(n), SLJIT_IMM, 1);
			return;
		case 0x24 : /* ROTCL */
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R0, 0, JSRREG, SLJIT_IMM, SR_T);
			sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, JR(n), SLJIT_IMM, 31);
			sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R2, 0, JR(n), SLJIT_IMM, 1);
			sljit_emit_op2(C, SLJIT_OR32, JR(n), SLJIT_R2, 0, SLJIT_R0, 0);
			jit_t_from_r1(C);
			return;
		case 0x25 : /* ROTCR */
			sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, JSRREG, SLJIT_IMM, 31);
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, JR(n), SLJIT_IMM, 1);
			sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R2, 0, JR(n), SLJIT_IMM, 1);
			sljit_emit_op2(C, SLJIT_OR32, JR(n), SLJIT_R2, 0, SLJIT_R0, 0);
			jit_t_from_r1(C);
			return;
		case 0x08 : sljit_emit_op2(C, SLJIT_SHL32, JR(n), JR(n), SLJIT_IMM, 2); return;
		case 0x09 : sljit_emit_op2(C, SLJIT_LSHR32, JR(n), JR(n), SLJIT_IMM, 2); return;
		case 0x18 : sljit_emit_op2(C, SLJIT_SHL32, JR(n), JR(n), SLJIT_IMM, 8); return;
		case 0x19 : sljit_emit_op2(C, SLJIT_LSHR32, JR(n), JR(n), SLJIT_IMM, 8); return;
		case 0x28 : sljit_emit_op2(C, SLJIT_SHL32, JR(n), JR(n), SLJIT_IMM, 16); return;
		case 0x29 : sljit_emit_op2(C, SLJIT_LSHR32, JR(n), JR(n), SLJIT_IMM, 16); return;
		case 0x0a : sljit_emit_op1(C, SLJIT_MOV32, JMACH, JR(n)); return; /* LDS Rn,MACH */
		case 0x1a : sljit_emit_op1(C, SLJIT_MOV32, JMACL, JR(n)); return;
		case 0x2a : sljit_emit_op1(C, SLJIT_MOV32, JPR, JR(n)); return;
		case 0x1e : sljit_emit_op1(C, SLJIT_MOV32, JGBR, JR(n)); return; /* LDC Rn,GBR */
		case 0x2e : sljit_emit_op1(C, SLJIT_MOV32, JVBR, JR(n)); return;
		default : return;
		}

	case 6 :
		switch (op & 15) {
		case 3 : sljit_emit_op1(C, SLJIT_MOV32, JR(n), JR(m)); return;
		case 7 :
			sljit_emit_op2(C, SLJIT_XOR32, JR(n), JR(m), SLJIT_IMM, -1);
			return;
		case 8 : /* SWAP.B */
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JR(m));
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, (sljit_s32)0xffff0000);
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R2, 0, SLJIT_R0, 0, SLJIT_IMM, 0xff);
			sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_IMM, 8);
			sljit_emit_op2(C, SLJIT_OR32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R2, 0);
			sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 8);
			sljit_emit_op2(C, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 0xff);
			sljit_emit_op2(C, SLJIT_OR32, JR(n), SLJIT_R0, 0, SLJIT_R1, 0);
			return;
		case 9 : sljit_emit_op2(C, SLJIT_ROTL32, JR(n), JR(m), SLJIT_IMM, 16); return; /* SWAP.W */
		case 11 : sljit_emit_op2(C, SLJIT_SUB32, JR(n), SLJIT_IMM, 0, JR(m)); return;
		/* a narrow move to memory stores only that width: through R0 */
		case 12 : sljit_emit_op1(C, SLJIT_MOV32_U8, SLJIT_R0, 0, JR(m)); sljit_emit_op1(C, SLJIT_MOV32, JR(n), SLJIT_R0, 0); return;
		case 13 : sljit_emit_op1(C, SLJIT_MOV32_U16, SLJIT_R0, 0, JR(m)); sljit_emit_op1(C, SLJIT_MOV32, JR(n), SLJIT_R0, 0); return;
		case 14 : sljit_emit_op1(C, SLJIT_MOV32_S8, SLJIT_R0, 0, JR(m)); sljit_emit_op1(C, SLJIT_MOV32, JR(n), SLJIT_R0, 0); return;
		case 15 : sljit_emit_op1(C, SLJIT_MOV32_S16, SLJIT_R0, 0, JR(m)); sljit_emit_op1(C, SLJIT_MOV32, JR(n), SLJIT_R0, 0); return;
		default : return;
		}

	case 7 : sljit_emit_op2(C, SLJIT_ADD32, JR(n), JR(n), SLJIT_IMM, (sljit_s32)(INT8)i); return;

	case 8 : return; /* CMP/EQ #imm,R0 is a compare, the others nothing */

	case 12 :
		switch ((op >> 8) & 15) {
		case 7 : /* MOVA */
			sljit_emit_op1(C, SLJIT_MOV32, JR(0), SLJIT_IMM, (sljit_s32)(((addr + 4) & ~3) + i * 4));
			return;
		case 9 : sljit_emit_op2(C, SLJIT_AND32, JR(0), JR(0), SLJIT_IMM, i); return;
		case 10 : sljit_emit_op2(C, SLJIT_XOR32, JR(0), JR(0), SLJIT_IMM, i); return;
		case 11 : sljit_emit_op2(C, SLJIT_OR32, JR(0), JR(0), SLJIT_IMM, i); return;
		default : return;
		}

	case 14 : sljit_emit_op1(C, SLJIT_MOV32, JR(n), SLJIT_IMM, (sljit_s32)(INT8)i); return;

	default : return; /* 15: no FPU */
	}
}

