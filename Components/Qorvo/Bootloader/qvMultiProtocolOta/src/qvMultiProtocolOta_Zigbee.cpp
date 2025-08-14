/*
 * Copyright (c) 2025, Qorvo Inc
 *
 * Zigbee OTA top-level implementation and sub-image processors
 *
 * This software is owned by Qorvo Inc
 * and protected under applicable copyright laws.
 * It is delivered under the terms of the license
 * and is intended and supplied for use solely and
 * exclusively with products manufactured by
 * Qorvo Inc.
 *
 *
 * THIS SOFTWARE IS PROVIDED IN AN "AS IS"
 * CONDITION. NO WARRANTIES, WHETHER EXPRESS,
 * IMPLIED OR STATUTORY, INCLUDING, BUT NOT
 * LIMITED TO, IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A
 * PARTICULAR PURPOSE APPLY TO THIS SOFTWARE.
 * QORVO INC. SHALL NOT, IN ANY
 * CIRCUMSTANCES, BE LIABLE FOR SPECIAL,
 * INCIDENTAL OR CONSEQUENTIAL DAMAGES,
 * FOR ANY REASON WHATSOEVER.
 *
 *
 */

/*****************************************************************************
 *                    Includes Definitions
 *****************************************************************************/

#define GP_COMPONENT_ID GP_COMPONENT_ID_QVMULTIPROTOCOLOTA
#define GP_LOCAL_LOG

#include "qvMultiProtocolOta_Zigbee.h"
#include "gpLog.h"

static std::unique_ptr<OTASubImageProcessor> CreateSubImageProcessor(qvOta_ImageType_t imageType,
                                                                     uint32_t otaAreaOffset, uint32_t imageSize)
{
    switch(imageType)
    {
        case qvOta_ImageTypeBootloader:
            return std::make_unique<ZigbeeBLImageProcessor>(otaAreaOffset, imageSize);
        case qvOta_ImageTypeSecureElement:
            return std::make_unique<ZigbeeSEImageProcessor>(otaAreaOffset, imageSize);
        case qvOta_ImageTypePrimaryApplication:
            return std::make_unique<ZigbeePrimaryAPPImageProcessor>(otaAreaOffset, imageSize);
        case qvOta_ImageTypeSecondaryApplication:
            return std::make_unique<ZigbeeSecondaryAPPImageProcessor>(otaAreaOffset, imageSize);
        default:
            GP_LOG_SYSTEM_PRINTF("CreateSubImageProcessor: Wrong image type - %lu", 0, imageType);
            return nullptr;
    }
}

qvOta_Status_t ZigbeeOTAImpl::ProcessHeader(const qvOta_ImageHeader_t* imageHeader, uint16_t* header_size,
                                            size_t block_size, const uint8_t* header, size_t headerLen)
{
    // TODO: Implement Zigbee-specific process header logic
    return qvOta_StatusSuccess;
}

qvOta_Status_t ZigbeeOTAImpl::ProcessBlock(uint64_t* downloadedBytes, uint32_t* skip_bytes, const uint8_t* block,
                                           size_t blockLen)
{
    // TODO: Implement Zigbee-specific process block logic
    return qvOta_StatusSuccess;
}

qvOta_Status_t ZigbeeOTAImpl::Apply()
{
    // TODO: Implement Zigbee-specific apply logic
    return qvOta_StatusSuccess;
}
