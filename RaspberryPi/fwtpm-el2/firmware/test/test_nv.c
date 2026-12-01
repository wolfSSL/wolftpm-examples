/* test_nv.c
 *
 * Host test of the NV sealing in the Raspberry Pi EL2 monitor
 * (firmware/monitor/nv.c): export and load round trip through a device tree
 * initramfs range, and each way an image can be refused, including whether the
 * initramfs is trimmed in each case.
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

#include <wolfssl/wolfcrypt/settings.h>
#include <wolftpm/fwtpm/fwtpm_nv.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fdt.h"
#include "nv.h"

#define INITRD_LEN  4096
#define IMG_MAX     (FWTPM_NV_MAX_SIZE + 4096)

static int failures;
static int rangeOk = 1;
static uint8_t blob[4096] __attribute__((aligned(8)));
static uint8_t mem[INITRD_LEN + IMG_MAX] __attribute__((aligned(16)));
static uint8_t img[IMG_MAX];
static uint8_t img2[IMG_MAX];
static FWTPM_CTX tpmA, tpmB;

/* what nv.c uses from the rest of the monitor */
int el2_guest_range_ok(uint64_t ipa, uint64_t len)
{
    (void)ipa;
    (void)len;
    return rangeOk;
}

void el2_dcache_clean(const void *addr, uint64_t len, int inval)
{
    (void)addr;
    (void)len;
    (void)inval;
}

static void expect(const char *name, int ok)
{
    if (!ok) {
        printf("FAIL %s\n", name);
        failures++;
    }
}

static void compile(const char *dts)
{
    char path[] = "/tmp/test_nv_XXXXXX";
    char cmd[256];
    FILE *f;
    int fd = mkstemp(path);

    if (fd < 0 || write(fd, dts, strlen(dts)) != (ssize_t)strlen(dts))
        exit(2);
    close(fd);
    snprintf(cmd, sizeof(cmd), "dtc -q -I dts -O dtb %s", path);
    f = popen(cmd, "r");
    if (f == NULL || fread(blob, 1, sizeof(blob), f) == 0 || pclose(f) != 0)
        exit(2);
    unlink(path);
}

static void set64(const char *prop, uint64_t v)
{
    uint32_t len = 0;
    uint8_t *p = fdt_find_prop(blob, "chosen", prop, &len);
    int i;

    if (p == NULL || len != 8)
        exit(2);
    for (i = 0; i < 8; i++)
        p[i] = (uint8_t)(v >> (56 - 8 * i));
}

static uint64_t initrd_end(void)
{
    uint32_t len = 0;
    uint8_t *p = fdt_find_prop(blob, "chosen", "linux,initrd-end", &len);

    return ((uint64_t)fdt_be32(p) << 32) | fdt_be32(p + 4);
}

/* Put image (len bytes) after the initramfs and point /chosen at both. */
static void place(const uint8_t *image, uint32_t len)
{
    memset(mem, 'I', INITRD_LEN);
    memcpy(mem + INITRD_LEN, image, len);
    set64("linux,initrd-start", (uint64_t)(uintptr_t)mem);
    set64("linux,initrd-end", (uint64_t)(uintptr_t)mem + INITRD_LEN + len);
}

static int trimmed(void)
{
    return initrd_end() == (uint64_t)(uintptr_t)mem + INITRD_LEN;
}

/* Load image with byte off XORed with x (no change when off < 0). */
static int load_changed(uint32_t len, int off, uint8_t x, uint32_t *imageLen)
{
    memcpy(img2, img, len);
    if (off >= 0)
        img2[off] ^= x;
    place(img2, len);
    return rpi_nv_load(blob, imageLen);
}

int main(void)
{
    static const char withInitrd[] = "/dts-v1/;\n/ { chosen {"
        " linux,initrd-start = <0 0>; linux,initrd-end = <0 0>; }; };\n";
    uint8_t root[32], other[32], pattern[1000], back[1000], lin[8];
    FWTPM_NV_HAL hal;
    uint32_t sz = 0, need = 0, imageLen = 0, i;
    uint64_t seq = 0;
    int rc;

    memset(root, 0x11, sizeof(root));
    memset(other, 0x22, sizeof(other));
    for (i = 0; i < sizeof(pattern); i++)
        pattern[i] = (uint8_t)(i * 7);

    expect("set root", rpi_nv_set_root(root, NV_KEY_TEST) == 0);
    rpi_nv_hal(&hal);

    compile("/dts-v1/;\n/ { chosen { }; };\n");
    expect("no initramfs: fresh", rpi_nv_load(blob, &imageLen) == NV_FRESH &&
        imageLen == 0);

    expect("journal write", hal.write(NULL, 0, pattern, sizeof(pattern)) == 0 &&
        hal.write(NULL, 5000, pattern, 100) == 0);
    rc = rpi_nv_export(img, 64, &need, &seq);
    expect("small buffer: size needed", rc == NV_E_SIZE &&
        need == 80 + 5100 + 16);
    rc = rpi_nv_export(img, sizeof(img), &sz, &seq);
    expect("export", rc == 0 && sz == need && seq == rpiNvGeneration);
    memcpy(lin, img + NV_LINEAGE, sizeof(lin));

    compile(withInitrd);
    memset(back, 0, sizeof(back));
    (void)hal.write(NULL, 0, back, sizeof(back));
    rc = load_changed(sz, -1, 0, &imageLen);
    expect("load", rc == 0 && imageLen == sz && trimmed());
    expect("journal restored", hal.read(NULL, 0, back, sizeof(back)) == 0 &&
        memcmp(back, pattern, sizeof(pattern)) == 0);
    rc = rpi_nv_export(img2, sizeof(img2), &need, &seq);
    expect("lineage kept across a load", rc == 0 &&
        memcmp(img2 + NV_LINEAGE, lin, sizeof(lin)) == 0);

    expect("ciphertext changed", load_changed(sz, 80 + 10, 1, &imageLen) ==
        NV_E_AUTH && trimmed());
    expect("journal cleared after a refusal", hal.read(NULL, 0, back,
        sizeof(back)) == 0 && back[0] == 0xFF && back[999] == 0xFF);
    expect("sequence changed (AAD)", load_changed(sz, 24, 1, &imageLen) ==
        NV_E_AUTH && trimmed());
    expect("lineage changed (AAD)", load_changed(sz, NV_LINEAGE, 1,
        &imageLen) == NV_E_AUTH && trimmed());
    expect("nonce changed", load_changed(sz, NV_NONCE, 1, &imageLen) ==
        NV_E_AUTH);
    expect("nonce end changed", load_changed(sz, NV_NONCE + NV_NONCE_SIZE - 1,
        1, &imageLen) == NV_E_AUTH);
    expect("tag changed", load_changed(sz, NV_TAG, 1, &imageLen) == NV_E_AUTH);
    expect("tag end changed", load_changed(sz, NV_TAG + NV_TAG_SIZE - 1, 1,
        &imageLen) == NV_E_AUTH);
    expect("header magic changed: trimmed",
        load_changed(sz, 0, 1, &imageLen) == NV_E_FORMAT && trimmed());
    expect("version changed", load_changed(sz, 8, 1, &imageLen) ==
        NV_E_FORMAT && trimmed());
    expect("region size changed", load_changed(sz, 20, 1, &imageLen) ==
        NV_E_FORMAT && trimmed());
    expect("journal length changed", load_changed(sz, 16, 1, &imageLen) ==
        NV_E_FORMAT && trimmed());
    expect("key source changed", load_changed(sz, 12, 3, &imageLen) ==
        NV_E_KEY_SOURCE && trimmed());
    expect("tail magic changed: fresh, not trimmed",
        load_changed(sz, (int)sz - 1, 1, &imageLen) == NV_FRESH && !trimmed());
    memcpy(img2, img, sz);
    img2[sz - 16] = 0xff;
    img2[sz - 15] = 0xff;
    place(img2, sz);
    expect("tail length beyond the range: not trimmed",
        rpi_nv_load(blob, &imageLen) == NV_E_FORMAT && !trimmed());
    img2[sz - 16] = 8;
    img2[sz - 15] = 0;
    place(img2, sz);
    expect("tail length too short: not trimmed",
        rpi_nv_load(blob, &imageLen) == NV_E_FORMAT && !trimmed());
    rangeOk = 0;
    expect("range outside RAM: fresh", load_changed(sz, -1, 0, &imageLen) ==
        NV_FRESH && !trimmed());
    rangeOk = 1;

    expect("load again", load_changed(sz, -1, 0, &imageLen) == 0);
    expect("set device root", rpi_nv_set_root(root, NV_KEY_DEVICE) == 0);
    expect("test image, device key", load_changed(sz, -1, 0, &imageLen) ==
        NV_E_KEY_SOURCE && trimmed());
    expect("set other root", rpi_nv_set_root(other, NV_KEY_TEST) == 0);
    expect("other key", load_changed(sz, -1, 0, &imageLen) == NV_E_AUTH);

    compile("/dts-v1/;\n/ { chosen { }; };\n");
    expect("fresh 1", rpi_nv_load(blob, &imageLen) == NV_FRESH &&
        rpi_nv_export(img, sizeof(img), &sz, &seq) == 0);
    memcpy(lin, img + NV_LINEAGE, sizeof(lin));
    expect("fresh 2", rpi_nv_load(blob, &imageLen) == NV_FRESH &&
        rpi_nv_export(img, sizeof(img), &sz, &seq) == 0);
    expect("a fresh TPM gets a new lineage",
        memcmp(img + NV_LINEAGE, lin, sizeof(lin)) != 0);
    expect("empty journal exports header and tail only", sz == 80 + 16);

    /* seed check: a loaded image whose seeds the TPM did not keep gets a new
     * lineage */
    memset(tpmA.endorsementSeed, 0xA1, sizeof(tpmA.endorsementSeed));
    memset(tpmB.endorsementSeed, 0xB2, sizeof(tpmB.endorsementSeed));
    expect("set root again", rpi_nv_set_root(root, NV_KEY_TEST) == 0);
    expect("fresh, then bound", rpi_nv_load(blob, &imageLen) == NV_FRESH &&
        rpi_nv_bind_seeds(&tpmA) == 0);
    expect("export bound", rpi_nv_export(img, sizeof(img), &sz, &seq) == 0);
    memcpy(lin, img + NV_LINEAGE, sizeof(lin));
    compile(withInitrd);
    expect("same seeds: same lineage", load_changed(sz, -1, 0, &imageLen) ==
        0 && rpi_nv_bind_seeds(&tpmA) == 0 &&
        rpi_nv_export(img2, sizeof(img2), &need, &seq) == 0 &&
        memcmp(img2 + NV_LINEAGE, lin, sizeof(lin)) == 0);
    expect("new seeds: new lineage", load_changed(sz, -1, 0, &imageLen) ==
        0 && rpi_nv_bind_seeds(&tpmB) == 1 &&
        rpi_nv_export(img2, sizeof(img2), &need, &seq) == 0 &&
        memcmp(img2 + NV_LINEAGE, lin, sizeof(lin)) != 0);
    /* a seed change while running (TPM2_Clear) is the same TPM */
    expect("bound again", load_changed(sz, -1, 0, &imageLen) == 0 &&
        rpi_nv_bind_seeds(&tpmA) == 0);
    memset(tpmA.ownerSeed, 0xC3, sizeof(tpmA.ownerSeed));
    expect("export after Clear", rpi_nv_export(img, sizeof(img), &sz, &seq) ==
        0 && memcmp(img + NV_LINEAGE, lin, sizeof(lin)) == 0);
    compile(withInitrd);
    expect("Clear keeps the lineage", load_changed(sz, -1, 0, &imageLen) ==
        0 && rpi_nv_bind_seeds(&tpmA) == 0);
    expect("seed check is authenticated", load_changed(sz, NV_SEEDCHK, 1,
        &imageLen) == NV_E_AUTH);

    printf("%s: %d failure%s\n", failures ? "FAIL" : "PASS", failures,
        failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
