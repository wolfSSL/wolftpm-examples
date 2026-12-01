/* fwtpm_nv_qspi.c
 *
 * FWTPM_NV_HAL implementation backed by ZCU102 dual-parallel QSPI flash
 * (MT25QU pair) using the Xilinx XQspiPsu driver. The R5 owns a 64 KB
 * region (ZCU102_FWTPM_NV_QSPI_SIZE) at ZCU102_FWTPM_NV_QSPI_OFFSET;
 * the Linux DTS must mark this partition as off-limits.
 *
 * Read/write/erase are passthroughs to XQspiPsu_PolledTransfer with
 * standard 4-byte-address commands (FAST_READ_4B, PP_4B, SE_4B). The
 * fwTPM upper layers handle the TLV journal in append-only mode
 * (WOLFTPM_FWTPM_NV_APPEND_ONLY): NOR cells only program 1 -> 0, so
 * write() is only called on erased cells and erase() is whole-sector.
 *
 * Copyright (C) 2006-2026 wolfSSL Inc.
 *
 * This file is part of wolfTPM.
 *
 * wolfTPM is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include "user_settings.h"
#include "zcu102_r5.h"
#include "include/zcu102_board.h"

#include <wolftpm/fwtpm/fwtpm.h>
#include <wolftpm/fwtpm/fwtpm_nv.h>

#include <xqspipsu.h>
#include <xil_io.h>

#include <stdint.h>
#include <string.h>

/* Logging uses xil_printf() (declared by the BSP headers): it routes
 * through outbyte(), which this port redirects to the remoteproc trace
 * ring -- hang-safe here, unlike newlib printf(). */

/* ------------------------------------------------------------------ */
/* QSPI commands (Micron MT25QU, 4-byte address opcodes)               */
/* ------------------------------------------------------------------ */
#define QSPI_CMD_FAST_READ_4B      0x0CU
#define QSPI_CMD_PAGE_PROGRAM_4B   0x12U
#define QSPI_CMD_SECTOR_ERASE_4B   0xDCU
#define QSPI_CMD_WRITE_ENABLE      0x06U
#define QSPI_CMD_READ_STATUS       0x05U
#define QSPI_CMD_READ_ID           0x9FU

#define QSPI_PAGE_SIZE             256U
#define QSPI_SECTOR_SIZE           65536U
#define QSPI_STATUS_WIP            0x01U  /* Write-in-progress */

#define CRL_APB_QSPI_REF_CTRL      0xFF5E0068U
#define CRL_APB_QSPI_REF_CLKACT    0x01000000U

/* ------------------------------------------------------------------ */
/* Driver instance                                                    */
/* ------------------------------------------------------------------ */
static XQspiPsu g_qspi;
static int      g_qspi_ready;

static int qspi_wait_done(void)
{
    XQspiPsu_Msg msg[2];
    uint8_t cmd = QSPI_CMD_READ_STATUS;
    uint8_t status = 0xFF;
    int rc;
    int spin = 0;

    /* Bound the WIP spin so a stuck flash returns a real error up to
     * FWTPM_ProcessCommand instead of corrupting the journal. ~100k
     * polls covers worst-case sector erase (~1s @ MT25QU512). */
    do {
        /* XQspiPsu_PolledTransfer advances TxBfrPtr/RxBfrPtr in the
         * message, so the pair is rebuilt for every poll. */
        memset(msg, 0, sizeof(msg));
        msg[0].TxBfrPtr = &cmd;
        msg[0].RxBfrPtr = NULL;
        msg[0].ByteCount = 1;
        msg[0].BusWidth = XQSPIPSU_SELECT_MODE_SPI;
        msg[0].Flags = XQSPIPSU_MSG_FLAG_TX;
        msg[1].TxBfrPtr = NULL;
        msg[1].RxBfrPtr = &status;
        msg[1].ByteCount = 1;
        msg[1].BusWidth = XQSPIPSU_SELECT_MODE_SPI;
        msg[1].Flags = XQSPIPSU_MSG_FLAG_RX;
        rc = XQspiPsu_PolledTransfer(&g_qspi, msg, 2);
        if (rc != XST_SUCCESS) {
            return rc;
        }
        if (++spin > 100000) {
            xil_printf("qspi_wait_done: WIP timeout, status=0x%02x\n", status);
            return XST_FAILURE;
        }
    } while ((status & QSPI_STATUS_WIP) != 0U);
    return XST_SUCCESS;
}

static int qspi_write_enable(void)
{
    XQspiPsu_Msg msg;
    uint8_t cmd = QSPI_CMD_WRITE_ENABLE;

    memset(&msg, 0, sizeof(msg));
    msg.TxBfrPtr = &cmd;
    msg.RxBfrPtr = NULL;
    msg.ByteCount = 1;
    msg.BusWidth = XQSPIPSU_SELECT_MODE_SPI;
    msg.Flags = XQSPIPSU_MSG_FLAG_TX;
    return XQspiPsu_PolledTransfer(&g_qspi, &msg, 1);
}

/* Select the flash device and return the address to place in the
 * command bytes. The ZCU102 pair is dual-PARALLEL (two MT25QU, one
 * per bus, data striped across both by the boot loaders and Linux).
 * The NV region uses the lower device only, addressed as a plain
 * single flash, so every command goes to CS_LOWER on BUS_LOWER. */
static uint32_t qspi_select_addr(uint32_t addr)
{
    XQspiPsu_SelectFlash(&g_qspi, XQSPIPSU_SELECT_FLASH_CS_LOWER,
                          XQSPIPSU_SELECT_FLASH_BUS_LOWER);
    return addr;
}

/* ------------------------------------------------------------------ */
/* FWTPM_NV_HAL callbacks                                             */
/* ------------------------------------------------------------------ */
static int nv_qspi_read(void* halCtx, word32 offset, byte* buf, word32 size)
{
    uint32_t addr;
    uint8_t cmdBuf[6];
    XQspiPsu_Msg msg[2];

    (void)halCtx;
    if (!g_qspi_ready) {
        return -1;
    }
    /* Overflow-safe bounds check: reject oversized size first, then the
     * offset, without forming offset+size which can wrap (see STM32 HAL). */
    if (size > ZCU102_FWTPM_NV_QSPI_SIZE ||
        offset > ZCU102_FWTPM_NV_QSPI_SIZE - size) {
        return -1;
    }
    if (size == 0U) {
        return 0;
    }

    addr = qspi_select_addr(ZCU102_FWTPM_NV_QSPI_OFFSET + offset);
    cmdBuf[0] = QSPI_CMD_FAST_READ_4B;
    cmdBuf[1] = (uint8_t)(addr >> 24);
    cmdBuf[2] = (uint8_t)(addr >> 16);
    cmdBuf[3] = (uint8_t)(addr >> 8);
    cmdBuf[4] = (uint8_t)(addr);
    /* FAST_READ (0x0C) clocks 8 dummy cycles = 1 dummy byte after the
     * 4-byte address before data. XQspiPsu_PolledTransfer sends the
     * command buffer verbatim, so the dummy byte must be in cmdBuf. */
    cmdBuf[5] = 0x00U;

    memset(msg, 0, sizeof(msg));
    msg[0].TxBfrPtr = cmdBuf;
    msg[0].RxBfrPtr = NULL;
    msg[0].ByteCount = 6;
    msg[0].BusWidth = XQSPIPSU_SELECT_MODE_SPI;
    msg[0].Flags = XQSPIPSU_MSG_FLAG_TX;
    msg[1].TxBfrPtr = NULL;
    msg[1].RxBfrPtr = buf;
    msg[1].ByteCount = size;
    msg[1].BusWidth = XQSPIPSU_SELECT_MODE_SPI;
    msg[1].Flags = XQSPIPSU_MSG_FLAG_RX;
    return XQspiPsu_PolledTransfer(&g_qspi, msg, 2);
}

static int nv_qspi_write(void* halCtx, word32 offset, const byte* buf,
                          word32 size)
{
    word32 remaining = size;
    word32 cur_off = offset;
    const byte* cur_buf = buf;
    int rc;

    (void)halCtx;
    if (!g_qspi_ready) {
        return -1;
    }
    /* Overflow-safe bounds check (see nv_qspi_read). */
    if (size > ZCU102_FWTPM_NV_QSPI_SIZE ||
        offset > ZCU102_FWTPM_NV_QSPI_SIZE - size) {
        return -1;
    }

    while (remaining > 0U) {
        uint32_t abs_addr = ZCU102_FWTPM_NV_QSPI_OFFSET + cur_off;
        uint32_t page_off = abs_addr & (QSPI_PAGE_SIZE - 1U);
        uint32_t chunk = QSPI_PAGE_SIZE - page_off;
        uint32_t addr;
        uint8_t cmdBuf[5];
        XQspiPsu_Msg msg[2];
        if (chunk > remaining) {
            chunk = remaining;
        }

        /* Select the device first so write-enable, program and the WIP
         * status poll all target it. */
        addr = qspi_select_addr(abs_addr);
        rc = qspi_write_enable();
        if (rc != XST_SUCCESS) return rc;

        cmdBuf[0] = QSPI_CMD_PAGE_PROGRAM_4B;
        cmdBuf[1] = (uint8_t)(addr >> 24);
        cmdBuf[2] = (uint8_t)(addr >> 16);
        cmdBuf[3] = (uint8_t)(addr >> 8);
        cmdBuf[4] = (uint8_t)(addr);

        memset(msg, 0, sizeof(msg));
        msg[0].TxBfrPtr = cmdBuf;
        msg[0].RxBfrPtr = NULL;
        msg[0].ByteCount = 5;
        msg[0].BusWidth = XQSPIPSU_SELECT_MODE_SPI;
        msg[0].Flags = XQSPIPSU_MSG_FLAG_TX;
        msg[1].TxBfrPtr = (uint8_t*)cur_buf;
        msg[1].RxBfrPtr = NULL;
        msg[1].ByteCount = chunk;
        msg[1].BusWidth = XQSPIPSU_SELECT_MODE_SPI;
        msg[1].Flags = XQSPIPSU_MSG_FLAG_TX;
        rc = XQspiPsu_PolledTransfer(&g_qspi, msg, 2);
        if (rc != XST_SUCCESS) return rc;

        rc = qspi_wait_done();
        if (rc != XST_SUCCESS) return rc;

        cur_off += chunk;
        cur_buf += chunk;
        remaining -= chunk;
    }
    return 0;
}

static int nv_qspi_erase(void* halCtx, word32 offset, word32 size)
{
    word32 cur_off;
    word32 end;

    (void)halCtx;
    if (!g_qspi_ready) {
        return -1;
    }
    /* Overflow-safe bounds check (see nv_qspi_read). The request is
     * then rounded out to whole sectors, which stays inside the
     * sector-aligned NV region. */
    if (size > ZCU102_FWTPM_NV_QSPI_SIZE ||
        offset > ZCU102_FWTPM_NV_QSPI_SIZE - size) {
        return -1;
    }
    if (size == 0U) {
        return 0;
    }
    cur_off = offset & ~(QSPI_SECTOR_SIZE - 1U);
    end = (offset + size + QSPI_SECTOR_SIZE - 1U) & ~(QSPI_SECTOR_SIZE - 1U);

    while (cur_off < end) {
        uint32_t addr = qspi_select_addr(ZCU102_FWTPM_NV_QSPI_OFFSET + cur_off);
        uint8_t cmdBuf[5];
        XQspiPsu_Msg msg;
        int rc;

        rc = qspi_write_enable();
        if (rc != XST_SUCCESS) return rc;

        cmdBuf[0] = QSPI_CMD_SECTOR_ERASE_4B;
        cmdBuf[1] = (uint8_t)(addr >> 24);
        cmdBuf[2] = (uint8_t)(addr >> 16);
        cmdBuf[3] = (uint8_t)(addr >> 8);
        cmdBuf[4] = (uint8_t)(addr);
        memset(&msg, 0, sizeof(msg));
        msg.TxBfrPtr = cmdBuf;
        msg.RxBfrPtr = NULL;
        msg.ByteCount = 5;
        msg.BusWidth = XQSPIPSU_SELECT_MODE_SPI;
        msg.Flags = XQSPIPSU_MSG_FLAG_TX;
        rc = XQspiPsu_PolledTransfer(&g_qspi, &msg, 1);
        if (rc != XST_SUCCESS) return rc;

        rc = qspi_wait_done();
        if (rc != XST_SUCCESS) return rc;

        cur_off += QSPI_SECTOR_SIZE;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Init: configure XQspiPsu and check the flash answers                */
/* ------------------------------------------------------------------ */
/* Outbyte-backed trace breadcrumbs. newlib printf()/stdio is unsafe on
 * this build (not wired up; it hangs at the first call), so logging here
 * goes through outbyte() -- qspi_emit() for breadcrumbs and xil_printf()
 * for the rare value-carrying error. Each step is bracketed so a hang in
 * XQspiPsu_* is observable in the trace ring instead of a silent
 * _data_abort spin. With &qspi { status = "disabled" } in DTS the
 * controller's reference clock is gated, and without the clock enable
 * in init the first transfer (step E) never completes. */
extern void outbyte(char c);
static void qspi_emit(const char *s) { while (*s) outbyte(*s++); }

int zynqmp_r5_nv_qspi_init(FWTPM_NV_HAL* hal)
{
    XQspiPsu_Config* cfg;
    XQspiPsu_Msg msg[2];
    uint8_t cmd;
    uint8_t id[3];
    uint32_t reg;
    int rc;

    /* Bring up the QSPI clock + power domain via PMU EEMI before
     * touching any controller register. With Linux's spi-zynqmp-qspi
     * driver disabled in DTS (status="disabled") PMUFW would otherwise
     * keep QSPI gated -- XQspiPsu_PolledTransfer then hangs at the
     * first WIP poll because the controller never responds. PMUFW
     * answers XST_PM_DOUBLE_REQ when an earlier firmware start still
     * holds the node; pmu_request_node() treats that as success. */
    qspi_emit("qspi: 0 pmu_request_node(QSPI)\r\n");
    rc = pmu_eemi_init();
    if (rc == 0) {
        rc = pmu_request_node(PMU_NODE_QSPI);
    }
    if (rc != 0) {
        /* Not fatal: the controller may already be usable. */
        qspi_emit("qspi: ERR pmu_request_node\r\n");
    }
    /* Linux gates the unused QSPI reference clock at late init, the node
     * request does not restart it, and the stock PMU configuration
     * refuses PM_CLOCK_ENABLE from RPU0 (XST_PM_NO_ACCESS), so set the
     * clock-active bit here. */
    reg = Xil_In32(CRL_APB_QSPI_REF_CTRL);
    if ((reg & CRL_APB_QSPI_REF_CLKACT) == 0U) {
        qspi_emit("qspi: enabling ref clock\r\n");
        Xil_Out32(CRL_APB_QSPI_REF_CTRL, reg | CRL_APB_QSPI_REF_CLKACT);
    }

    qspi_emit("qspi: A LookupConfig\r\n");
    cfg = XQspiPsu_LookupConfig(XPAR_XQSPIPSU_0_BASEADDR);
    if (cfg == NULL) {
        qspi_emit("qspi: ERR LookupConfig returned NULL\r\n");
        return -1;
    }
    qspi_emit("qspi: B CfgInitialize\r\n");
    rc = XQspiPsu_CfgInitialize(&g_qspi, cfg, cfg->BaseAddress);
    if (rc != XST_SUCCESS) {
        qspi_emit("qspi: ERR CfgInitialize\r\n");
        return rc;
    }
    qspi_emit("qspi: C SetClkPrescaler\r\n");
    XQspiPsu_SetClkPrescaler(&g_qspi, XQSPIPSU_CLK_PRESCALE_8);
    /* Polled IO reads. The driver default is DMA, which does not
     * complete for an R5 buffer in the remoteproc carveout. */
    (void)XQspiPsu_SetReadMode(&g_qspi, XQSPIPSU_READMODE_IO);
    qspi_emit("qspi: D SelectFlash\r\n");
    (void)qspi_select_addr(ZCU102_FWTPM_NV_QSPI_OFFSET);

    /* The 4-byte-address opcodes used here need no mode change. Read
     * the JEDEC ID so a flash that does not answer fails here rather
     * than in the first erase. */
    qspi_emit("qspi: E read id\r\n");
    cmd = QSPI_CMD_READ_ID;
    memset(msg, 0, sizeof(msg));
    msg[0].TxBfrPtr = &cmd;
    msg[0].ByteCount = 1;
    msg[0].BusWidth = XQSPIPSU_SELECT_MODE_SPI;
    msg[0].Flags = XQSPIPSU_MSG_FLAG_TX;
    msg[1].RxBfrPtr = id;
    msg[1].ByteCount = sizeof(id);
    msg[1].BusWidth = XQSPIPSU_SELECT_MODE_SPI;
    msg[1].Flags = XQSPIPSU_MSG_FLAG_RX;
    rc = XQspiPsu_PolledTransfer(&g_qspi, msg, 2);
    if (rc != XST_SUCCESS || id[0] == 0x00U || id[0] == 0xFFU) {
        qspi_emit("qspi: ERR read id\r\n");
        return -1;
    }
    xil_printf("qspi: JEDEC ID %02x %02x %02x\r\n", id[0], id[1], id[2]);

    g_qspi_ready = 1;

    hal->read    = nv_qspi_read;
    hal->write   = nv_qspi_write;
    hal->erase   = nv_qspi_erase;
    hal->ctx     = NULL;
    hal->maxSize = ZCU102_FWTPM_NV_QSPI_SIZE;
    hal->writeAlign = 1; /* page program takes any byte count */
    hal->appendOnly = 1;
    return 0;
}
