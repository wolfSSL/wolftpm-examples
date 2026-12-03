/* fwtpm_selftest.h
 *
 * Boot self-test for the fwTPM in the Raspberry Pi EL2 monitor.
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

#ifndef RPI_FWTPM_SELFTEST_H
#define RPI_FWTPM_SELFTEST_H

/* Run one TPM command through the fwTPM. cmd and rsp may be the same
 * buffer. Returns 0 when a response was produced. */
int fwtpm_command(const unsigned char* cmd, unsigned int cmdSz,
    unsigned char* rsp, unsigned int rspMax, unsigned int* rspSz);

int fwtpm_selftest(void);

#endif /* RPI_FWTPM_SELFTEST_H */
