/* uart.c
 *
 * Polled console on a PL011 (CM5: the debug UART on test pads TP35 TX, TP36
 * RX, ttyAMA10 in Linux).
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

#include "platform.h"
#include "uart.h"

#define UART_REG(off) ((volatile uint32_t *)(PLAT_UART_BASE + (off)))
#define UART_DR         UART_REG(0x00)
#define UART_FR         UART_REG(0x18)
#define UART_IBRD       UART_REG(0x24)
#define UART_FBRD       UART_REG(0x28)
#define UART_LCRH       UART_REG(0x2C)
#define UART_CR         UART_REG(0x30)
#define UART_ICR        UART_REG(0x44)
#define UART_FR_TXFF    0x20
#define UART_CR_UARTEN  0x001
#define UART_CR_TXE     0x100
#define UART_CR_RXE     0x200

static volatile char uartBusy;

void uart_init(void)
{
    /* The bootloader leaves the UART at 115200 8N1 when it logs there
     * (uart_2ndstage=1). Program it only when it was handed over disabled,
     * with the divisor for the platform's UART clock. */
    if ((*UART_CR & UART_CR_UARTEN) != 0)
        return;
    *UART_CR = 0;
    *UART_ICR = 0x7FF;
    *UART_IBRD = PLAT_UART_IBRD;
    *UART_FBRD = PLAT_UART_FBRD;
    *UART_LCRH = (1 << 4) | (1 << 5) | (1 << 6);
    *UART_CR = UART_CR_UARTEN | UART_CR_TXE | UART_CR_RXE;
}

/* Once Linux runs, its pl011 driver shares this UART: it may disable the
 * transmitter or leave the FIFO full, so the monitor drops a character
 * rather than wait for it (a few ms at most) with interrupts masked. After
 * one timeout it drops the rest at once until the FIFO has room again. */
#define UART_TX_POLLS   100000
static int uartStalled;

void uart_putc(char c)
{
    int n = 0;

    if (c == '\n')
        uart_putc('\r');
    if ((*UART_CR & (UART_CR_UARTEN | UART_CR_TXE)) !=
            (UART_CR_UARTEN | UART_CR_TXE))
        return;
    while ((*UART_FR & UART_FR_TXFF) != 0) {
        if (uartStalled || ++n >= UART_TX_POLLS) {
            uartStalled = 1;
            return;
        }
    }
    uartStalled = 0;
    *UART_DR = (uint32_t)(unsigned char)c;
}

void uart_puts(const char *s)
{
    while (*s != '\0')
        uart_putc(*s++);
}

void uart_hex(uint64_t v)
{
    int shift;
    int started = 0;
    unsigned int nib;

    uart_puts("0x");
    for (shift = 60; shift >= 0; shift -= 4) {
        nib = (unsigned int)((v >> shift) & 0xF);
        if (nib != 0 || started || shift == 0) {
            started = 1;
            uart_putc((char)(nib < 10 ? '0' + nib : 'a' + nib - 10));
        }
    }
}

void uart_dec(uint64_t v)
{
    char buf[20];
    int i = 0;

    do {
        buf[i++] = (char)('0' + (v % 10));
        v /= 10;
    } while (v != 0);
    while (i > 0)
        uart_putc(buf[--i]);
}

void uart_lock(void)
{
    while (__atomic_test_and_set(&uartBusy, __ATOMIC_ACQUIRE))
        ;
}

void uart_unlock(void)
{
    __atomic_clear(&uartBusy, __ATOMIC_RELEASE);
}
