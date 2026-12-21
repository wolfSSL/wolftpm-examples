# jtag_load.tcl
#
# Program the ZCU102 PL with the MicroBlaze V bitstream and run an ELF on it
# over JTAG. The PS is left as it booted (SD, QSPI or JTAG boot mode); nothing
# is reset outside the PL, so this can be repeated without touching the board.
#
# Usage:
#   xsdb jtag_load.tcl <zcu102_mbv.bit> <app.elf> [jtag cable serial filter]
#
# Copyright (C) 2006-2026 wolfSSL Inc.
#
# This file is part of wolfTPM.
#
# wolfTPM is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 3 of the License, or
# (at your option) any later version.
#
# wolfTPM is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA

if {$argc < 2} {
  puts "usage: xsdb jtag_load.tcl <bit> <elf> \[cable serial\]"
  exit 1
}
set bit [lindex $argv 0]
set elf [lindex $argv 1]
set cable "*"
if {$argc > 2} {
  set cable "*[lindex $argv 2]*"
}

connect
# With more than one FPGA on the JTAG server, fpga needs the ZynqMP PS TAP
# selected explicitly.
targets -set -nocase -filter \
  "name =~ \"PS TAP\" && jtag_cable_name =~ \"$cable\""
fpga -file $bit
# The MicroBlaze V hart appears behind the BSCAN bridge only after the PL is
# configured and the bridge has been scanned.
after 3000

targets -set -nocase -filter \
  "name =~ \"Hart #0\" && jtag_cable_name =~ \"$cable\""
rst -processor
dow $elf
con
puts "Running [file tail $elf] on the MicroBlaze V"
exit
