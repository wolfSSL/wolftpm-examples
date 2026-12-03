/* fdt.c
 *
 * Minimal walk of the flattened device tree the firmware hands to the
 * monitor: checks that the payload has been told to stay out of the
 * monitor's memory, and finds properties of top-level nodes such as /chosen.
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

#include <stddef.h>
#include <stdint.h>

#include "fdt.h"

#define FDT_MAGIC       0xd00dfeedU
#define FDT_BEGIN_NODE  1U
#define FDT_END_NODE    2U
#define FDT_PROP        3U
#define FDT_NOP         4U
#define FDT_END         9U
#define FDT_MAX_SIZE    0x200000U

struct fdt_header {
    uint32_t magic;
    uint32_t totalsize;
    uint32_t off_dt_struct;
    uint32_t off_dt_strings;
    uint32_t off_mem_rsvmap;
    uint32_t version;
    uint32_t last_comp_version;
    uint32_t boot_cpuid_phys;
    uint32_t size_dt_strings;
    uint32_t size_dt_struct;
};

/* Called for each node start (prop NULL; node is the name of the node at
 * depth 1, otherwise of its top-level ancestor), node end (node and prop
 * NULL) and property (node is the top-level ancestor, "" at the root).
 * A non-zero return stops the walk. */
typedef int (*fdt_cb)(void *arg, int depth, const char *node,
    const char *prop, uint8_t *val, uint32_t len);

struct fdt_rsv_ctx {
    uint64_t base;
    uint64_t end;
    uint32_t addrCells;
    uint32_t sizeCells;
    int inRsv;
    int regCovers;
    int noMap;
    int covered;
};

struct fdt_mem_ctx {
    struct fdt_range *r;
    int max;
    int n;
    uint32_t addrCells;
    uint32_t sizeCells;
    int inMem;
};

#define FDT_PATH_DEPTH  8

struct fdt_path_ctx {
    const char *path;
    const char *prop;
    const char *names[FDT_PATH_DEPTH];
    uint8_t *val;
    uint32_t len;
};

struct fdt_prop_ctx {
    const char *node;
    const char *prop;
    uint8_t *val;
    uint32_t len;
};

uint32_t fdt_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint64_t be_cells(const uint8_t *p, uint32_t cells)
{
    uint64_t v = 0;

    while (cells-- > 0) {
        v = (v << 32) | fdt_be32(p);
        p += 4;
    }
    return v;
}

static int str_eq(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* Length of the string at s, or -1 when it is not terminated before end. */
static int str_len(const uint8_t *s, const uint8_t *end)
{
    int n = 0;

    while (s + n < end) {
        if (s[n] == '\0')
            return n;
        n++;
    }
    return -1;
}

static int fdt_walk(void *fdt, fdt_cb cb, void *arg)
{
    uint8_t *blob = (uint8_t *)fdt;
    uint8_t *p, *end, *strs, *strsEnd;
    const char *top = "";
    uint32_t total, offStruct, sizeStruct, offStrs, sizeStrs;
    uint32_t tok, len, nameOff;
    int depth = -1;
    int n;

    if (blob == NULL || ((uintptr_t)blob & 3) != 0 ||
            fdt_be32(blob) != FDT_MAGIC)
        return FDT_E_BAD;
    total = fdt_be32(blob + offsetof(struct fdt_header, totalsize));
    offStruct = fdt_be32(blob + offsetof(struct fdt_header, off_dt_struct));
    sizeStruct = fdt_be32(blob + offsetof(struct fdt_header, size_dt_struct));
    offStrs = fdt_be32(blob + offsetof(struct fdt_header, off_dt_strings));
    sizeStrs = fdt_be32(blob + offsetof(struct fdt_header, size_dt_strings));
    if (total > FDT_MAX_SIZE || offStruct > total ||
            sizeStruct > total - offStruct || offStrs > total ||
            sizeStrs > total - offStrs || (offStruct & 3) != 0)
        return FDT_E_BAD;

    p = blob + offStruct;
    end = p + sizeStruct;
    strs = blob + offStrs;
    strsEnd = strs + sizeStrs;
    while (end - p >= 4) {
        tok = fdt_be32(p);
        p += 4;
        if (tok == FDT_BEGIN_NODE) {
            n = str_len(p, end);
            if (n < 0)
                return FDT_E_BAD;
            depth++;
            if (depth == 1)
                top = (const char *)p;
            if (cb(arg, depth, top, NULL, p, (uint32_t)n) != 0)
                return 0;
            p += ((uint32_t)n + 4) & ~3U;
        }
        else if (tok == FDT_END_NODE) {
            if (depth < 0)
                return FDT_E_BAD;
            if (cb(arg, depth, NULL, NULL, NULL, 0) != 0)
                return 0;
            if (depth == 1)
                top = "";
            depth--;
        }
        else if (tok == FDT_PROP) {
            if (end - p < 8)
                return FDT_E_BAD;
            len = fdt_be32(p);
            nameOff = fdt_be32(p + 4);
            p += 8;
            if (len > (uint32_t)(end - p) || nameOff >= sizeStrs ||
                    str_len(strs + nameOff, strsEnd) < 0)
                return FDT_E_BAD;
            if (cb(arg, depth, top, (const char *)strs + nameOff, p,
                    len) != 0)
                return 0;
            p += (len + 3) & ~3U;
        }
        else if (tok == FDT_END) {
            return 0;
        }
        else if (tok != FDT_NOP) {
            return FDT_E_BAD;
        }
    }
    return 0;
}

static int rsv_cb(void *arg, int depth, const char *node, const char *prop,
    uint8_t *val, uint32_t len)
{
    struct fdt_rsv_ctx *c = (struct fdt_rsv_ctx *)arg;
    uint32_t entry;

    if (node == NULL) {
        /* a reservation counts only when it also has no-map */
        if (depth == 2 && c->inRsv && c->regCovers && c->noMap)
            c->covered = 1;
        if (depth == 1)
            c->inRsv = 0;
        return c->covered;
    }
    if (prop == NULL) {
        if (depth == 1)
            c->inRsv = str_eq(node, "reserved-memory");
        c->regCovers = 0;
        c->noMap = 0;
        return 0;
    }
    if (!c->inRsv)
        return 0;
    if (depth == 1 && len == 4) {
        if (str_eq(prop, "#address-cells"))
            c->addrCells = fdt_be32(val);
        else if (str_eq(prop, "#size-cells"))
            c->sizeCells = fdt_be32(val);
        return 0;
    }
    if (depth != 2)
        return 0;
    if (str_eq(prop, "no-map")) {
        c->noMap = 1;
        return 0;
    }
    if (!str_eq(prop, "reg") || c->addrCells < 1 || c->addrCells > 2 ||
            c->sizeCells < 1 || c->sizeCells > 2)
        return 0;
    entry = (c->addrCells + c->sizeCells) * 4;
    while (len >= entry) {
        uint64_t base = be_cells(val, c->addrCells);
        uint64_t size = be_cells(val + c->addrCells * 4, c->sizeCells);

        if (base <= c->base && size >= c->end - base)
            c->regCovers = 1;
        val += entry;
        len -= entry;
    }
    return 0;
}

int fdt_reserved_covers(void *fdt, uint64_t base, uint64_t size)
{
    struct fdt_rsv_ctx ctx;
    int rc;

    ctx.base = base;
    ctx.end = base + size;
    ctx.addrCells = 2;
    ctx.sizeCells = 2;
    ctx.inRsv = 0;
    ctx.regCovers = 0;
    ctx.noMap = 0;
    ctx.covered = 0;
    rc = fdt_walk(fdt, rsv_cb, &ctx);
    if (rc != 0)
        return rc;
    return ctx.covered ? 0 : FDT_E_NOT_COVERED;
}

/* Is name "memory" or "memory@<unit>"? */
static int is_memory(const char *name)
{
    static const char m[] = "memory";
    int i;

    for (i = 0; m[i] != '\0'; i++) {
        if (name[i] != m[i])
            return 0;
    }
    return name[i] == '\0' || name[i] == '@';
}

static int mem_cb(void *arg, int depth, const char *node, const char *prop,
    uint8_t *val, uint32_t len)
{
    struct fdt_mem_ctx *c = (struct fdt_mem_ctx *)arg;
    uint32_t entry;

    if (prop == NULL) {
        if (node != NULL && depth == 1)
            c->inMem = is_memory(node);
        return 0;
    }
    if (depth == 0 && len == 4) {
        if (str_eq(prop, "#address-cells"))
            c->addrCells = fdt_be32(val);
        else if (str_eq(prop, "#size-cells"))
            c->sizeCells = fdt_be32(val);
        return 0;
    }
    if (depth != 1 || !c->inMem || !str_eq(prop, "reg"))
        return 0;
    if (c->addrCells < 1 || c->addrCells > 2 || c->sizeCells < 1 ||
            c->sizeCells > 2)
        return 1;
    entry = (c->addrCells + c->sizeCells) * 4;
    while (len >= entry && c->n < c->max) {
        c->r[c->n].base = be_cells(val, c->addrCells);
        c->r[c->n].size = be_cells(val + c->addrCells * 4, c->sizeCells);
        if (c->r[c->n].size != 0)
            c->n++;
        val += entry;
        len -= entry;
    }
    return 0;
}

int fdt_memory_ranges(void *fdt, struct fdt_range *r, int max)
{
    struct fdt_mem_ctx ctx;
    int rc;

    ctx.r = r;
    ctx.max = max;
    ctx.n = 0;
    ctx.addrCells = 2;
    ctx.sizeCells = 1;
    ctx.inMem = 0;
    rc = fdt_walk(fdt, mem_cb, &ctx);
    if (rc != 0)
        return rc;
    return ctx.n;
}

static int prop_cb(void *arg, int depth, const char *node, const char *prop,
    uint8_t *val, uint32_t len)
{
    struct fdt_prop_ctx *c = (struct fdt_prop_ctx *)arg;

    if (depth != 1 || prop == NULL || node == NULL || !str_eq(node, c->node) ||
            !str_eq(prop, c->prop))
        return 0;
    c->val = val;
    c->len = len;
    return 1;
}

/* Does path ("/axi/pcie@1000110000") name the node whose ancestors are
 * names[1..depth]? */
static int path_match(const char *path, const char *const *names, int depth)
{
    const char *n;
    int d;

    for (d = 1; d <= depth; d++) {
        if (*path != '/')
            return 0;
        path++;
        n = names[d];
        while (*n != '\0' && *n == *path) {
            n++;
            path++;
        }
        if (*n != '\0' || (*path != '/' && *path != '\0'))
            return 0;
    }
    return *path == '\0';
}

static int path_cb(void *arg, int depth, const char *node, const char *prop,
    uint8_t *val, uint32_t len)
{
    struct fdt_path_ctx *c = (struct fdt_path_ctx *)arg;

    if (depth < 0 || depth >= FDT_PATH_DEPTH)
        return 0;
    if (prop == NULL) {
        if (node != NULL)
            c->names[depth] = (const char *)val;
        return 0;
    }
    if (!str_eq(prop, c->prop) || !path_match(c->path, c->names, depth))
        return 0;
    c->val = val;
    c->len = len;
    return 1;
}

uint8_t *fdt_find_prop_path(void *fdt, const char *path, const char *prop,
    uint32_t *len)
{
    struct fdt_path_ctx ctx;
    int i;

    for (i = 0; i < FDT_PATH_DEPTH; i++)
        ctx.names[i] = "";
    ctx.path = path;
    ctx.prop = prop;
    ctx.val = NULL;
    ctx.len = 0;
    if (fdt_walk(fdt, path_cb, &ctx) != 0 || ctx.val == NULL)
        return NULL;
    if (len != NULL)
        *len = ctx.len;
    return ctx.val;
}

uint8_t *fdt_find_prop(void *fdt, const char *node, const char *prop,
    uint32_t *len)
{
    struct fdt_prop_ctx ctx;

    ctx.node = node;
    ctx.prop = prop;
    ctx.val = NULL;
    ctx.len = 0;
    if (fdt_walk(fdt, prop_cb, &ctx) != 0 || ctx.val == NULL)
        return NULL;
    if (len != NULL)
        *len = ctx.len;
    return ctx.val;
}
