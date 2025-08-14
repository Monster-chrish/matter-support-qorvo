#!/usr/bin/env python3

import argparse
import getpass
import sys
import os
import logging
import re
import shutil
import subprocess
import xml.etree.ElementTree as ET
from intelhex import IntelHex
from dataclasses import dataclass
from typing import Tuple, Optional

from ota_multi_image_tool import pack_images

DESCRIPTION = """\
Bundle input hex files into Matter ota image
"""


@dataclass
class BundleOtaImageArguments:
    """helper to enforce type checking on argparse output"""
    chip_config_header: str
    qorvo_config_header: str
    factory_data_config: str
    se_image_file: str
    bl_image_file: str
    chip_root: str
    input_file: str
    out_file: str
    version: int
    min_version: int
    max_version: int
    version_str: str
    test_update_image: bool
    vendor_id: str
    product_id: str
    image_type: Optional[int]
    header_version: int
    secondary_input_file: str
    pem_file_path: str
    pem_password: str
    developer_key: str
    get_hash: bool
    inject_signature: str
    inject_signature_format: str
    matter: bool
    ble: bool
    zigbee: bool


def parse_command_line_arguments() -> BundleOtaImageArguments:
    """Parse command-line arguments"""
    def any_base_int(string):
        return int(string, 0)

    parser = argparse.ArgumentParser(description=DESCRIPTION)

    parser.add_argument("--chip_config_header",
                        help="path to Matter config header file (Matter protocol only)", default="")
    parser.add_argument("--qorvo_config_header",
                        help="path to Qorvo config header file (Zigbee/BLE protocol only)", default="")
    parser.add_argument("--factory_data_config", default="",
                        help="path to application factory data configuration file (Matter protocol only)")
    parser.add_argument("--se_image_file", default="",
                        help="path to SE OTA signed image file")
    parser.add_argument("--bl_image_file", default="",
                        help="path to Bootloader OTA signed image file")
    parser.add_argument('-vn', '--version', type=any_base_int, help='Software version (numeric)', default=None)
    parser.add_argument('-mi', '--min_version', type=any_base_int,
                        help='Minimum applicable DUT software version for OTA image (numeric)', default=None)
    parser.add_argument('-ma', '--max_version', type=any_base_int,
                        help='Maximum applicable DUT software version for OTA image (numeric)', default=None)
    parser.add_argument('-vs', '--version_str', help='Software version (string)', default=None)
    parser.add_argument('-tui', '--test_update_image', action='store_true',
                        help='Extract incremented versions for OTA update test', default=False)
    parser.add_argument('-vid', '--vendor_id', help='Vendor ID (string)', default=None)
    parser.add_argument('-pid', '--product_id', help='Product ID (string)', default=None)
    parser.add_argument('--image-type', type=any_base_int,
                        help='Image type for Zigbee/BLE protocols (numeric)', default=None)
    parser.add_argument('--header_version', type=any_base_int, help='Qorvo Image Header version (numeric)', default=1)
    parser.add_argument("--secondary_input_file",
                        help="Path to input file for secondary application to format to Matter OTA fileformat")
    parser.add_argument('--pem_file_path', help='PEM file path (string)', default=None)
    parser.add_argument('--pem_password', help='PEM file password (string)', default=None)
    parser.add_argument('--developer-key', help='Path to the developer private key', default=None)
    parser.add_argument("--get_hash",
                        help="Get a SHA256 hash (in binary format) of the OTA header to sign externally",
                        action='store_true')
    parser.add_argument("--inject_signature", type=str, help="Inject a signature into the OTA header")
    parser.add_argument("--inject_signature_format", type=str, choices=["raw", "asn1"], default="asn1",
                        help="The format of the signature to inject (defaults to ASN.1)")

    # Protocol selection arguments
    protocolArgGroup = parser.add_argument_group('protocol selection')
    protocolArgGroup.add_argument("--matter",
                                  help="Generate Matter OTA image",
                                  default=False,
                                  action='store_true')
    protocolArgGroup.add_argument("--ble",
                                  help="Generate BLE OTA image",
                                  default=False,
                                  action='store_true')
    protocolArgGroup.add_argument("--zigbee",
                                  help="Generate Zigbee OTA image",
                                  default=False,
                                  action='store_true')

    parser.add_argument("--chip_root",
                        help="Path to root Matter directory (Matter protocol only)", required=False)

    requiredArgGroup = parser.add_argument_group('required arguments')
    requiredArgGroup.add_argument("--out_file",
                                  help="Path to output file (.ota file)", required=True)
    requiredArgGroup.add_argument("--input_file",
                                  help="Path to input file to format to Matter OTA fileformat", required=True)

    logging.info(f"{sys.argv[0]} -> provided args : {sys.argv[1:]}")
    args = parser.parse_args()

    if args.developer_key and args.inject_signature:
        raise ValueError("Cannot use both --developer_key and --inject-signature options simultaneously.")

    # Validate that at least one protocol is specified (unless called from generate_ota_img.py)
    if not (args.matter or args.ble or args.zigbee):
        # If no protocols are specified, default to Matter for backward compatibility
        args.matter = True

    # Protocol-specific argument validation
    matter_only = args.matter and not (args.ble or args.zigbee)
    zigbee_ble_only = (args.ble or args.zigbee) and not args.matter
    mixed_protocols = args.matter and (args.ble or args.zigbee)

    # Validate Matter-specific arguments
    if args.matter:
        # When Matter is enabled, chip_root is required
        if not args.chip_root:
            parser.error("For Matter protocol: --chip_root is required")

        # When Matter is enabled, validate chip_config_header vs version/version_str
        if not args.chip_config_header and not (args.version and args.version_str):
            parser.error("For Matter protocol: either --chip_config_header must be set, "
                         "or both --version and --version_str must be set")

        # When Matter is enabled, validate factory_data_config vs vendor_id/product_id
        if not args.factory_data_config and not (args.vendor_id and args.product_id):
            parser.error("For Matter protocol: either --factory_data_config must be set, "
                         "or both --vendor_id and --product_id must be set")

    # Validate Zigbee/BLE-specific arguments
    if zigbee_ble_only:
        # For Zigbee/BLE only, chip_root is not valid
        if args.chip_root:
            parser.error("--chip_root is not valid for Zigbee/BLE protocols")

        # For Zigbee/BLE only, chip_config_header is not valid
        if args.chip_config_header:
            parser.error("--chip_config_header is not valid for Zigbee/BLE protocols")

        # For Zigbee/BLE only, validate qorvo_config_header vs version/version_str
        if not args.qorvo_config_header and not (args.version and args.version_str):
            parser.error("For Zigbee/BLE protocols: either --qorvo_config_header must be set, "
                         "or both --version and --version_str must be set")

        # For Zigbee/BLE only, factory_data_config can be used, but if not set, image_type is mandatory
        if not args.factory_data_config and getattr(args, 'image_type', None) is None:
            parser.error("For Zigbee/BLE protocols: either --factory_data_config must be set, "
                         "or --image-type must be provided")

        # For Zigbee/BLE only, vendor_id is mandatory
        if not args.vendor_id:
            parser.error("For Zigbee/BLE protocols: --vendor_id is mandatory")

    # Handle mixed protocols - apply precedence rules
    if mixed_protocols:
        # When both Matter and Zigbee/BLE are set:
        # - If chip_config_header is set, it takes precedence for version info
        # - If qorvo_config_header is set, it can be used for Zigbee/BLE version info
        # - For Zigbee/BLE files, vendor_id is ALWAYS mandatory from command line argument

        # Validate version requirements for mixed protocols
        has_chip_config = bool(args.chip_config_header)
        has_qorvo_config = bool(args.qorvo_config_header)
        has_version_args = bool(args.version and args.version_str)

        if not (has_chip_config or has_qorvo_config or has_version_args):
            parser.error("For mixed protocols: either --chip_config_header, --qorvo_config_header, "
                         "or both --version and --version_str must be set")

        # For mixed protocols, vendor_id is ALWAYS mandatory for Zigbee/BLE OTA generation
        if not args.vendor_id:
            parser.error("For mixed protocols: --vendor_id is mandatory for generating Zigbee/BLE OTA files")

    return BundleOtaImageArguments(**vars(args))


def run_script(command: str):
    """ run a python script using the current interpreter """
    assert command != ""
    logging.info(f"{command}")
    subprocess.check_output(f"{sys.executable} {command}", shell=True)


def extract_vid_and_pid(factory_data_config: str) -> Tuple[str, str]:
    """ Determine the product-id and vendor-id from the factory data config
    """
    product_id = None
    vendor_id = None

    if not os.path.isfile(factory_data_config):
        logging.warning(f"Unable to find file factory_data_config {factory_data_config} to readout product info", )
        return (product_id, vendor_id)

    with open(factory_data_config, 'r', encoding='utf-8') as fd_fact_data:
        for line in fd_fact_data.readlines():
            if "--vendor-id" in line:
                vendor_id = line.split("=")[1].strip("\n")
            if "--product-id" in line:
                product_id = line.split("=")[1].strip("\n")

    return (vendor_id, product_id)


def extract_versions(chip_config_header: str, test_update_image: bool) -> Tuple[str, str, str, str]:
    """ Determine version number/version string from a CHIP project's headers
    """
    version_number = None
    version_str = None

    if not os.path.isfile(chip_config_header):
        logging.warning(f"Unable to find file chip_config_header: {chip_config_header} to readout version info")
        return (version_number, version_str)

    with open(chip_config_header, 'r', encoding='utf-8') as config_file:
        lines = config_file.read()

        # Define the pattern based on the value of use_first_string
        version_pattern = r"#define CHIP_DEVICE_CONFIG_DEVICE_SOFTWARE_VERSION\s+(0x[0-9a-fA-F]+)"
        version_string_pattern = r"#define CHIP_DEVICE_CONFIG_DEVICE_SOFTWARE_VERSION_STRING\s+\"([^\"]+)"

        # Use re.search to find the matching patterns
        result = []
        for regex in (version_pattern, version_string_pattern):
            matches = re.findall(regex, lines)
            if len(matches) == 2:
                # Extract the version based on the matching group - first one (0) for normal image, second one (1) for OTA image
                result.append(matches[1 if test_update_image else 0])
            else:
                logging.error("CHIPProjectConfig.h file not properly structured (wrong version defines) - "
                              "need two versions, one for normal, one for OTA upgrade image")
                return ()

        # Extract min and max applicable versions (if defined)
        min_version_pattern = r"#define CHIP_DEVICE_CONFIG_MIN_APPLICABLE_SOFTWARE_VERSION\s+(0x[0-9a-fA-F]+)"
        max_version_pattern = r"#define CHIP_DEVICE_CONFIG_MAX_APPLICABLE_SOFTWARE_VERSION\s+(0x[0-9a-fA-F]+)"
        min_version_matches = re.findall(min_version_pattern, lines)
        max_version_matches = re.findall(max_version_pattern, lines)

        if len(min_version_matches) == 1:
            result.append(min_version_matches[0])
        else:
            result.append(None)
        if len(max_version_matches) == 1:
            result.append(max_version_matches[0])
        else:
            result.append(None)

    return tuple(result)


def extract_qorvo_versions(qorvo_config_header: str) -> Tuple[str, str]:
    """
    Extract version number and version string from Qorvo config header file.

    Args:
        qorvo_config_header: Path to the Qorvo config header file

    Returns:
        Tuple of (version_number, version_string)
        Example: ("0x2010001", "2.1.0.1")
    """
    if not os.path.isfile(qorvo_config_header):
        raise ValueError(f"Unable to find Qorvo config header file: {qorvo_config_header}")

    with open(qorvo_config_header, 'r', encoding='utf-8') as config_file:
        content = config_file.read()

        # Look for GP_VERSIONINFO_GLOBAL_VERSION_OVERWRITE definition
        # Format: #define GP_VERSIONINFO_GLOBAL_VERSION_OVERWRITE                   2,1,0,1
        pattern = r"#define\s+GP_VERSIONINFO_GLOBAL_VERSION_OVERWRITE\s+(\d+),(\d+),(\d+),(\d+)"
        match = re.search(pattern, content)

        if not match:
            raise ValueError(f"Could not find GP_VERSIONINFO_GLOBAL_VERSION_OVERWRITE in {qorvo_config_header}")

        # Extract version components
        major, minor, patch, build = match.groups()
        major, minor, patch, build = int(major), int(minor), int(patch), int(build)

        # Create version number: major.minor.patch.build -> 0xMMmmppbb
        # For 2.1.0.1 -> 0x02010001
        version_number = (major << 24) | (minor << 16) | (patch << 8) | build

        # Create version string
        version_string = f"{major}.{minor}.{patch}.{build}"

        return f"0x{version_number:08X}", version_string


def extract_image_type_from_factory_xml(factory_data_config: str) -> str:
    """
    Extract image-type from factory data XML configuration file.

    Args:
        factory_data_config: Path to the Zigbee factory data XML configuration file

    Returns:
        Image type as hex string (e.g., "0x0001")

    Raises:
        ValueError: If file not found or image-type not found in XML
    """
    if not os.path.isfile(factory_data_config):
        raise ValueError(f"Factory data config file not found: {factory_data_config}")

    try:
        tree = ET.parse(factory_data_config)
        root = tree.getroot()

        # Look for image-type element
        image_type_element = root.find('.//image-type')
        if image_type_element is None:
            raise ValueError(f"image-type is not part of the factory block in {factory_data_config}. "
                             "Either set --image-type argument or correct the factory block path.")

        image_type_value = image_type_element.text
        if image_type_value is None:
            raise ValueError(f"image-type element is empty in {factory_data_config}")

        # Convert to hex format if it's not already
        if image_type_value.startswith('0x'):
            return image_type_value
        else:
            return f"0x{int(image_type_value):04X}"

    except ET.ParseError as e:
        raise ValueError(f"Failed to parse XML file {factory_data_config}: {e}")


def determine_example_project_config_header(args: BundleOtaImageArguments):
    """ Determine the CHIPProjectConfig.h path of a matter-sourcetree based example application."""
    if 'lighting' in args.input_file:
        project_name = 'lighting-app'
    elif 'lock' in args.input_file:
        project_name = 'lock-app'
    elif 'persistent' in args.input_file:
        project_name = 'persistent-storage'
    elif 'shell' in args.input_file:
        project_name = 'shell'
    elif 'light-switch' in args.input_file:
        project_name = 'light-switch-app'
    elif 'thermostat' in args.input_file:
        project_name = 'thermostat'
    elif 'contact-sensor' in args.input_file:
        project_name = 'contact-sensor-app'
    elif 'occupancy-sensor' in args.input_file:
        project_name = 'occupancy-sensor-app'
    else:
        raise ValueError(f"Unable to deduce which example project {args.input_file} belongs to!")

    return f"{args.chip_root}/examples/{project_name}/qpg/include/CHIPProjectConfig.h"


def determine_product_values(args: BundleOtaImageArguments) -> Tuple[str, str]:
    """ Decide which Vendor ID, Product ID the user wants to use for Matter protocol
    """
    vendor_id = None
    product_id = None

    # For Matter protocol or when factory_data_config is provided, extract from config file
    if args.factory_data_config:
        used_factory_data_config = args.factory_data_config
        (vendor_id, product_id) = extract_vid_and_pid(used_factory_data_config)

    # Override with command line arguments if provided
    if args.vendor_id:
        if args.factory_data_config:
            logging.warning(f"Vendor ID from {args.factory_data_config} overruled by argument of {__file__}")
        vendor_id = args.vendor_id

    if args.product_id:
        if args.factory_data_config:
            logging.warning(f"Product ID from {args.factory_data_config} overruled by argument of {__file__}")
        product_id = args.product_id

    # Validate required values based on protocol
    zigbee_ble_only = (args.ble or args.zigbee) and not args.matter

    if vendor_id is None:
        config_source = args.factory_data_config if args.factory_data_config else "command line arguments"
        raise ValueError(f"No Vendor ID provided as argument to {__file__} or found in {config_source}")

    if product_id is None and not zigbee_ble_only:
        # Product ID is only required for Matter protocol (not for BLE/Zigbee only)
        config_source = args.factory_data_config if args.factory_data_config else "command line arguments"
        raise ValueError(f"No Product ID provided as argument to {__file__} or found in {config_source}")

    logging.info(f"Found Vendor ID:{vendor_id} Product ID:{product_id}")

    return (vendor_id, product_id)


def determine_protocol_specific_vendor_ids(args: BundleOtaImageArguments) -> Tuple[str, str]:
    """ Determine vendor IDs for Matter and Zigbee/BLE protocols separately in mixed protocol scenarios

    Returns:
        Tuple of (matter_vendor_id, zigbee_ble_vendor_id)
    """
    mixed_protocols = args.matter and (args.ble or args.zigbee)

    if not mixed_protocols:
        # Not mixed protocols, use the same vendor ID for all
        vendor_id, _ = determine_product_values(args)
        return (vendor_id, vendor_id)

    # Mixed protocols: determine vendor IDs separately
    matter_vendor_id = None
    zigbee_ble_vendor_id = None

    # For Matter: use factory_data_config if available, otherwise command line vendor_id
    if args.factory_data_config:
        matter_vendor_id, _ = extract_vid_and_pid(args.factory_data_config)
        logging.info(f"Using vendor ID from factory_data_config for Matter: {matter_vendor_id}")

    if matter_vendor_id is None and args.vendor_id:
        matter_vendor_id = args.vendor_id
        logging.info(f"Using vendor ID from command line for Matter: {matter_vendor_id}")

    # For Zigbee/BLE: ALWAYS use command line vendor_id
    if args.vendor_id:
        zigbee_ble_vendor_id = args.vendor_id
        logging.info(f"Using vendor ID from command line for Zigbee/BLE: {zigbee_ble_vendor_id}")
    else:
        raise ValueError("For mixed protocols: --vendor_id is mandatory for generating Zigbee/BLE OTA files")

    if matter_vendor_id is None:
        raise ValueError("No vendor ID available for Matter protocol in mixed protocol scenario")

    return (matter_vendor_id, zigbee_ble_vendor_id)


def determine_version_values(args: BundleOtaImageArguments) -> Tuple[str, str]:
    """ Decide which Version number and string the user wants to use
    """
    version = None
    version_str = None
    min_version = None
    max_version = None

    # Determine protocol context
    zigbee_ble_only = (args.ble or args.zigbee) and not args.matter
    mixed_protocols = args.matter and (args.ble or args.zigbee)

    # For Matter protocol or when chip_config_header is provided, extract from config file
    if args.chip_config_header:
        used_chip_config_header = args.chip_config_header
        (version, version_str, min_version, max_version) = extract_versions(used_chip_config_header,
                                                                            args.test_update_image)
    elif args.matter and not zigbee_ble_only:
        # Matter protocol without explicit chip_config_header - try to determine it
        used_chip_config_header = determine_example_project_config_header(args)
        (version, version_str, min_version, max_version) = extract_versions(used_chip_config_header,
                                                                            args.test_update_image)

    # For Zigbee/BLE or when qorvo_config_header is provided, extract from Qorvo config file
    if args.qorvo_config_header and not args.chip_config_header:
        # Only use Qorvo config if chip config is not available (to avoid conflicts)
        (qorvo_version, qorvo_version_str) = extract_qorvo_versions(args.qorvo_config_header)
        version = qorvo_version
        version_str = qorvo_version_str

    # Override with command line arguments if provided
    if args.version:
        # Only override if we're NOT in a mixed protocol scenario with chip_config_header
        if not (mixed_protocols and args.chip_config_header):
            if args.chip_config_header or args.qorvo_config_header or (args.matter and not zigbee_ble_only):
                config_header = args.chip_config_header or args.qorvo_config_header or "determined chip config header"
                logging.warning(f"Version from {config_header} overruled by argument of {__file__}")
            version = args.version

    if args.version_str:
        # Only override if we're NOT in a mixed protocol scenario with chip_config_header
        if not (mixed_protocols and args.chip_config_header):
            if args.chip_config_header or args.qorvo_config_header or (args.matter and not zigbee_ble_only):
                config_header = args.chip_config_header or args.qorvo_config_header or "determined chip config header"
                logging.warning(f"Version string from {config_header} overruled by argument of {__file__}")
            version_str = args.version_str

    if args.min_version:
        if min_version:
            config_header = args.chip_config_header or "determined chip config header"
            logging.warning(
                f"Minimum applicable software version from {config_header} overruled by argument of {__file__}")
        min_version = args.min_version

    if args.max_version:
        if max_version:
            config_header = args.chip_config_header or "determined chip config header"
            logging.warning(
                f"Maximum applicable software version from {config_header} overruled by argument of {__file__}")
        max_version = args.max_version

    # Validate required values
    if version is None:
        config_source = "command line arguments"
        if args.chip_config_header:
            config_source = f"chip config header {args.chip_config_header}"
        elif args.qorvo_config_header:
            config_source = f"qorvo config header {args.qorvo_config_header}"
        elif args.matter and not zigbee_ble_only:
            config_source = "determined chip config header"
        raise ValueError(f"No SW version provided as argument to {__file__} or found in {config_source}")

    if version_str is None:
        config_source = "command line arguments"
        if args.chip_config_header:
            config_source = f"chip config header {args.chip_config_header}"
        elif args.qorvo_config_header:
            config_source = f"qorvo config header {args.qorvo_config_header}"
        elif args.matter and not zigbee_ble_only:
            config_source = "determined chip config header"
        raise ValueError(f"No SW version string provided as argument to {__file__} or found in {config_source}")

    logging.info(f"Found Version:{version} Version str:{version_str}")

    return (version, version_str, min_version, max_version)


def determine_image_type_value(args: BundleOtaImageArguments) -> str:
    """
    Determine the image type value to use for Zigbee/BLE protocols.

    Args:
        args: Parsed command line arguments

    Returns:
        Image type as hex string (e.g., "0x0001")

    Raises:
        ValueError: If neither factory_data_config nor image_type is provided
    """
    # Check if factory_data_config is provided and extract image type from XML
    if args.factory_data_config:
        try:
            return extract_image_type_from_factory_xml(args.factory_data_config)
        except ValueError as e:
            # If extraction fails, check if image_type argument is provided as fallback
            if hasattr(args, 'image_type') and args.image_type is not None:
                logging.warning(f"Failed to extract image-type from factory config: {e}")
                logging.warning(f"Using image_type argument value: 0x{args.image_type:04X}")
                return f"0x{args.image_type:04X}"
            else:
                raise e

    # If factory_data_config is not provided, use image_type argument
    if hasattr(args, 'image_type') and args.image_type is not None:
        return f"0x{args.image_type:04X}"

    # Neither factory_data_config nor image_type provided
    raise ValueError("For Zigbee/BLE protocols: either --factory_data_config must be set with valid image-type, "
                     "or --image-type must be provided")


def create_ota_package(args: BundleOtaImageArguments):
    """Package together hex files for SE, bootloader and applications and sign with Qorvo OTA package header"""
    input_base_path = os.path.splitext(args.input_file)[0]
    ota_package_path = f"{input_base_path}.ota.package"
    pack_images(app_input_file=args.input_file, se_input_file=args.se_image_file, bl_input_file=args.bl_image_file, header_version=args.header_version,
                key=args.pem_file_path, password=args.pem_password, developer_key=args.developer_key, get_hash=args.get_hash, inject_signature=args.inject_signature,
                inject_signature_format=args.inject_signature_format, output=args.out_file if args.get_hash else ota_package_path, secondary_input_file=args.secondary_input_file)
    return ota_package_path


def main():
    """ Main """

    logging.basicConfig(level=logging.INFO)

    args = parse_command_line_arguments()

    # Pack application + bootloader + se in OTA package
    ota_package_path = create_ota_package(args)

    # If only the hash is requested, we can stop here
    if args.get_hash:
        logging.info(f"Written hash to OTA header hash to: {args.out_file}")
        return

    # Parse Product values from application factory data config or CLI args
    (vendor_id, product_id) = determine_product_values(args)

    # Determine protocol-specific vendor IDs for mixed protocol scenarios
    (matter_vendor_id, zigbee_ble_vendor_id) = determine_protocol_specific_vendor_ids(args)

    # Parse version values from application ProjectConfig header or CLI args
    (version, version_str, min_version, max_version) = determine_version_values(args)

    # Determine image type for Zigbee/BLE protocols if needed
    image_type = None
    if args.zigbee or args.ble:
        try:
            image_type = determine_image_type_value(args)
            logging.info(f"Using image type: {image_type}")
        except ValueError as e:
            logging.error(f"Error determining image type: {e}")
            sys.exit(1)

    # Generate OTA files for each selected protocol
    output_base = os.path.splitext(args.out_file)[0]

    if args.matter:
        # Matter header wrapping - includes product_id
        matter_output = f"{output_base}.ota.matter"
        matter_tool_args = f"create -v {matter_vendor_id}"
        if product_id is not None:
            matter_tool_args += f" -p {product_id}"
        matter_tool_args += f" -vn {version} -vs {version_str}"
        if min_version:
            matter_tool_args += f" -mi {min_version}"
        if max_version:
            matter_tool_args += f" -ma {max_version}"
        matter_tool_args += " -da sha256"

        run_script(f"{args.chip_root}/src/app/ota_image_tool.py {matter_tool_args} {ota_package_path} {matter_output}")
        logging.info(f"Generated Matter OTA file: {matter_output}")

    if args.zigbee:
        # Zigbee header wrapping - excludes product_id, min_version, max_version, and digest algorithm
        zigbee_output = f"{output_base}.ota.zigbee"
        script_path = os.path.dirname(__file__)
        zigbee_ble_tool_path = os.path.join(script_path, "ota_image_tool_qorvo_zigbee_ble.py")

        # Use protocol-specific vendor ID for Zigbee
        zigbee_version = version
        zigbee_version_str = version_str

        # Log vendor ID source in mixed protocol scenario
        mixed_protocols = args.matter and args.zigbee
        if mixed_protocols:
            logging.info(f"Using command line vendor ID for Zigbee: {zigbee_ble_vendor_id}")

        # Build tool arguments - always use protocol-specific vendor ID
        zigbee_tool_args = f"create -v {zigbee_ble_vendor_id} -vn {zigbee_version} -vs {zigbee_version_str} --image-type {image_type} --protocol zigbee"

        run_script(f"{zigbee_ble_tool_path} {zigbee_tool_args} {ota_package_path} {zigbee_output}")
        logging.info(f"Generated Zigbee OTA file: {zigbee_output}")

    if args.ble:
        # BLE header wrapping - excludes product_id, min_version, max_version, and digest algorithm
        ble_output = f"{output_base}.gatt.ota"
        script_path = os.path.dirname(__file__)
        zigbee_ble_tool_path = os.path.join(script_path, "ota_image_tool_qorvo_zigbee_ble.py")

        # Use protocol-specific vendor ID for BLE
        ble_version = version
        ble_version_str = version_str

        # Log vendor ID source in mixed protocol scenario
        mixed_protocols = args.matter and args.ble
        if mixed_protocols:
            logging.info(f"Using command line vendor ID for BLE: {zigbee_ble_vendor_id}")

        # Build tool arguments - always use protocol-specific vendor ID
        ble_tool_args = f"create -v {zigbee_ble_vendor_id} -vn {ble_version} -vs {ble_version_str} --image-type {image_type} --protocol ble"

        run_script(f"{zigbee_ble_tool_path} {ble_tool_args} {ota_package_path} {ble_output}")
        logging.info(f"Generated BLE OTA file: {ble_output}")


if __name__ == "__main__":
    main()
