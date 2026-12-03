/* mbox_guard.h
 *
 * VPU mailbox policing for the Raspberry Pi EL2 monitor (see mbox_guard.c).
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

#ifndef RPI_MBOX_GUARD_H
#define RPI_MBOX_GUARD_H

/* Trap the mailbox page. Boot core, after the monitor's own mailbox use and
 * before the payload starts. Returns 0, or -1 when the page cannot be
 * trapped. */
int rpi_mbox_guard_init(void);

#endif /* RPI_MBOX_GUARD_H */
