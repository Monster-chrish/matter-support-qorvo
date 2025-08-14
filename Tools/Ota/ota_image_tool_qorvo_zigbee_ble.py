#!/usr/bin/env python3

"""
Qorvo Zigbee/BLE OTA (Over-the-air update) image utility.

This tool creates OTA images with Zigbee or BLE headers according to the Zigbee specification.
For BLE, it uses the same header structure as Zigbee but with a different file identifier.

Usage examples:

Creating Zigbee OTA image file:
./ota_image_tool_qorvo_zigbee_ble.py create -v 0xDEAD -vn 1 -vs "1.0" --protocol zigbee my-firmware.bin my-firmware.ota

Creating BLE OTA image file:
./ota_image_tool_qorvo_zigbee_ble.py create -v 0xDEAD -vn 1 -vs "1.0" --protocol ble my-firmware.bin my-firmware.ota

Showing OTA image file info:
./ota_image_tool_qorvo_zigbee_ble.py show my-firmware.ota
"""

import argparse
import os
import struct
import sys
from enum import IntEnum

# File identifiers
ZIGBEE_FILE_IDENTIFIER = 0x0BEEF11E
BLE_FILE_IDENTIFIER = 0x9B1EF11E

# Header format: file_identifier, header_version, header_length, field_control,
# manufacturer_code, image_type, file_version, zigbee_stack_version, header_string, total_image_size
ZIGBEE_HEADER_FORMAT = '<IHHHHHIH32sI'
ZIGBEE_HEADER_SIZE = struct.calcsize(ZIGBEE_HEADER_FORMAT)

# Tag format: tag_id (2 bytes), length (4 bytes)
TAG_FORMAT = '<HI'
TAG_SIZE = struct.calcsize(TAG_FORMAT)
TAG_ID = 0x0000

# Buffer size used for file reads
PAYLOAD_BUFFER_SIZE = 16 * 1024


def warn(message: str):
    sys.stderr.write(f'warning: {message}\n')


def error(message: str):
    sys.stderr.write(f'error: {message}\n')
    sys.exit(1)


def validate_header_attributes(args: object):
    """
    Validate attributes to be stored in OTA image header
    """
    if args.vendor_id == 0:
        error('Vendor ID is zero')

    if args.version == 0:
        error('Software version is zero')

    if not args.version_str:
        error('Software version string is empty')


def create_zigbee_ble_header(args: object, payload_size: int, protocol: str) -> bytes:
    """
    Create Zigbee/BLE OTA header
    """
    # Choose file identifier based on protocol
    file_identifier = BLE_FILE_IDENTIFIER if protocol == 'ble' else ZIGBEE_FILE_IDENTIFIER

    # Header version
    header_version = 0x0100  # Version 1.0

    # Header length (without optional fields for now)
    header_length = ZIGBEE_HEADER_SIZE

    # Field control (basic fields only)
    field_control = 0x0000

    # Manufacturer code (vendor ID)
    manufacturer_code = args.vendor_id & 0xFFFF

    # Image type (product ID) - use provided image_type or default to 0x0000
    image_type = getattr(args, 'image_type', 0x0000) & 0xFFFF

    # File version
    file_version = args.version

    # Zigbee stack version (set to 2 for Zigbee 3.0), Also set to 2 for BLE
    zigbee_stack_version = 0x0002

    # Header string (32 bytes, null-terminated)
    header_string = args.version_str.encode('utf-8')[:31]
    header_string = header_string.ljust(32, b'\x00')

    # Total image size (header + tag + payload)
    total_image_size = header_length + TAG_SIZE + payload_size

    # Pack the header
    header = struct.pack(ZIGBEE_HEADER_FORMAT,
                         file_identifier,
                         header_version,
                         header_length,
                         field_control,
                         manufacturer_code,
                         image_type,
                         file_version,
                         zigbee_stack_version,
                         header_string,
                         total_image_size)

    return header


def create_tag(payload_size: int) -> bytes:
    """
    Create tag with ID 0x0000 and payload length
    """
    return struct.pack(TAG_FORMAT, TAG_ID, payload_size)


def generate_image(args: object):
    """
    Generate Zigbee/BLE OTA image
    """
    if len(args.input_files) != 1:
        error('Exactly one input file is required')

    input_file = args.input_files[0]
    output_file = args.output_file

    if not os.path.exists(input_file):
        error(f'Input file does not exist: {input_file}')

    # Get payload size
    payload_size = os.path.getsize(input_file)

    # Determine protocol from context or default to zigbee
    protocol = getattr(args, 'protocol', 'zigbee')

    # Create header
    header = create_zigbee_ble_header(args, payload_size, protocol)

    # Create tag
    tag = create_tag(payload_size)

    # Write output file
    with open(output_file, 'wb') as out_f:
        # Write header
        out_f.write(header)

        # Write tag
        out_f.write(tag)

        # Write payload
        with open(input_file, 'rb') as in_f:
            while True:
                chunk = in_f.read(PAYLOAD_BUFFER_SIZE)
                if not chunk:
                    break
                out_f.write(chunk)

    print(f'Generated {protocol.upper()} OTA image: {output_file}')


def show_header(args: object):
    """
    Show OTA image header information
    """
    image_file = args.image_file

    if not os.path.exists(image_file):
        error(f'Image file does not exist: {image_file}')

    with open(image_file, 'rb') as f:
        # Read header
        header_data = f.read(ZIGBEE_HEADER_SIZE)
        if len(header_data) < ZIGBEE_HEADER_SIZE:
            error('File too small to contain valid header')

        # Unpack header
        (file_identifier, header_version, header_length, field_control,
         manufacturer_code, image_type, file_version, zigbee_stack_version,
         header_string, total_image_size) = struct.unpack(ZIGBEE_HEADER_FORMAT, header_data)

        # Read tag
        tag_data = f.read(TAG_SIZE)
        if len(tag_data) < TAG_SIZE:
            error('File too small to contain valid tag')

        tag_id, tag_length = struct.unpack(TAG_FORMAT, tag_data)

        # Determine protocol
        if file_identifier == BLE_FILE_IDENTIFIER:
            protocol = "BLE"
        elif file_identifier == ZIGBEE_FILE_IDENTIFIER:
            protocol = "Zigbee"
        else:
            protocol = f"Unknown (0x{file_identifier:08X})"

        # Decode header string
        header_string = header_string.rstrip(b'\x00').decode('utf-8', errors='replace')

        print(f'Protocol: {protocol}')
        print(f'File Identifier: 0x{file_identifier:08X}')
        print(f'Header Version: 0x{header_version:04X}')
        print(f'Header Length: {header_length}')
        print(f'Field Control: 0x{field_control:04X}')
        print(f'Manufacturer Code: 0x{manufacturer_code:04X}')
        print(f'Image Type: 0x{image_type:04X}')
        print(f'File Version: 0x{file_version:08X}')
        print(f'Zigbee Stack Version: 0x{zigbee_stack_version:04X}')
        print(f'Header String: {header_string}')
        print(f'Total Image Size: {total_image_size}')
        print(f'Tag ID: 0x{tag_id:04X}')
        print(f'Tag Length: {tag_length}')

        # Verify file size
        actual_size = os.path.getsize(image_file)
        if actual_size != total_image_size:
            warn(f'File size mismatch: header says {total_image_size}, actual {actual_size}')


def remove_header(args: object):
    """
    Remove OTA header from image file
    """
    image_file = args.image_file
    output_file = args.output_file

    if not os.path.exists(image_file):
        error(f'Image file does not exist: {image_file}')

    with open(image_file, 'rb') as in_f:
        # Skip header and tag
        in_f.seek(ZIGBEE_HEADER_SIZE + TAG_SIZE)

        with open(output_file, 'wb') as out_f:
            while True:
                chunk = in_f.read(PAYLOAD_BUFFER_SIZE)
                if not chunk:
                    break
                out_f.write(chunk)

    print(f'Extracted payload to: {output_file}')


def main():
    def any_base_int(s): return int(s, 0)

    parser = argparse.ArgumentParser(
        description='Qorvo Zigbee/BLE OTA (Over-the-air update) image utility', fromfile_prefix_chars='@')
    subcommands = parser.add_subparsers(
        dest='subcommand', title='valid subcommands', required=True)

    create_parser = subcommands.add_parser('create', help='Create OTA image')
    create_parser.add_argument('-v', '--vendor-id', type=any_base_int, required=True,
                               help='Vendor ID')
    create_parser.add_argument('-vn', '--version', type=any_base_int, required=True,
                               help='Software version (numeric)')
    create_parser.add_argument('-vs', '--version-str', required=True,
                               help='Software version (string)')
    create_parser.add_argument('--image-type', type=any_base_int, default=0x0000,
                               help='Image type (product ID)')
    create_parser.add_argument(
        '-rn', '--release-notes', help='Release note URL')
    create_parser.add_argument('--protocol', choices=['zigbee', 'ble'], default='zigbee',
                               help='Protocol type (zigbee or ble)')
    create_parser.add_argument('input_files', nargs='+',
                               help='Path to input image payload file')
    create_parser.add_argument('output_file', help='Path to output image file')

    show_parser = subcommands.add_parser('show', help='Show OTA image info')
    show_parser.add_argument('image_file', help='Path to OTA image file')

    extract_tool = subcommands.add_parser('extract', help='Remove the OTA header from an image file')
    extract_tool.add_argument('image_file', help='Path to OTA image file with header')
    extract_tool.add_argument('output_file', help='Path to put the output file (no header)')

    args = parser.parse_args()

    if args.subcommand == 'create':
        validate_header_attributes(args)
        generate_image(args)
    elif args.subcommand == 'show':
        show_header(args)
    elif args.subcommand == 'extract':
        remove_header(args)


if __name__ == "__main__":
    main()
