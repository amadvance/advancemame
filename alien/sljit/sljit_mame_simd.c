/***************************************************************************

    sljit_mame_simd.c

    SIMD arithmetic for the recompilers, missing in sljit. Included by
    sljit_mame.c after sljitLir.c, because it uses the internal emitters
    of sljit, whose files are not changed. See sljit_mame.h for the
    interface.

    x86-64 with SSE4.1, using the three operands forms if AVX is present,
    and ARM64. The other hosts return SLJIT_ERR_UNSUPPORTED.

***************************************************************************/

#if (defined SLJIT_CONFIG_X86_64 && SLJIT_CONFIG_X86_64)

int sljit_mame_has_simd(void)
{
	return sljit_has_cpu_feature(SLJIT_HAS_SIMD) && (cpu_feature_list & CPU_FEATURE_SSE41) != 0;
}

/* opcode and prefix of each operation */
static const sljit_uw simd_op2_table[] = {
	0x58 | EX86_SSE2, /* FADD */
	0x5c | EX86_SSE2, /* FSUB */
	0x59 | EX86_SSE2, /* FMUL */
	0x5e | EX86_SSE2, /* FDIV */
	0x5f | EX86_SSE2, /* FMAX */
	0x5d | EX86_SSE2, /* FMIN */
	0xc2 | EX86_SSE2, /* FCMPEQ, with an immediate */
	0xc2 | EX86_SSE2, /* FCMPGT, with an immediate */
	0xfe | EX86_PREF_66 | EX86_SSE2, /* ADD */
	0xfa | EX86_PREF_66 | EX86_SSE2, /* SUB */
	0xdb | EX86_PREF_66 | EX86_SSE2, /* AND */
	0xeb | EX86_PREF_66 | EX86_SSE2, /* OR */
	0xef | EX86_PREF_66 | EX86_SSE2, /* XOR */
	0xdf | EX86_PREF_66 | EX86_SSE2, /* ANDN */
	0x76 | EX86_PREF_66 | EX86_SSE2, /* CMPEQ */
	0x66 | EX86_PREF_66 | EX86_SSE2, /* CMPGT */
	0x39 | EX86_PREF_66 | EX86_SSE2 | VEX_OP_0F38, /* MIN */
	0x3d | EX86_PREF_66 | EX86_SSE2 | VEX_OP_0F38, /* MAX */
	0x3b | EX86_PREF_66 | EX86_SSE2 | VEX_OP_0F38 /* MINU */
};

static sljit_s32 simd_mov(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 src)
{
	return emit_groupf(compiler, MOVAPS_x_xm | EX86_SSE2, dst, src, 0);
}

static sljit_s32 simd_emit(struct sljit_compiler* compiler, sljit_uw op, sljit_s32 dst, sljit_s32 src, sljit_sw srcw)
{
	if (op & (VEX_OP_0F38 | VEX_OP_0F3A))
		return emit_groupf_ext(compiler, op, dst, src, srcw);
	return emit_groupf(compiler, op, dst, src, srcw);
}

sljit_s32 sljit_mame_emit_simd_op2(struct sljit_compiler* compiler, sljit_s32 op,
	sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_sw src2w)
{
	sljit_uw code = simd_op2_table[op];

	CHECK_ERROR();
	compiler->mode32 = 1;

	if (cpu_feature_list & CPU_FEATURE_AVX) {
		FAIL_IF(emit_vex_instruction(compiler, code | VEX_SSE2_OPV, dst, src1, src2, src2w));
	} else {
		if (dst != src1) {
			if (dst == src2) {
				FAIL_IF(simd_mov(compiler, TMP_FREG, src2));
				src2 = TMP_FREG;
			}
			FAIL_IF(simd_mov(compiler, dst, src1));
		}
		FAIL_IF(simd_emit(compiler, code, dst, src2, src2w));
	}

	if (op == SLJIT_MAME_SIMD_FCMPEQ)
		return emit_byte(compiler, 0);
	if (op == SLJIT_MAME_SIMD_FCMPGT)
		return emit_byte(compiler, 6); /* not less or equal */
	return SLJIT_SUCCESS;
}

sljit_s32 sljit_mame_emit_simd_op1(struct sljit_compiler* compiler, sljit_s32 op, sljit_s32 dst, sljit_s32 src)
{
	static const sljit_uw table[] = {
		0x51 | EX86_SSE2, /* FSQRT */
		0x5b | EX86_SSE2, /* FROM_S32 */
		0x5b | EX86_PREF_F3 | EX86_SSE2, /* TO_S32 */
		0x28 | EX86_SSE2 /* MOV */
	};

	CHECK_ERROR();
	compiler->mode32 = 1;

	return emit_groupf(compiler, table[op], dst, src, 0);
}

sljit_s32 sljit_mame_emit_simd_shift(struct sljit_compiler* compiler, sljit_s32 op, sljit_s32 dst, sljit_s32 src, sljit_s32 count)
{
	static const sljit_u8 group[] = { 6 << 3, 2 << 3, 4 << 3 };
	sljit_u8* inst;

	CHECK_ERROR();
	compiler->mode32 = 1;

	if (dst != src)
		FAIL_IF(simd_mov(compiler, dst, src));
	inst = emit_x86_instruction(compiler, 2 | EX86_PREF_66 | EX86_SSE2_OP2, 0, 0, dst, 0);
	FAIL_IF(!inst);
	inst[0] = GROUP_0F;
	inst[1] = 0x72;
	inst[2] |= group[op];

	return emit_byte(compiler, U8(count));
}

sljit_s32 sljit_mame_emit_simd_shuffle(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 src, sljit_s32 lanes)
{
	CHECK_ERROR();
	compiler->mode32 = 1;

	FAIL_IF(emit_groupf(compiler, 0x70 | EX86_PREF_66 | EX86_SSE2, dst, src, 0));

	return emit_byte(compiler, U8(lanes));
}

sljit_s32 sljit_mame_emit_simd_blend(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_s32 mask)
{
	sljit_s32 swap;

	CHECK_ERROR();
	compiler->mode32 = 1;

	if (cpu_feature_list & CPU_FEATURE_AVX) {
		FAIL_IF(emit_vex_instruction(compiler, 0x0c | EX86_PREF_66 | EX86_SSE2 | VEX_OP_0F3A | VEX_SSE2_OPV, dst, src1, src2, 0));
		return emit_byte(compiler, U8(mask));
	}

	if (dst == src2 && dst != src1) {
		swap = src1;
		src1 = src2;
		src2 = swap;
		mask ^= 15;
	}
	if (dst != src1)
		FAIL_IF(simd_mov(compiler, dst, src1));
	FAIL_IF(emit_groupf_ext(compiler, 0x0c | EX86_PREF_66 | EX86_SSE2 | VEX_OP_0F3A, dst, src2, 0));

	return emit_byte(compiler, U8(mask));
}

sljit_s32 sljit_mame_emit_simd_mem(struct sljit_compiler* compiler, sljit_s32 store, sljit_s32 vreg, sljit_s32 mem, sljit_sw memw)
{
	CHECK_ERROR();
	compiler->mode32 = 1;

	return emit_groupf(compiler, (store ? 0x29 : 0x28) | EX86_SSE2, vreg, mem, memw);
}

sljit_s32 sljit_mame_emit_simd_fmul_lane(struct sljit_compiler* compiler,
	sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_s32 lane, sljit_s32 tmp)
{
	FAIL_IF(sljit_mame_emit_simd_shuffle(compiler, tmp, src2, lane * 0x55));

	return sljit_mame_emit_simd_op2(compiler, SLJIT_MAME_SIMD_FMUL, dst, src1, tmp, 0);
}

#elif (defined SLJIT_CONFIG_ARM_64 && SLJIT_CONFIG_ARM_64)

int sljit_mame_has_simd(void)
{
	return 1;
}

static const sljit_ins simd_op2_table[] = {
	0x4e20d400, /* FADD */
	0x4ea0d400, /* FSUB */
	0x6e20dc00, /* FMUL */
	0x6e20fc00, /* FDIV */
	0x6ea0e400, /* FMAX, only the comparison */
	0x6ea0e400, /* FMIN, only the comparison */
	0x4e20e400, /* FCMPEQ */
	0x6ea0e400, /* FCMPGT */
	0x4ea08400, /* ADD */
	0x6ea08400, /* SUB */
	0x4e201c00, /* AND */
	0x4ea01c00, /* OR */
	0x6e201c00, /* XOR */
	0x4e601c00, /* ANDN, with the operands swapped */
	0x6ea08c00, /* CMPEQ */
	0x4ea03400, /* CMPGT */
	0x4ea06c00, /* MIN */
	0x4ea06400, /* MAX */
	0x6ea06c00 /* MINU */
};

sljit_s32 sljit_mame_emit_simd_mem(struct sljit_compiler* compiler, sljit_s32 store, sljit_s32 vreg, sljit_s32 mem, sljit_sw memw)
{
	CHECK_ERROR();

	/* the scaled offset */
	if (!(mem & OFFS_REG_MASK) && (mem & REG_MASK) && memw >= 0 && memw < 0x10000 && !(memw & 15))
		return push_inst(compiler, (store ? 0x3d800000 : 0x3dc00000) | ((sljit_ins)(memw >> 4) << 10) | RN(mem & REG_MASK) | VT(vreg));
	/* the register offset */
	if ((mem & OFFS_REG_MASK) && (memw & 3) == 0)
		return push_inst(compiler, (store ? 0x3ca06800 : 0x3ce06800) | RM(OFFS_REG(mem)) | RN(mem & REG_MASK) | VT(vreg));

	return sljit_emit_simd_mov(compiler, (store ? SLJIT_SIMD_STORE : SLJIT_SIMD_LOAD) | SLJIT_SIMD_REG_128 | SLJIT_SIMD_ELEM_32, vreg, mem, memw);
}

sljit_s32 sljit_mame_emit_simd_op1(struct sljit_compiler* compiler, sljit_s32 op, sljit_s32 dst, sljit_s32 src);

sljit_s32 sljit_mame_emit_simd_op2(struct sljit_compiler* compiler, sljit_s32 op,
	sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_sw src2w)
{
	CHECK_ERROR();

	if (src2 & SLJIT_MEM) {
		FAIL_IF(sljit_mame_emit_simd_mem(compiler, 0, TMP_FREG1, src2, src2w));
		src2 = TMP_FREG1;
	}
	if (op == SLJIT_MAME_SIMD_FMAX || op == SLJIT_MAME_SIMD_FMIN) {
		/* FMAX and FMIN of the CPU order the zeros by sign, then compare and select */
		sljit_s32 min = op == SLJIT_MAME_SIMD_FMIN;
		FAIL_IF(push_inst(compiler, simd_op2_table[op] | VD(TMP_FREG2) | VN(min ? src2 : src1) | VM(min ? src1 : src2)));
		FAIL_IF(push_inst(compiler, 0x6e601c00 | VD(TMP_FREG2) | VN(src1) | VM(src2)));
		return sljit_mame_emit_simd_op1(compiler, SLJIT_MAME_SIMD_MOV, dst, TMP_FREG2);
	}
	if (op == SLJIT_MAME_SIMD_ANDN)
		return push_inst(compiler, simd_op2_table[op] | VD(dst) | VN(src2) | VM(src1));

	return push_inst(compiler, simd_op2_table[op] | VD(dst) | VN(src1) | VM(src2));
}

sljit_s32 sljit_mame_emit_simd_op1(struct sljit_compiler* compiler, sljit_s32 op, sljit_s32 dst, sljit_s32 src)
{
	static const sljit_ins table[] = {
		0x6ea1f800, /* FSQRT */
		0x4e21d800, /* FROM_S32 */
		0x4ea1b800, /* TO_S32 */
		0x4ea01c00 /* MOV */
	};

	CHECK_ERROR();

	if (op == SLJIT_MAME_SIMD_MOV)
		return push_inst(compiler, table[op] | VD(dst) | VN(src) | VM(src));

	return push_inst(compiler, table[op] | VD(dst) | VN(src));
}

sljit_s32 sljit_mame_emit_simd_shift(struct sljit_compiler* compiler, sljit_s32 op, sljit_s32 dst, sljit_s32 src, sljit_s32 count)
{
	CHECK_ERROR();

	if (count == 0)
		return sljit_mame_emit_simd_op1(compiler, SLJIT_MAME_SIMD_MOV, dst, src);

	switch (op) {
	case SLJIT_MAME_SIMD_SHL :
		return push_inst(compiler, 0x4f005400 | ((sljit_ins)(32 + count) << 16) | VD(dst) | VN(src));
	case SLJIT_MAME_SIMD_SHR :
		return push_inst(compiler, 0x6f000400 | ((sljit_ins)(64 - count) << 16) | VD(dst) | VN(src));
	default :
		return push_inst(compiler, 0x4f000400 | ((sljit_ins)(64 - count) << 16) | VD(dst) | VN(src));
	}
}

/**
 * Copy a lane.
 */
static sljit_s32 simd_insert(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 dst_lane, sljit_s32 src, sljit_s32 src_lane)
{
	return push_inst(compiler, 0x6e000400 | ((sljit_ins)((dst_lane << 3) | 4) << 16) | ((sljit_ins)(src_lane << 2) << 11) | VD(dst) | VN(src));
}

sljit_s32 sljit_mame_emit_simd_shuffle(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 src, sljit_s32 lanes)
{
	sljit_s32 first = lanes & 3;
	sljit_s32 i, target;

	CHECK_ERROR();

	/* all equal */
	if (lanes == first * 0x55)
		return push_inst(compiler, 0x4e000400 | ((sljit_ins)((first << 3) | 4) << 16) | VD(dst) | VN(src));

	/* rotations */
	for (i = 1; i < 4; ++i) {
		if (((lanes >> (i * 2)) & 3) != ((first + i) & 3))
			break;
	}
	if (i == 4)
		return push_inst(compiler, 0x6e000000 | ((sljit_ins)(first * 4) << 11) | VD(dst) | VN(src) | VM(src));

	target = dst == src ? TMP_FREG1 : dst;
	for (i = 0; i < 4; ++i)
		FAIL_IF(simd_insert(compiler, target, i, src, (lanes >> (i * 2)) & 3));
	if (target != dst)
		return sljit_mame_emit_simd_op1(compiler, SLJIT_MAME_SIMD_MOV, dst, target);

	return SLJIT_SUCCESS;
}

sljit_s32 sljit_mame_emit_simd_blend(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_s32 mask)
{
	sljit_s32 other = src2;
	sljit_s32 i;

	CHECK_ERROR();

	if (dst == src2 && dst != src1) {
		other = src1;
		mask ^= 15;
	} else if (dst != src1) {
		FAIL_IF(sljit_mame_emit_simd_op1(compiler, SLJIT_MAME_SIMD_MOV, dst, src1));
	}
	for (i = 0; i < 4; ++i) {
		if ((mask >> i) & 1)
			FAIL_IF(simd_insert(compiler, dst, i, other, i));
	}

	return SLJIT_SUCCESS;
}

sljit_s32 sljit_mame_emit_simd_fmul_lane(struct sljit_compiler* compiler,
	sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_s32 lane, sljit_s32 tmp)
{
	CHECK_ERROR();

	return push_inst(compiler, 0x4f809000 | ((sljit_ins)(lane & 1) << 21) | ((sljit_ins)(lane >> 1) << 11) | VD(dst) | VN(src1) | VM(src2));
}

#else

int sljit_mame_has_simd(void)
{
	return 0;
}

sljit_s32 sljit_mame_emit_simd_op2(struct sljit_compiler* compiler, sljit_s32 op,
	sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_sw src2w)
{
	return SLJIT_ERR_UNSUPPORTED;
}

sljit_s32 sljit_mame_emit_simd_op1(struct sljit_compiler* compiler, sljit_s32 op, sljit_s32 dst, sljit_s32 src)
{
	return SLJIT_ERR_UNSUPPORTED;
}

sljit_s32 sljit_mame_emit_simd_shift(struct sljit_compiler* compiler, sljit_s32 op, sljit_s32 dst, sljit_s32 src, sljit_s32 count)
{
	return SLJIT_ERR_UNSUPPORTED;
}

sljit_s32 sljit_mame_emit_simd_shuffle(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 src, sljit_s32 lanes)
{
	return SLJIT_ERR_UNSUPPORTED;
}

sljit_s32 sljit_mame_emit_simd_blend(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_s32 mask)
{
	return SLJIT_ERR_UNSUPPORTED;
}

sljit_s32 sljit_mame_emit_simd_mem(struct sljit_compiler* compiler, sljit_s32 store, sljit_s32 vreg, sljit_s32 mem, sljit_sw memw)
{
	return SLJIT_ERR_UNSUPPORTED;
}

sljit_s32 sljit_mame_emit_simd_fmul_lane(struct sljit_compiler* compiler,
	sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_s32 lane, sljit_s32 tmp)
{
	return SLJIT_ERR_UNSUPPORTED;
}

#endif

