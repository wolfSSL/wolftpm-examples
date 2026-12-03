/* test_nv.c
 *
 * Host test of the Raspberry Pi NV glue (firmware/monitor/nv.c): finding the
 * sealed image behind the initramfs through the device tree, trimming it off
 * the initramfs, and which refusals trim it. The sealing itself is wolfTPM's
 * and has its own test there (tests/hvc/fwtpm_hvc_nv_tests.c).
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
#include <wolftpm/tpm2_types.h>
#include <wolftpm/fwtpm/fwtpm_hvc.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fdt.h"
#include "nv.h"

#define INITRD_LEN  4096
#define IMG_MAX     FWTPM_HVC_NV_EXPORT_MAX

static int failures;
static int rangeOk = 1;
static uint8_t blob[4096] __attribute__((aligned(8)));
static uint8_t mem[INITRD_LEN + IMG_MAX] __attribute__((aligned(16)));
static uint8_t img[IMG_MAX];
static uint8_t img2[IMG_MAX];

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

/* Place img with byte off XORed with x (no change when off < 0) and load. */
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
    static const uint8_t pattern[16] = "rpi nv glue test";
    uint8_t root[32];
    FWTPM_NV_HAL hal;
    word32 sz = 0;
    word64 gen = 0;
    uint32_t imageLen = 0;

    memset(root, 0x11, sizeof(root));
    expect("set root", FWTPM_HVC_NvSetRoot(root, NV_KEY_TEST,
        RPI_NV_DOMAIN) == 0);
    FWTPM_HVC_NvGetHAL(&hal);

    compile("/dts-v1/;\n/ { chosen { }; };\n");
    expect("no initramfs: fresh", rpi_nv_load(blob, &imageLen) ==
        FWTPM_HVC_NV_FRESH && imageLen == 0);
    expect("journal write", hal.write(NULL, 0, pattern, sizeof(pattern)) == 0);
    expect("export", FWTPM_HVC_NvExport(img, sizeof(img), &sz, &gen) == 0);

    compile(withInitrd);
    expect("load, trimmed", load_changed(sz, -1, 0, &imageLen) == 0 &&
        imageLen == sz && trimmed());
    expect("ciphertext changed: refused, trimmed", load_changed(sz,
        FWTPM_HVC_NV_HDR_SIZE + 1, 1, &imageLen) == FWTPM_HVC_NV_E_AUTH &&
        trimmed());
    expect("header magic changed: refused, trimmed", load_changed(sz, 0, 1,
        &imageLen) == FWTPM_HVC_NV_E_FORMAT && trimmed());
    expect("tail magic changed: fresh, not trimmed", load_changed(sz,
        (int)sz - 1, 1, &imageLen) == FWTPM_HVC_NV_FRESH && !trimmed() &&
        imageLen == 0);
    memcpy(img2, img, sz);
    img2[sz - 16] = 0xff;
    img2[sz - 15] = 0xff;
    place(img2, sz);
    expect("tail length beyond the initramfs: not trimmed",
        rpi_nv_load(blob, &imageLen) == FWTPM_HVC_NV_E_FORMAT && !trimmed());
    rangeOk = 0;
    expect("range outside RAM: fresh", load_changed(sz, -1, 0, &imageLen) ==
        FWTPM_HVC_NV_FRESH && !trimmed());
    rangeOk = 1;
    expect("load again", load_changed(sz, -1, 0, &imageLen) == 0 &&
        trimmed());

    printf("%s: %d failure%s\n", failures ? "FAIL" : "PASS", failures,
        failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
