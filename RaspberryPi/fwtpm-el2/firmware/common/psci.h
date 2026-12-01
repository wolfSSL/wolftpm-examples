/* psci.h
 *
 * PSCI function IDs and return codes the monitor handles.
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

#ifndef RPI_PSCI_H
#define RPI_PSCI_H

#include <stdint.h>

#define PSCI_CPU_SUSPEND_32         0x84000001U
#define PSCI_CPU_SUSPEND_64         0xC4000001U
#define PSCI_CPU_ON_32              0x84000003U
#define PSCI_CPU_ON_64              0xC4000003U
#define PSCI_FEATURES               0x8400000AU
#define PSCI_CPU_DEFAULT_SUSPEND_32 0x8400000CU
#define PSCI_CPU_DEFAULT_SUSPEND_64 0xC400000CU
#define PSCI_SYSTEM_SUSPEND_32      0x8400000EU
#define PSCI_SYSTEM_SUSPEND_64      0xC400000EU
#define PSCI_NOT_SUPPORTED          ((uint64_t)-1)
#define PSCI_INVALID_PARAMETERS     ((uint64_t)-2)
#define PSCI_ON_PENDING             ((uint64_t)-5)

static inline int psci_is_suspend(uint32_t fid)
{
    return fid == PSCI_CPU_SUSPEND_32 || fid == PSCI_CPU_SUSPEND_64 ||
           fid == PSCI_CPU_DEFAULT_SUSPEND_32 ||
           fid == PSCI_CPU_DEFAULT_SUSPEND_64 ||
           fid == PSCI_SYSTEM_SUSPEND_32 || fid == PSCI_SYSTEM_SUSPEND_64;
}

#endif /* RPI_PSCI_H */
