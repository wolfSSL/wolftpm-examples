/* el2.ld
 *
 * Linker script for the Raspberry Pi EL2 monitor. The image is linked at
 * MONITOR_BASE (0x200000), where the EEPROM bootloader loads the kernel= file,
 * and must fit in MONITOR_SIZE: the EL1 payload starts right after it. The
 * RAM below it at address 0 belongs to the boot firmware (PLAT_FW_SIZE).
 *
 * Copyright (C) 2006-2026 wolfSSL Inc. GPLv3+ (see source headers).
 */
ENTRY(_start)

SECTIONS
{
    . = 0x00200000;
    __monitor_start = .;
    .text :
    {
        KEEP(*(.boot))
        *(.text*)
        *(.rodata*)
    }
    . = ALIGN(8);
    .data :
    {
        *(.data*)
    }
    . = ALIGN(4096);
    .bss (NOLOAD) :
    {
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(8);
        __bss_end = .;
    }
    _end = .;
    PROVIDE(_heap_start = _end);
    PROVIDE(_heap_end = __monitor_start + MONITOR_SIZE);
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}

ASSERT(_end <= __monitor_start + MONITOR_SIZE,
    "monitor does not fit in MONITOR_SIZE")
