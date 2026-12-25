/***************************************************************************

    sljit_mame_simd_test.c

    Compares each operation of sljit_mame_simd.c with the same one written
    in C, with all the combinations of equal and different registers. It's
    not part of the emulator. To build and run it, in this directory:

    gcc -O1 -I. sljit_mame_simd_test.c sljit_mame.c -o /tmp/simd_test -lm && /tmp/simd_test

***************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sljit_mame.h"

union vector {
	unsigned u[4];
	int i[4];
	float f[4];
} __attribute__((aligned(16)));

static union vector data[4];
static union vector input[2];
static int failed, done;

static unsigned from_float(float f)
{
	unsigned u;
	memcpy(&u, &f, 4);
	return u;
}

static unsigned op2(int op, union vector a, union vector b, int n)
{
	switch (op) {
	case SLJIT_MAME_SIMD_FADD : return from_float(a.f[n] + b.f[n]);
	case SLJIT_MAME_SIMD_FSUB : return from_float(a.f[n] - b.f[n]);
	case SLJIT_MAME_SIMD_FMUL : return from_float(a.f[n] * b.f[n]);
	case SLJIT_MAME_SIMD_FDIV : return from_float(a.f[n] / b.f[n]);
	case SLJIT_MAME_SIMD_FMAX : return a.f[n] > b.f[n] ? a.u[n] : b.u[n];
	case SLJIT_MAME_SIMD_FMIN : return a.f[n] < b.f[n] ? a.u[n] : b.u[n];
	case SLJIT_MAME_SIMD_FCMPEQ : return a.f[n] == b.f[n] ? ~0U : 0;
	case SLJIT_MAME_SIMD_FCMPGT : return a.f[n] > b.f[n] ? ~0U : 0;
	case SLJIT_MAME_SIMD_ADD : return a.u[n] + b.u[n];
	case SLJIT_MAME_SIMD_SUB : return a.u[n] - b.u[n];
	case SLJIT_MAME_SIMD_AND : return a.u[n] & b.u[n];
	case SLJIT_MAME_SIMD_OR : return a.u[n] | b.u[n];
	case SLJIT_MAME_SIMD_XOR : return a.u[n] ^ b.u[n];
	case SLJIT_MAME_SIMD_ANDN : return ~a.u[n] & b.u[n];
	case SLJIT_MAME_SIMD_CMPEQ : return a.u[n] == b.u[n] ? ~0U : 0;
	case SLJIT_MAME_SIMD_CMPGT : return a.i[n] > b.i[n] ? ~0U : 0;
	case SLJIT_MAME_SIMD_MIN : return a.i[n] < b.i[n] ? a.u[n] : b.u[n];
	case SLJIT_MAME_SIMD_MAX : return a.i[n] > b.i[n] ? a.u[n] : b.u[n];
	default : return a.u[n] < b.u[n] ? a.u[n] : b.u[n];
	}
}

static unsigned op1(int op, union vector a, int n)
{
	switch (op) {
	case SLJIT_MAME_SIMD_FSQRT : return from_float(sqrtf(a.f[n]));
	case SLJIT_MAME_SIMD_FROM_S32 : return from_float((float)a.i[n]);
	case SLJIT_MAME_SIMD_TO_S32 : return (int)a.f[n];
	default : return a.u[n];
	}
}

static unsigned shift(int op, union vector a, int n, int count)
{
	switch (op) {
	case SLJIT_MAME_SIMD_SHL : return a.u[n] << count;
	case SLJIT_MAME_SIMD_SHR : return a.u[n] >> count;
	default : return a.i[n] >> count;
	}
}

static struct sljit_compiler* begin(int high)
{
	struct sljit_compiler* C = sljit_create_compiler(NULL);

	sljit_emit_enter(C, 0, SLJIT_ARGS0V(), 2 | SLJIT_ENTER_FLOAT(14) | SLJIT_ENTER_VECTOR(14), 1, 0);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_S0, 0, SLJIT_IMM, (sljit_sw)data);
	sljit_mame_emit_simd_mem(C, 0, SLJIT_VR(high), SLJIT_MEM1(SLJIT_S0), 0);
	sljit_mame_emit_simd_mem(C, 0, SLJIT_VR(high + 1), SLJIT_MEM1(SLJIT_S0), 16);

	return C;
}

/* the three registers are the result and the original operands */
static void end(struct sljit_compiler* C, int dst, const char* name, int op, union vector expected)
{
	void* code;
	int n;

	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, 32);
	sljit_mame_emit_simd_mem(C, 1, dst, SLJIT_MEM2(SLJIT_S0, SLJIT_R1), 0);
	sljit_emit_return_void(C);
	code = sljit_generate_code(C, 0, NULL);
	if (!code) {
		printf("%s %d: error %d\n", name, op, (int)sljit_get_compiler_error(C));
		exit(1);
	}
	sljit_free_compiler(C);
	data[0] = input[0];
	data[1] = input[1];
	((void (*)(void)) code)();
	sljit_free_code(code, NULL);

	++done;
	for (n = 0; n < 4; ++n) {
		if (data[2].u[n] != expected.u[n]) {
			printf("%s %d lane %d: %08x %08x -> %08x instead of %08x\n", name, op, n, input[0].u[n], input[1].u[n], data[2].u[n], expected.u[n]);
			++failed;
		}
	}
}

int main(void)
{
	int round, op, i, n, high;

	if (!sljit_mame_has_simd()) {
		printf("not supported\n");
		return 0;
	}

	for (round = 0; round < 12; ++round) {
		int is_float = round & 1;
		for (i = 0; i < 2; ++i)
			for (n = 0; n < 4; ++n) {
				if (is_float)
					input[i].f[n] = (rand() % 20001 - 10000) / 16.0f;
				else
					input[i].u[n] = (unsigned)rand() * 5;
			}
		input[1].u[round & 3] = input[0].u[round & 3];
		if (is_float) {
			/* zeros with a different sign */
			input[0].u[(round >> 1) & 3] = round & 4 ? 0x80000000 : 0;
			input[1].u[(round >> 1) & 3] = round & 4 ? 0 : 0x80000000;
		}

		/* low and high registers, because the encoding changes */
		for (high = 0; high < 12; high += 9) {
			int a = SLJIT_VR(high), b = SLJIT_VR(high + 1), c = SLJIT_VR(high + 2);
			union vector e;

			for (op = is_float ? 0 : SLJIT_MAME_SIMD_ADD; op <= (is_float ? SLJIT_MAME_SIMD_FCMPGT : SLJIT_MAME_SIMD_MINU); ++op) {
				for (i = 0; i < 5; ++i) {
					struct sljit_compiler* C = begin(high);
					int dst = i == 0 ? c : i == 1 ? a : i == 2 ? b : i == 3 ? c : a;
					if (i < 3)
						sljit_mame_emit_simd_op2(C, op, dst, a, b, 0);
					else
						sljit_mame_emit_simd_op2(C, op, dst, a, SLJIT_MEM1(SLJIT_S0), 16);
					for (n = 0; n < 4; ++n)
						e.u[n] = op2(op, input[0], input[1], n);
					end(C, dst, "op2", op, e);
				}
			}
			for (i = 0; is_float && i < 12; ++i) {
				struct sljit_compiler* C = begin(high);
				int dst = i < 4 ? c : i < 8 ? a : b;
				sljit_mame_emit_simd_fmul_lane(C, dst, a, b, i & 3, SLJIT_VR(high + 3 - (high != 0) * 9));
				for (n = 0; n < 4; ++n)
					e.u[n] = from_float(input[0].f[n] * input[1].f[i & 3]);
				end(C, dst, "lane", i, e);
			}
			for (op = 0; op <= SLJIT_MAME_SIMD_MOV; ++op) {
				if (is_float ? op == SLJIT_MAME_SIMD_FROM_S32 : op != SLJIT_MAME_SIMD_FROM_S32 && op != SLJIT_MAME_SIMD_MOV)
					continue;
				if (op == SLJIT_MAME_SIMD_FSQRT)
					for (n = 0; n < 4; ++n)
						input[0].f[n] = fabsf(input[0].f[n]);
				for (i = 0; i < 2; ++i) {
					struct sljit_compiler* C = begin(high);
					sljit_mame_emit_simd_op1(C, op, i ? a : c, a);
					for (n = 0; n < 4; ++n)
						e.u[n] = op1(op, input[0], n);
					end(C, i ? a : c, "op1", op, e);
				}
			}
			for (op = 0; op <= SLJIT_MAME_SIMD_SAR; ++op)
				for (i = 0; i < 64; ++i) {
					struct sljit_compiler* C = begin(high);
					sljit_mame_emit_simd_shift(C, op, i & 32 ? a : c, a, i & 31);
					for (n = 0; n < 4; ++n)
						e.u[n] = shift(op, input[0], n, i & 31);
					end(C, i & 32 ? a : c, "shift", op, e);
				}
			for (i = 0; i < 512; ++i) {
				struct sljit_compiler* C = begin(high);
				sljit_mame_emit_simd_shuffle(C, i & 256 ? a : c, a, i & 255);
				for (n = 0; n < 4; ++n)
					e.u[n] = input[0].u[(i >> (n * 2)) & 3];
				end(C, i & 256 ? a : c, "shuffle", i, e);
			}
			for (i = 0; i < 48; ++i) {
				struct sljit_compiler* C = begin(high);
				int dst = i < 16 ? c : i < 32 ? a : b;
				sljit_mame_emit_simd_blend(C, dst, a, b, i & 15);
				for (n = 0; n < 4; ++n)
					e.u[n] = (i >> n) & 1 ? input[1].u[n] : input[0].u[n];
				end(C, dst, "blend", i, e);
			}
		}
	}

	printf("%d tests, %d failed\n", done, failed);

	return failed != 0;
}

