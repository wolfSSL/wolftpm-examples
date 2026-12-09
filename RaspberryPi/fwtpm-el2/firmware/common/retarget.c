/* retarget.c
 *
 * newlib system call stubs for the Raspberry Pi EL2 monitor: stdout on the
 * debug UART and a heap between the end of .bss and the end of the monitor
 * region.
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

#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>

#include "retarget.h"
#include "timer.h"
#include "uart.h"

extern char _heap_start[];
extern char _heap_end[];

static char* heapPtr = NULL;
static char* heapMax = NULL;

int _write(int fd, const char* buf, int len);
int _read(int fd, char* buf, int len);
void* _sbrk(ptrdiff_t incr);
int _close(int fd);
int _fstat(int fd, struct stat* st);
int _isatty(int fd);
off_t _lseek(int fd, off_t offset, int whence);
int _getpid(void);
int _kill(int pid, int sig);
void _exit(int code);
int _gettimeofday(struct timeval* tv, void* tz);

int _write(int fd, const char* buf, int len)
{
    int i;

    (void)fd;
    if (buf == NULL)
        return -1;
    for (i = 0; i < len; i++)
        uart_putc(buf[i]);
    return len;
}

int _read(int fd, char* buf, int len)
{
    (void)fd;
    (void)buf;
    (void)len;
    return 0;
}

void* _sbrk(ptrdiff_t incr)
{
    char* prev;
    char* next;

    if (heapPtr == NULL)
        heapPtr = _heap_start;
    next = heapPtr + incr;
    if (next < _heap_start || next > _heap_end) {
        errno = ENOMEM;
        return (void*)-1;
    }
    prev = heapPtr;
    heapPtr = next;
    if (heapPtr > heapMax)
        heapMax = heapPtr;
    return (void*)prev;
}

size_t rpi_heap_size(void)
{
    return (size_t)(_heap_end - _heap_start);
}

size_t rpi_heap_high_water(void)
{
    return (heapMax == NULL) ? 0 : (size_t)(heapMax - _heap_start);
}

int _close(int fd)
{
    (void)fd;
    return -1;
}

int _fstat(int fd, struct stat* st)
{
    (void)fd;
    if (st == NULL)
        return -1;
    st->st_mode = S_IFCHR;
    return 0;
}

int _isatty(int fd)
{
    (void)fd;
    return 1;
}

off_t _lseek(int fd, off_t offset, int whence)
{
    (void)fd;
    (void)offset;
    (void)whence;
    return 0;
}

int _getpid(void)
{
    return 1;
}

int _kill(int pid, int sig)
{
    (void)pid;
    (void)sig;
    errno = EINVAL;
    return -1;
}

void _exit(int code)
{
    (void)code;
    while (1)
        __asm__ volatile("wfi");
}

/* No RTC: time since boot. The wolfCrypt build defines NO_ASN_TIME. */
int _gettimeofday(struct timeval* tv, void* tz)
{
    uint64_t us;

    (void)tz;
    if (tv == NULL)
        return -1;
    us = rpi_micros();
    tv->tv_sec = (time_t)(us / 1000000ULL);
    tv->tv_usec = (suseconds_t)(us % 1000000ULL);
    return 0;
}
