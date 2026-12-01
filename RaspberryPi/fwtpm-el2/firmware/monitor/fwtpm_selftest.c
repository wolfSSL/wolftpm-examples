/* fwtpm_selftest.c
 *
 * Boot self-test for the fwTPM in the Raspberry Pi EL2 monitor. A wolfTPM
 * client in the same image drives the fwTPM through fwtpm_command(), timing
 * each step: startup, capabilities, random, then create / sign / verify with
 * RSA, ECC and ML-DSA, and an ML-KEM encapsulate / decapsulate round trip.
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

#include <wolftpm/tpm2.h>
#include <wolftpm/tpm2_wrap.h>

#include <stdio.h>
#include <string.h>

#include "fwtpm_selftest.h"
#include "timer.h"

#define SELFTEST_KEY_ATTRS (TPMA_OBJECT_fixedTPM | TPMA_OBJECT_fixedParent | \
    TPMA_OBJECT_sensitiveDataOrigin | TPMA_OBJECT_userWithAuth | \
    TPMA_OBJECT_noDA)

static WOLFTPM2_DEV stDev;
static WOLFTPM2_KEY stKey;
static TPMT_PUBLIC stTemplate;
static byte stSig[MAX_MLDSA_SIG_SIZE];
static byte stCt[MAX_MLKEM_CT_SIZE];
static uint64_t stStart;

static int SelfTestIoCb(TPM2_CTX* ctx, const BYTE* cmd, UINT32 cmdSz,
    BYTE* rsp, UINT32 rspMax, UINT32* rspSz, void* userCtx)
{
    unsigned int sz = 0;

    (void)ctx;
    (void)userCtx;
    if (fwtpm_command(cmd, cmdSz, rsp, rspMax, &sz) != 0)
        return TPM_RC_FAILURE;
    *rspSz = (UINT32)sz;
    return TPM_RC_SUCCESS;
}

static void StepBegin(void)
{
    stStart = rpi_micros();
}

static int StepEnd(const char* name, int rc)
{
    uint64_t us = rpi_micros() - stStart;

    printf("  %-26s %s %6lu.%03lu ms", name, (rc == 0) ? "OK  " : "FAIL",
        (unsigned long)(us / 1000), (unsigned long)(us % 1000));
    if (rc != 0)
        printf("  0x%x: %s", rc, wolfTPM2_GetRCString(rc));
    printf("\n");
    return rc;
}

static int SignVerifyHash(const char* name, TPMI_ALG_SIG_SCHEME sigAlg)
{
    int rc;
    int sigSz = (int)sizeof(stSig);
    byte digest[TPM_SHA256_DIGEST_SIZE];
    char label[32];

    XMEMSET(digest, 0x5a, sizeof(digest));
    snprintf(label, sizeof(label), "%s sign", name);
    StepBegin();
    rc = wolfTPM2_SignHashScheme(&stDev, &stKey, digest, (int)sizeof(digest),
        stSig, &sigSz, sigAlg, TPM_ALG_SHA256);
    if (StepEnd(label, rc) != 0)
        return rc;
    snprintf(label, sizeof(label), "%s verify", name);
    StepBegin();
    rc = wolfTPM2_VerifyHashScheme(&stDev, &stKey, stSig, sigSz, digest,
        (int)sizeof(digest), sigAlg, TPM_ALG_SHA256);
    return StepEnd(label, rc);
}

static int CreatePrimary(const char* name)
{
    int rc;
    char label[32];

    snprintf(label, sizeof(label), "%s create primary", name);
    XMEMSET(&stKey, 0, sizeof(stKey));
    StepBegin();
    /* NULL hierarchy: no owner auth needed, nothing kept across a reset */
    rc = wolfTPM2_CreatePrimaryKey(&stDev, &stKey, TPM_RH_NULL, &stTemplate,
        NULL, 0);
    return StepEnd(label, rc);
}

static int TestRsa(int keyBits)
{
    int rc;
    char name[16];

    snprintf(name, sizeof(name), "RSA-%d", keyBits);
    rc = wolfTPM2_GetKeyTemplate_RSA(&stTemplate,
        SELFTEST_KEY_ATTRS | TPMA_OBJECT_sign);
    if (rc == 0) {
        stTemplate.parameters.rsaDetail.keyBits = (TPMI_RSA_KEY_BITS)keyBits;
        rc = CreatePrimary(name);
    }
    if (rc == 0) {
        rc = SignVerifyHash(name, TPM_ALG_RSASSA);
        wolfTPM2_UnloadHandle(&stDev, &stKey.handle);
    }
    return rc;
}

static int TestEcc(void)
{
    int rc;

    rc = wolfTPM2_GetKeyTemplate_ECC(&stTemplate,
        SELFTEST_KEY_ATTRS | TPMA_OBJECT_sign, TPM_ECC_NIST_P256,
        TPM_ALG_ECDSA);
    if (rc == 0)
        rc = CreatePrimary("ECC P-256");
    if (rc == 0) {
        rc = SignVerifyHash("ECC P-256", TPM_ALG_ECDSA);
        wolfTPM2_UnloadHandle(&stDev, &stKey.handle);
    }
    return rc;
}

/* A sequence whose Complete failed still holds an object slot. */
static void FlushSequence(TPM_HANDLE seq)
{
    FlushContext_In in;

    if (seq == 0)
        return;
    XMEMSET(&in, 0, sizeof(in));
    in.flushHandle = seq;
    (void)TPM2_FlushContext(&in);
}

static int TestMldsa(void)
{
    static const byte msg[] = "wolfTPM fwTPM RPi EL2 self-test";
    int rc;
    int sigSz = (int)sizeof(stSig);
    TPM_HANDLE seq = 0;
    TPMT_TK_VERIFIED validation;

    rc = wolfTPM2_GetKeyTemplate_MLDSA(&stTemplate,
        SELFTEST_KEY_ATTRS | TPMA_OBJECT_sign, TPM_MLDSA_65, 0);
    if (rc == 0)
        rc = CreatePrimary("ML-DSA-65");
    if (rc != 0)
        return rc;

    StepBegin();
    rc = wolfTPM2_SignSequenceStart(&stDev, &stKey, NULL, 0, &seq);
    if (rc == 0) {
        rc = wolfTPM2_SignSequenceComplete(&stDev, seq, &stKey, msg,
            (int)sizeof(msg) - 1, stSig, &sigSz);
        if (rc != 0)
            FlushSequence(seq);
    }
    if (StepEnd("ML-DSA-65 sign", rc) == 0) {
        XMEMSET(&validation, 0, sizeof(validation));
        StepBegin();
        rc = wolfTPM2_VerifySequenceStart(&stDev, &stKey, NULL, 0, &seq);
        if (rc == 0) {
            rc = wolfTPM2_VerifySequenceUpdate(&stDev, seq, msg,
                (int)sizeof(msg) - 1);
            if (rc == 0)
                rc = wolfTPM2_VerifySequenceComplete(&stDev, seq, &stKey,
                    NULL, 0, stSig, sigSz, &validation);
            if (rc != 0)
                FlushSequence(seq);
        }
        if (rc == 0 && validation.tag != TPM_ST_MESSAGE_VERIFIED)
            rc = TPM_RC_FAILURE;
        StepEnd("ML-DSA-65 verify", rc);
    }
    wolfTPM2_UnloadHandle(&stDev, &stKey.handle);
    return rc;
}

static int TestMlkem(void)
{
    int rc;
    int ctSz = (int)sizeof(stCt);
    byte ss1[MAX_SHARED_SECRET_SIZE];
    byte ss2[MAX_SHARED_SECRET_SIZE];
    int ss1Sz = (int)sizeof(ss1);
    int ss2Sz = (int)sizeof(ss2);

    rc = wolfTPM2_GetKeyTemplate_MLKEM(&stTemplate,
        SELFTEST_KEY_ATTRS | TPMA_OBJECT_decrypt, TPM_MLKEM_768);
    if (rc == 0)
        rc = CreatePrimary("ML-KEM-768");
    if (rc != 0)
        return rc;

    StepBegin();
    rc = wolfTPM2_Encapsulate(&stDev, &stKey, stCt, &ctSz, ss1, &ss1Sz);
    if (StepEnd("ML-KEM-768 encapsulate", rc) == 0) {
        StepBegin();
        rc = wolfTPM2_Decapsulate(&stDev, &stKey, stCt, ctSz, ss2, &ss2Sz);
        if (rc == 0 && (ss1Sz != ss2Sz || XMEMCMP(ss1, ss2, (size_t)ss1Sz) != 0))
            rc = TPM_RC_FAILURE;
        StepEnd("ML-KEM-768 decapsulate", rc);
    }
    wc_ForceZero(ss1, sizeof(ss1));
    wc_ForceZero(ss2, sizeof(ss2));
    wolfTPM2_UnloadHandle(&stDev, &stKey.handle);
    return rc;
}

int fwtpm_selftest(void)
{
    int rc;
    int fails = 0;
    WOLFTPM2_CAPS caps;
    byte rnd[32];

    printf("fwtpm: self-test\n");
    StepBegin();
    rc = wolfTPM2_Init(&stDev, SelfTestIoCb, NULL);
    if (StepEnd("startup", rc) != 0)
        return rc;

    StepBegin();
    rc = wolfTPM2_GetCapabilities(&stDev, &caps);
    if (StepEnd("get capability", rc) == 0) {
        printf("    mfg %s vendor %s fw %u.%u\n", caps.mfgStr, caps.vendorStr,
            caps.fwVerMajor, caps.fwVerMinor);
    }
    fails += (rc != 0);

    StepBegin();
    rc = wolfTPM2_GetRandom(&stDev, rnd, (word32)sizeof(rnd));
    fails += (StepEnd("get random (32 bytes)", rc) != 0);

    fails += (TestEcc() != 0);
    fails += (TestRsa(2048) != 0);
#ifdef FWTPM_SELFTEST_RSA4096
    fails += (TestRsa(4096) != 0);
#endif
    fails += (TestMldsa() != 0);
    fails += (TestMlkem() != 0);

    {
        Shutdown_In sd;

        XMEMSET(&sd, 0, sizeof(sd));
        sd.shutdownType = TPM_SU_CLEAR;
        StepBegin();
        rc = TPM2_Shutdown(&sd);
        fails += (StepEnd("shutdown", rc) != 0);
    }
    wolfTPM2_Cleanup_ex(&stDev, 0);
    printf("fwtpm: self-test %s\n", (fails == 0) ? "PASSED" : "FAILED");
    return (fails == 0) ? 0 : -1;
}
