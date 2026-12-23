# build_mbv.tcl
#
# Builds the ZCU102 PL design for the MicroBlaze V fwTPM: a PL-only MicroBlaze V
# (rv32imc) with 1 MB of local BRAM, MDM V debug, AXI UARTLite on the board's
# PL UART (uart2_pl, CP2108 interface 2), a cascaded 64-bit AXI Timer and the
# System Management Wizard (SYSMONE1) used as the entropy source.
#
# Clock and reset come from the PL only (300 MHz Si570 user clock, clk_wiz,
# proc_sys_reset), so the bitstream can be loaded over JTAG on a board that
# has already booted Linux from SD without depending on that image's PS setup.
# The firmware ELF is loaded over JTAG at run time.
#
# Usage (from this fpga/ directory):
#   vivado -mode batch -notrace -source build_mbv.tcl -tclargs \
#       [-out <dir>] [-jobs 8] [-bdonly] [-clksrc si570|ps]
#
# -clksrc ps clocks the design from the PS pl_clk0 instead of the Si570. That
# clock runs only while the booted PS image keeps it enabled (on Linux, boot
# with clk_ignore_unused).
#
# Output: <out>/zcu102_mbv.bit, .xsa and .mmi (default out: ./build). The
# .mmi lets updatemem place an ELF in the local BRAM of the bitstream.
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

set jobs 8
set out ./build
set bdonly 0
set clksrc si570
for {set i 0} {$i < $argc} {incr i} {
  switch -- [lindex $argv $i] {
    -jobs   { incr i; set jobs [lindex $argv $i] }
    -out    { incr i; set out [lindex $argv $i] }
    -bdonly { set bdonly 1 }
    -clksrc { incr i; set clksrc [lindex $argv $i] }
  }
}

set proj_name zcu102_mbv
set bd_name   zcu102_mbv

set board_matches [get_board_parts "*:zcu102:*" -latest_file_version]
if {[llength $board_matches] == 0} {
  error "No ZCU102 board part found. Install the ZCU102 board files\
         (Vivado: Tools > Vivado Store > Boards), then re-run this script."
}
set proj_board [lindex $board_matches 0]
puts "Board Part: $proj_board"

create_project -name $proj_name -force -dir $out/proj \
  -part [get_property PART_NAME [get_board_parts $proj_board]]
set_property board_part $proj_board [current_project]

create_bd_design $bd_name
current_bd_instance [get_bd_cells /]

if {$clksrc eq "ps"} {
  # 100 MHz from the PS pl_clk0 as the running boot image configured it. No
  # PS AXI port is enabled; only the clock is used.
  set ps [create_bd_cell -type ip -vlnv xilinx.com:ip:zynq_ultra_ps_e:3.5 \
    zynq_ultra_ps_e_0]
  apply_bd_automation -rule xilinx.com:bd_rule:zynq_ultra_ps_e \
    -config {apply_board_preset "1"} $ps
  set_property -dict [list \
    CONFIG.PSU__USE__M_AXI_GP0 {0} \
    CONFIG.PSU__USE__M_AXI_GP1 {0} \
    CONFIG.PSU__USE__M_AXI_GP2 {0} \
    CONFIG.PSU__FPGA_PL0_ENABLE {1} \
  ] $ps
  set clk_pin [get_bd_pins zynq_ultra_ps_e_0/pl_clk0]
} else {
  # 100 MHz system clock from the 300 MHz Si570 user clock.
  set clk [create_bd_cell -type ip -vlnv xilinx.com:ip:clk_wiz:6.0 clk_wiz_0]
  set_property -dict [list \
    CONFIG.CLK_IN1_BOARD_INTERFACE {user_si570_sysclk} \
    CONFIG.USE_RESET {false} \
    CONFIG.CLKOUT1_REQUESTED_OUT_FREQ {100.000} \
  ] $clk
  apply_bd_automation -rule xilinx.com:bd_rule:board \
    -config {Board_Interface "user_si570_sysclk ( User Programmable differential clock ) "} \
    [get_bd_intf_pins clk_wiz_0/CLK_IN1_D]
  set clk_pin [get_bd_pins clk_wiz_0/clk_out1]
}
set clk_mhz [expr {int([get_property CONFIG.FREQ_HZ $clk_pin] / 1000000)}]
set clk_label "[get_property PATH $clk_pin] ($clk_mhz MHz)"
puts "System clock: $clk_label"

# MicroBlaze V, rv32imc: compressed instructions and hardware mul/div.
set mbv [create_bd_cell -type ip -vlnv xilinx.com:ip:microblaze_riscv:1.0 \
  microblaze_riscv_0]
set_property -dict [list \
  CONFIG.C_USE_COMPRESSION {1} \
  CONFIG.C_USE_MULDIV {1} \
] $mbv

# Local memory, MDM V, AXI peripheral interconnect and reset from the IP's
# block automation. The local memory is resized to 1 MB below.
apply_bd_automation -rule xilinx.com:bd_rule:microblaze_riscv -config [list \
  axi_intc {0} axi_periph {Enabled} cache {None} \
  clk $clk_label cores {1} debug_module {Debug Enabled} \
  ecc {None} local_mem {128KB} preset {None}] $mbv

# The reset block's external reset is unused (no board reset in this design);
# tie it to its inactive level and let the clock lock and the MDM debug reset
# drive it. Its polarity (C_EXT_RESET_HIGH) is read-only and only settles when
# the design is validated, so the constant is set after validation below.
set rst [get_bd_cells -filter {VLNV =~ "*proc_sys_reset*"}]
foreach n [get_bd_nets -quiet -of_objects [get_bd_pins $rst/ext_reset_in]] {
  disconnect_bd_net $n [get_bd_pins $rst/ext_reset_in]
}
set rst_off [create_bd_cell -type ip -vlnv xilinx.com:ip:xlconstant:1.1 \
  const_rst_off]
connect_bd_net [get_bd_pins const_rst_off/dout] [get_bd_pins $rst/ext_reset_in]
if {[llength [get_bd_nets -quiet -of_objects [get_bd_pins $rst/dcm_locked]]] == 0} {
  if {$clksrc eq "ps"} {
    set lk [create_bd_cell -type ip -vlnv xilinx.com:ip:xlconstant:1.1 const_locked]
    set_property CONFIG.CONST_VAL {1} $lk
    connect_bd_net [get_bd_pins const_locked/dout] [get_bd_pins $rst/dcm_locked]
  } else {
    connect_bd_net [get_bd_pins clk_wiz_0/locked] [get_bd_pins $rst/dcm_locked]
  }
}

# PL UART on the CP2108 (fixed 115200 8N1).
set uart [create_bd_cell -type ip -vlnv xilinx.com:ip:axi_uartlite:2.0 \
  axi_uartlite_0]
set_property -dict [list \
  CONFIG.UARTLITE_BOARD_INTERFACE {uart2_pl} \
  CONFIG.C_BAUDRATE {115200} \
] $uart
apply_bd_automation -rule xilinx.com:bd_rule:board \
  -config {Board_Interface "uart2_pl ( UART ) "} \
  [get_bd_intf_pins axi_uartlite_0/UART]

# AXI Timer in cascade mode: one free-running 64-bit counter.
set tmr [create_bd_cell -type ip -vlnv xilinx.com:ip:axi_timer:2.0 axi_timer_0]
set_property CONFIG.mode_64bit {1} $tmr

# System Management Wizard (SYSMONE1 on Zynq UltraScale+), AXI4-Lite,
# continuous sequencer over the on-chip temperature and supply sensors.
set sysmon [create_bd_cell -type ip \
  -vlnv xilinx.com:ip:system_management_wiz:1.3 system_management_wiz_0]
set_property -dict [list \
  CONFIG.INTERFACE_SELECTION {Enable_AXI} \
  CONFIG.DCLK_FREQUENCY {100} \
  CONFIG.SEQUENCER_MODE {Continuous} \
  CONFIG.CHANNEL_ENABLE_TEMPERATURE {true} \
  CONFIG.CHANNEL_ENABLE_VCCINT {true} \
  CONFIG.CHANNEL_ENABLE_VCCAUX {true} \
] $sysmon

# Hook each AXI4-Lite slave to the MicroBlaze V data port.
foreach {slave} {axi_uartlite_0/S_AXI axi_timer_0/S_AXI \
                 system_management_wiz_0/S_AXI_LITE} {
  apply_bd_automation -rule xilinx.com:bd_rule:axi4 -config [list \
    Clk_master $clk_label \
    Clk_slave $clk_label \
    Clk_xbar $clk_label \
    Master {/microblaze_riscv_0 (Periph)} Slave "/$slave" \
    ddr_seg {Auto} intc_ip {New AXI SmartConnect} master_apm {0}] \
    [get_bd_intf_pins $slave]
}

# Address map, kept equal to the SCU35 example where the peripheral is shared.
set dspace [get_bd_addr_spaces microblaze_riscv_0/Data]
set ispace [get_bd_addr_spaces microblaze_riscv_0/Instruction]
foreach seg [get_bd_addr_segs -of_objects $dspace] {
  if {[string match "*dlmb*" $seg]} {
    set_property offset 0x00000000 $seg
    set_property range 1M $seg
  }
}
foreach seg [get_bd_addr_segs -of_objects $ispace] {
  if {[string match "*ilmb*" $seg]} {
    set_property offset 0x00000000 $seg
    set_property range 1M $seg
  }
}
assign_bd_address -offset 0x40600000 -range 0x00010000 \
  -target_address_space $dspace \
  [get_bd_addr_segs axi_uartlite_0/S_AXI/Reg] -force
assign_bd_address -offset 0x41C00000 -range 0x00010000 \
  -target_address_space $dspace \
  [get_bd_addr_segs axi_timer_0/S_AXI/Reg] -force
assign_bd_address -offset 0x44A30000 -range 0x00010000 \
  -target_address_space $dspace \
  [get_bd_addr_segs system_management_wiz_0/S_AXI_LITE/Reg] -force

validate_bd_design
set ext_high [get_property CONFIG.C_EXT_RESET_HIGH $rst]
set_property CONFIG.CONST_VAL [expr {$ext_high ? 0 : 1}] $rst_off
validate_bd_design
if {[get_property CONFIG.C_EXT_RESET_HIGH $rst] != $ext_high} {
  error "proc_sys_reset ext_reset_in polarity changed during validation"
}
puts "proc_sys_reset C_EXT_RESET_HIGH=$ext_high, ext_reset_in tied to\
      [get_property CONFIG.CONST_VAL $rst_off]"
save_bd_design

puts "ADDRESS MAP:"
foreach seg [get_bd_addr_segs -of_objects $dspace] {
  puts "  [get_property NAME $seg] [get_property OFFSET $seg] [get_property RANGE $seg]"
}

if {$bdonly} {
  exit
}

set bd_file [get_files ${bd_name}.bd]
make_wrapper -files $bd_file -top
add_files -norecurse [file join [file dirname $bd_file] hdl ${bd_name}_wrapper.v]
set_property top ${bd_name}_wrapper [current_fileset]
update_compile_order -fileset sources_1
generate_target all $bd_file

launch_runs synth_1 -jobs $jobs
wait_on_run synth_1
if {[get_property PROGRESS [get_runs synth_1]] ne "100%"} {
  error "synth_1 failed"
}
launch_runs impl_1 -to_step write_bitstream -jobs $jobs
wait_on_run impl_1
if {[get_property PROGRESS [get_runs impl_1]] ne "100%"} {
  error "impl_1 failed"
}

open_run impl_1
report_utilization -file $out/utilization.txt
report_timing_summary -file $out/timing_summary.txt

set bit [glob -nocomplain $out/proj/${proj_name}.runs/impl_1/*.bit]
file copy -force [lindex $bit 0] $out/zcu102_mbv.bit
write_hw_platform -fixed -force -include_bit -file $out/zcu102_mbv.xsa
write_mem_info -force $out/zcu102_mbv.mmi
puts "BIT: [file normalize $out/zcu102_mbv.bit]"
puts "XSA: [file normalize $out/zcu102_mbv.xsa]"
puts "MMI: [file normalize $out/zcu102_mbv.mmi]"
exit
