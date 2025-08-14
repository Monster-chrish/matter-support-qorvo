#!/usr/bin/env python3

import sys
from intelhex import IntelHex

BOOTLOADER_METADATA_BOOT_ADDRESS_OFFSET = (4)


def gen_bl_metadata(argv):
    output_hex = argv[0]

    argv[1:] = [int(arg, 16) if arg.startswith("0x") else int(arg) for arg in argv[1:]]

    app_address = int(argv[1])
    bootloader_metadata_addr = int(argv[2])

    intel_hex = IntelHex()
    intel_hex.frombytes(app_address.to_bytes(4, 'little'),
                        offset=bootloader_metadata_addr + BOOTLOADER_METADATA_BOOT_ADDRESS_OFFSET)
    intel_hex.tofile(output_hex, format='hex')


if __name__ == "__main__":
    gen_bl_metadata(sys.argv[1:])
