/* WolfTpmSsdt.asl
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
 * Foundation, 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
 */

/* TPM 2.0 device for the SMM-hosted fwTPM. CRBA, CRBL and SMIV hold
 * placeholders that WolfTpmAcpi patches with the CRB region and the APM
 * value before installing the table. The CRB start _DSM (TCG PC Client
 * Platform TPM Profile, ACPI start method) raises the SMI. */

DefinitionBlock ("WolfTpmSsdt.aml", "SSDT", 2, "WOLFSL", "WOLFTPM", 1)
{
  Scope (\_SB)
  {
    Device (WTPM)
    {
      Name (_HID, "MSFT0101")
      Name (_CID, "MSFT0101")
      Name (_UID, 1)
      Name (CRBA, 0x5A5A0001)
      Name (CRBL, 0x5A5A0002)
      Name (SMIV, 0xA6)

      OperationRegion (SMIP, SystemIO, 0xB2, 1)
      Field (SMIP, ByteAcc, NoLock, Preserve)
      {
        APMC, 8
      }

      Method (_STA, 0)
      {
        Return (0x0F)
      }

      Method (_CRS, 0, Serialized)
      {
        Name (RBUF, ResourceTemplate ()
        {
          Memory32Fixed (ReadWrite, 0x00000000, 0x00000000, MEM0)
        })
        CreateDWordField (RBUF, MEM0._BAS, BASE)
        CreateDWordField (RBUF, MEM0._LEN, LENG)
        Store (CRBA, BASE)
        Store (CRBL, LENG)
        Return (RBUF)
      }

      Method (_DSM, 4, Serialized)
      {
        If (LEqual (Arg0, ToUUID ("6bbf6cab-5463-4714-b7cd-f0203c0368d4")))
        {
          If (LEqual (Arg2, 0))
          {
            Return (Buffer (1) { 0x03 })
          }
          If (LEqual (Arg2, 1))
          {
            Store (SMIV, APMC)
            Return (0)
          }
        }
        Return (Buffer (1) { 0x00 })
      }
    }
  }
}
