/* pcie_guard.h
 *
 * Policing of the PCIe inbound windows (see soc/<soc>/pcie_guard.c).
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

#ifndef RPI_PCIE_GUARD_H
#define RPI_PCIE_GUARD_H

/* Trap the window registers of every PCIe controller and disable any
 * window the boot firmware left pointing at hidden memory. Boot core, after
 * el2_cpu_init. Returns the number of windows disabled, or -1. */
int rpi_pcie_guard_init(void *fdt);

#endif /* RPI_PCIE_GUARD_H */
