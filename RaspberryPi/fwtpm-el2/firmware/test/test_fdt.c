/* test_fdt.c
 *
 * Host test of the monitor's device tree code (firmware/common/fdt.c), which
 * reads a blob the firmware supplies. Trees are compiled with dtc; malformed
 * ones are made by editing compiled blobs. Run with make check.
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

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fdt.h"
#include "ramrange.h"
#include "platform.h"

#define BLOB_MAX    65536
#define MON_BASE    0x200000ULL
#define MON_SIZE    0x400000ULL

static int failures;

static uint8_t blob[BLOB_MAX] __attribute__((aligned(8)));

static size_t compile(const char *dts)
{
    char path[] = "/tmp/test_fdt_XXXXXX";
    char cmd[256];
    FILE *f;
    size_t n;
    int fd = mkstemp(path);

    if (fd < 0 || write(fd, dts, strlen(dts)) != (ssize_t)strlen(dts)) {
        perror("dts");
        exit(2);
    }
    close(fd);
    snprintf(cmd, sizeof(cmd), "dtc -q -I dts -O dtb %s", path);
    f = popen(cmd, "r");
    if (f == NULL) {
        perror("dtc");
        exit(2);
    }
    memset(blob, 0, sizeof(blob));
    n = fread(blob, 1, sizeof(blob), f);
    if (pclose(f) != 0 || n == 0) {
        fprintf(stderr, "dtc failed on:\n%s\n", dts);
        exit(2);
    }
    unlink(path);
    return n;
}

static void expect(const char *name, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: got %d, want %d\n", name, got, want);
        failures++;
    }
}

static void check(const char *name, int ok)
{
    expect(name, ok != 0, 1);
}

static const char *rsvTree(const char *cells, const char *reg,
    const char *noMap)
{
    static char dts[1024];
    const char *atf = (strstr(cells, "<1>; #size-cells = <1>") != NULL) ?
        "0x0 0x80000" : "0x0 0x0 0x0 0x80000";

    snprintf(dts, sizeof(dts),
        "/dts-v1/;\n/ {\n #address-cells = <2>; #size-cells = <1>;\n"
        " chosen { linux,initrd-start = <0x2da10000>;"
        " linux,initrd-end = <0x00 0x2efff1e4>; };\n"
        " reserved-memory { %s ranges;\n"
        "  atf@0 { reg = <%s>; no-map; };\n"
        "  fwtpm@200000 { reg = <%s>; %s };\n };\n};\n",
        cells, atf, reg, noMap);
    return dts;
}

int main(void)
{
    const char *c22 = "#address-cells = <2>; #size-cells = <2>;";
    const char *c11 = "#address-cells = <1>; #size-cells = <1>;";
    uint8_t *p;
    uint32_t len = 0;
    size_t n;
    int i, j;

    compile(rsvTree(c22, "0x0 0x200000 0x0 0x400000", "no-map;"));
    expect("covered, 2+2 cells", fdt_reserved_covers(blob, MON_BASE,
        MON_SIZE), 0);
    expect("one byte longer", fdt_reserved_covers(blob, MON_BASE,
        MON_SIZE + 1), FDT_E_NOT_COVERED);
    expect("other reservation", fdt_reserved_covers(blob, 0, 0x80000), 0);

    compile(rsvTree(c22, "0x0 0x200000 0x0 0x400000", ""));
    expect("covered without no-map", fdt_reserved_covers(blob, MON_BASE,
        MON_SIZE), FDT_E_NOT_COVERED);

    compile(rsvTree(c22, "0x0 0x200000 0x0 0x3fffff", "no-map;"));
    expect("one byte short", fdt_reserved_covers(blob, MON_BASE, MON_SIZE),
        FDT_E_NOT_COVERED);

    compile(rsvTree(c11, "0x200000 0x400000", "no-map;"));
    expect("covered, 1+1 cells", fdt_reserved_covers(blob, MON_BASE,
        MON_SIZE), 0);

    compile(rsvTree(c11, "0x100000 0x200000 0x200000 0x400000", "no-map;"));
    expect("second reg entry", fdt_reserved_covers(blob, MON_BASE,
        MON_SIZE), 0);

    compile(rsvTree("#address-cells = <3>; #size-cells = <1>;",
        "0x0 0x0 0x200000 0x400000", "no-map;"));
    expect("3 address cells", fdt_reserved_covers(blob, MON_BASE, MON_SIZE),
        FDT_E_NOT_COVERED);

    compile("/dts-v1/;\n/ { chosen { }; memory { reg = <0 0x200000 0 "
        "0x400000>; no-map; }; };\n");
    expect("no reserved-memory", fdt_reserved_covers(blob, MON_BASE,
        MON_SIZE), FDT_E_NOT_COVERED);

    n = compile(rsvTree(c22, "0x0 0x200000 0x0 0x400000", "no-map;"));
    p = fdt_find_prop(blob, "chosen", "linux,initrd-end", &len);
    expect("initrd-end found", p != NULL && len == 8, 1);
    expect("initrd-end value", p != NULL && fdt_be32(p + 4) == 0x2efff1e4,
        1);
    p = fdt_find_prop(blob, "chosen", "linux,initrd-start", &len);
    expect("initrd-start 1 cell", p != NULL && len == 4, 1);
    expect("missing property", fdt_find_prop(blob, "chosen", "nothing",
        NULL) == NULL, 1);
    expect("no top-level match below the root", fdt_find_prop(blob,
        "fwtpm@200000", "reg", NULL) == NULL, 1);

    /* /memory: cells from the root, several entries, zero sizes, max */
    {
        struct fdt_range r[4];

        compile("/dts-v1/;\n/ { #address-cells = <2>; #size-cells = <1>;\n"
            " memory@0 { reg = <0 0 0x3fb00000 0 0x40000000 0xc0000000>; };"
            " };\n");
        check("memory 2+1 cells", fdt_memory_ranges(blob, r, 4) == 2 &&
            r[0].base == 0 && r[0].size == 0x3fb00000 &&
            r[1].base == 0x40000000 && r[1].size == 0xc0000000);
        compile("/dts-v1/;\n/ { #address-cells = <1>; #size-cells = <1>;\n"
            " memory { reg = <0x1000 0x2000 0x9000 0 0x10000 0x1000>; };"
            " memoryx { reg = <0 0x100>; }; };\n");
        check("memory 1+1, zero size skipped, memoryx ignored",
            fdt_memory_ranges(blob, r, 4) == 2 && r[1].base == 0x10000);
        compile("/dts-v1/;\n/ { #address-cells = <1>; #size-cells = <1>;\n"
            " memory@0 { reg = <0 1 2 1 4 1 6 1 8 1 10 1>; }; };\n");
        check("memory capped at max", fdt_memory_ranges(blob, r, 4) == 4);
        compile("/dts-v1/;\n/ { #address-cells = <2>; #size-cells = <3>;\n"
            " memory@0 { reg = <0 0 0 0 1>; }; };\n");
        check("memory with 3 size cells refused",
            fdt_memory_ranges(blob, r, 4) == 0);
        compile("/dts-v1/;\n/ { soc { memory@0 { reg = <0 0 0 1>; }; }; };\n");
        check("memory below the root ignored",
            fdt_memory_ranges(blob, r, 4) == 0);
    }

    /* lookup by path */
    compile("/dts-v1/;\n/ { axi { pcie@100000 { status = \"okay\"; };"
        " pcie@10 { status = \"disabled\"; };"
        " a { b { c { d { e { f { g { h { x = <1>; }; }; }; }; }; }; }; };"
        " }; };\n");
    p = fdt_find_prop_path(blob, "/axi/pcie@100000", "status", &len);
    check("path found", p != NULL && len == 5 && p[0] == 'o');
    p = fdt_find_prop_path(blob, "/axi/pcie@10", "status", &len);
    check("path prefix is a different node", p != NULL && p[0] == 'd');
    check("partial name does not match",
        fdt_find_prop_path(blob, "/axi/pcie@1000", "status", NULL) == NULL);
    check("missing node",
        fdt_find_prop_path(blob, "/axi/pcie@2", "status", NULL) == NULL);
    check("too deep",
        fdt_find_prop_path(blob, "/axi/a/b/c/d/e/f/g/h", "x", NULL) == NULL);
    check("parent path does not match the child",
        fdt_find_prop_path(blob, "/axi", "status", NULL) == NULL);

    /* payload range check */
    {
        static const struct fdt_range ram[2] = {
            { 0, 0x3fb00000 }, { 0x40000000, 0xc0000000 }
        };

        check("RAM ok", ram_range_ok(ram, 2, PAYLOAD_BASE, 0x1000));
        check("BL31 refused", !ram_range_ok(ram, 2, PLAT_FW_SIZE - 1, 2));
        check("between BL31 and the monitor ok",
            ram_range_ok(ram, 2, PLAT_FW_SIZE, MONITOR_BASE - PLAT_FW_SIZE));
        check("reaching into the monitor refused",
            !ram_range_ok(ram, 2, MONITOR_BASE - 0x1000, 0x1001));
        check("inside the monitor refused",
            !ram_range_ok(ram, 2, MONITOR_BASE + 0x1000, 0x1000));
        check("spanning the RAM hole refused",
            !ram_range_ok(ram, 2, 0x3faff000, 0x2000));
        check("in the hole refused", !ram_range_ok(ram, 2, 0x3fc00000, 1));
        check("ending at 4 GB ok", ram_range_ok(ram, 2, 0xfffff000, 0x1000));
        check("past 4 GB refused", !ram_range_ok(ram, 2, 0xfffff000, 0x1001));
        check("wrapping refused",
            !ram_range_ok(ram, 2, 0xfffffffffffff000ULL, 0x2000));
        check("no RAM ranges refused",
            !ram_range_ok(ram, 0, PAYLOAD_BASE, 0x1000));
    }

    n = compile(rsvTree(c22, "0x0 0x200000 0x0 0x400000", "no-map;"));
    blob[0] ^= 0xff;
    expect("bad magic", fdt_reserved_covers(blob, MON_BASE, MON_SIZE),
        FDT_E_BAD);
    blob[0] ^= 0xff;
    expect("unaligned blob", fdt_reserved_covers(blob + 1, MON_BASE,
        MON_SIZE), FDT_E_BAD);
    blob[7] = 0xff;     /* totalsize far past the 2 MB limit */
    blob[4] = 0x7f;
    expect("oversized header", fdt_reserved_covers(blob, MON_BASE,
        MON_SIZE), FDT_E_BAD);

    /* Truncations and random corruption: any result is fine as long as
     * the sanitizers stay quiet. */
    n = compile(rsvTree(c22, "0x0 0x200000 0x0 0x400000", "no-map;"));
    for (i = 0; i < (int)n; i++) {
        uint8_t save[BLOB_MAX];

        memcpy(save, blob, n);
        memset(blob + i, 0, n - (size_t)i);
        (void)fdt_reserved_covers(blob, MON_BASE, MON_SIZE);
        (void)fdt_find_prop(blob, "chosen", "linux,initrd-end", &len);
        (void)fdt_find_prop_path(blob, "/reserved-memory/fwtpm@200000",
            "reg", &len);
        {
            struct fdt_range r[4];

            (void)fdt_memory_ranges(blob, r, 4);
        }
        memcpy(blob, save, n);
    }
    srand(1);
    for (i = 0; i < 2000; i++) {
        uint8_t save[BLOB_MAX];

        memcpy(save, blob, n);
        for (j = 0; j < 8; j++)
            blob[rand() % (int)n] = (uint8_t)rand();
        (void)fdt_reserved_covers(blob, MON_BASE, MON_SIZE);
        (void)fdt_find_prop(blob, "chosen", "linux,initrd-end", &len);
        (void)fdt_find_prop_path(blob, "/reserved-memory/fwtpm@200000",
            "reg", &len);
        {
            struct fdt_range r[4];

            (void)fdt_memory_ranges(blob, r, 4);
        }
        memcpy(blob, save, n);
    }

    printf("%s: %d failure%s\n", failures ? "FAIL" : "PASS", failures,
        failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
