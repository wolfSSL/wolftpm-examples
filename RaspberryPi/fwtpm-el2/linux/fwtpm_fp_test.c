/* fwtpm_fp_test.c
 *
 * Checks that a TPM command leaves the caller's FP/SIMD registers alone. The
 * fwTPM in the EL2 monitor uses those registers and the monitor saves and
 * restores them around each hypervisor call; Linux does not expect a system
 * call to change them. Loads a pattern into v0-v31, sends one command to
 * /dev/tpm0 with raw system calls, and compares the registers afterwards.
 *
 *   fwtpm_fp_test [command as hex] [loops]
 *
 * The default command is TPM2_GetRandom(32).
 *
 * Copyright (C) 2006-2026 wolfSSL Inc.
 *
 * This file is part of wolfTPM.
 *
 * wolfTPM is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * wolfTPM is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FP_REGS     32
#define FP_REG_SIZE 16
#define RSP_MAX     4096

/* long fp_tpm_call(int fd, const void* cmd, long cmdSz, void* rsp,
 *                  const void* in, void* out)
 * write(fd, cmd, cmdSz) then read(fd, rsp, RSP_MAX) with v0-v31 loaded from
 * in before and stored to out after. Returns the read() result. d8-d15 are
 * callee-saved, so they are put back for the C caller. */
long fp_tpm_call(int fd, const void* cmd, long cmdSz, void* rsp,
    const void* in, void* out);
__asm__(
"    .text\n"
"    .global fp_tpm_call\n"
"    .type fp_tpm_call, %function\n"
"fp_tpm_call:\n"
"    stp d8, d9, [sp, #-64]!\n"
"    stp d10, d11, [sp, #16]\n"
"    stp d12, d13, [sp, #32]\n"
"    stp d14, d15, [sp, #48]\n"
"    mov x10, x0\n"
"    mov x11, x3\n"
"    mov x12, x5\n"
"    mov x9, x4\n"
"    ldp q0, q1, [x9], #32\n    ldp q2, q3, [x9], #32\n"
"    ldp q4, q5, [x9], #32\n    ldp q6, q7, [x9], #32\n"
"    ldp q8, q9, [x9], #32\n    ldp q10, q11, [x9], #32\n"
"    ldp q12, q13, [x9], #32\n    ldp q14, q15, [x9], #32\n"
"    ldp q16, q17, [x9], #32\n    ldp q18, q19, [x9], #32\n"
"    ldp q20, q21, [x9], #32\n    ldp q22, q23, [x9], #32\n"
"    ldp q24, q25, [x9], #32\n    ldp q26, q27, [x9], #32\n"
"    ldp q28, q29, [x9], #32\n    ldp q30, q31, [x9], #32\n"
"    mov x8, #64\n"             /* write */
"    svc #0\n"
"    mov x0, x10\n"
"    mov x1, x11\n"
"    mov x2, #4096\n"            /* RSP_MAX */
"    mov x8, #63\n"             /* read */
"    svc #0\n"
"    stp q0, q1, [x12], #32\n    stp q2, q3, [x12], #32\n"
"    stp q4, q5, [x12], #32\n    stp q6, q7, [x12], #32\n"
"    stp q8, q9, [x12], #32\n    stp q10, q11, [x12], #32\n"
"    stp q12, q13, [x12], #32\n    stp q14, q15, [x12], #32\n"
"    stp q16, q17, [x12], #32\n    stp q18, q19, [x12], #32\n"
"    stp q20, q21, [x12], #32\n    stp q22, q23, [x12], #32\n"
"    stp q24, q25, [x12], #32\n    stp q26, q27, [x12], #32\n"
"    stp q28, q29, [x12], #32\n    stp q30, q31, [x12], #32\n"
"    ldp d10, d11, [sp, #16]\n"
"    ldp d12, d13, [sp, #32]\n"
"    ldp d14, d15, [sp, #48]\n"
"    ldp d8, d9, [sp], #64\n"
"    ret\n"
);

typedef char rsp_max_matches_asm[(RSP_MAX == 4096) ? 1 : -1];

static const uint8_t getRandom[] = {
    0x80, 0x01, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x01, 0x7b, 0x00, 0x20
};

static uint8_t fpIn[FP_REGS][FP_REG_SIZE] __attribute__((aligned(16)));
static uint8_t fpOut[FP_REGS][FP_REG_SIZE] __attribute__((aligned(16)));

int main(int argc, char** argv)
{
    uint8_t cmd[RSP_MAX];
    uint8_t rsp[RSP_MAX];
    long cmdSz = (long)sizeof(getRandom);
    long ret = 0;
    int loops = 1000;
    int fd, i, r, b;
    int bad = 0;
    unsigned int byte;

    memcpy(cmd, getRandom, sizeof(getRandom));
    if (argc > 1 && strlen(argv[1]) > 0) {
        cmdSz = (long)(strlen(argv[1]) / 2);
        if (cmdSz > (long)sizeof(cmd)) {
            return 2;
        }
        for (i = 0; i < cmdSz; i++) {
            if (sscanf(argv[1] + 2 * i, "%2x", &byte) != 1) {
                return 2;
            }
            cmd[i] = (uint8_t)byte;
        }
    }
    if (argc > 2) {
        loops = atoi(argv[2]);
    }
    if (loops < 1) {
        printf("loops must be at least 1\n");
        return 2;
    }

    for (i = 0; i < loops && bad == 0; i++) {
        fd = open("/dev/tpm0", O_RDWR);
        if (fd < 0) {
            perror("/dev/tpm0");
            return 2;
        }
        for (r = 0; r < FP_REGS; r++) {
            for (b = 0; b < FP_REG_SIZE; b++) {
                fpIn[r][b] = (uint8_t)(0xA5 ^ (r * 17) ^ (b * 3) ^ i);
            }
        }
        memset(fpOut, 0, sizeof(fpOut));
        ret = fp_tpm_call(fd, cmd, cmdSz, rsp, fpIn, fpOut);
        close(fd);
        if (ret < 10) {
            printf("command failed, read returned %ld\n", ret);
            return 2;
        }
        for (r = 0; r < FP_REGS; r++) {
            if (memcmp(fpIn[r], fpOut[r], FP_REG_SIZE) != 0) {
                printf("loop %d: v%d changed across the TPM command\n", i, r);
                bad++;
            }
        }
    }
    if (bad != 0) {
        printf("FAIL\n");
        return 1;
    }
    printf("PASS: v0-v31 unchanged across %d TPM commands (response %ld "
        "bytes, rc 0x%02x%02x%02x%02x)\n", loops, ret, rsp[6], rsp[7], rsp[8],
        rsp[9]);
    return 0;
}
