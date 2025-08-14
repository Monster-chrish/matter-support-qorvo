/*
 * Copyright (c) 2025, Qorvo Inc
 *
 *   This software is owned by Qorvo Inc
 *   and protected under applicable copyright laws.
 *   It is delivered under the terms of the license
 *   and is intended and supplied for use solely and
 *   exclusively with products manufactured by
 *   Qorvo Inc.
 *
 *
 *   THIS SOFTWARE IS PROVIDED IN AN "AS IS"
 *   CONDITION. NO WARRANTIES, WHETHER EXPRESS,
 *   IMPLIED OR STATUTORY, INCLUDING, BUT NOT
 *   LIMITED TO, IMPLIED WARRANTIES OF
 *   MERCHANTABILITY AND FITNESS FOR A
 *   PARTICULAR PURPOSE APPLY TO THIS SOFTWARE.
 *   QORVO INC. SHALL NOT, IN ANY
 *   CIRCUMSTANCES, BE LIABLE FOR SPECIAL,
 *   INCIDENTAL OR CONSEQUENTIAL DAMAGES,
 *   FOR ANY REASON WHATSOEVER.
 *
 */

#pragma once

/*****************************************************************************
 *                    Includes Definitions
 *****************************************************************************/

#include <memory>
#include <array>
#include "global.h"
#include "qvOta.h"

/*****************************************************************************
 *                    Macro Definitions
 *****************************************************************************/

constexpr size_t SUPPORTED_HEADER_VERSION = 1;
constexpr size_t HASH_SIZE = 32;
constexpr size_t SIGNATURE_SIZE = 256;

/** @macro USE_SKIP_BYTES_FOR_DOWNLOAD */
// Note: enable this when skip bytes should be used (dependant on support from OTA provider on the other side)
#define USE_SKIP_BYTES_FOR_DOWNLOAD 0

/*****************************************************************************
 *                    Enum Definitions
 *****************************************************************************/

/** @enum qvOta_ProtocolType_t */
//@{
#define qvOta_ProtocolTypeInvalid 0x00
#define qvOta_ProtocolTypeMatter  0xF0
#define qvOta_ProtocolTypeZigbee  0xF1
#define qvOta_ProtocolTypeBLE     0xF2
/** @typedef qvOta_ProtocolType_t
    @brief Type of protocol using OTA upgrade.

    @li @c qvOta_ProtocolTypeMatter            OTA upgrade through Matter.
    @li @c qvOta_ProtocolTypeZigbee            OTA upgrade through Zigbee.
    @li @c qvOta_ProtocolTypeBLE               OTA upgrade through BLE.
*/
typedef uint32_t qvOta_ProtocolType_t;
//@}

class OTASubImageProcessor {
public:
    OTASubImageProcessor() = default;
    virtual ~OTASubImageProcessor() = default;

    OTASubImageProcessor(uint32_t otaAreaOffset, uint32_t imageSize)
        : mOtaAreaOffset(otaAreaOffset), mImageSize(imageSize), mWrittenBytes(0) {}

    virtual bool ValidateHeader(const qvOta_SubImageHeader_t imageHeader) = 0;
    virtual void Apply() = 0;
    virtual bool VerifyUpdate(uint32_t newVersion) = 0;
    virtual bool ProcessBlock(const uint8_t* block, size_t blockLen) = 0;

protected:
    uint32_t mOtaAreaOffset;
    uint32_t mImageSize;
    uint32_t mWrittenBytes;
    std::array<uint8_t, HASH_SIZE> mContentHash;
};

class OTAMultiProtocolImpl {
public:
    OTAMultiProtocolImpl() = default;
    virtual ~OTAMultiProtocolImpl() = default;

    // Called before download starts, to prepare resources.
    virtual qvOta_Status_t PrepareDownload()
    {
        qvOta_EraseArea();
        qvOta_StartWrite();
        return qvOta_StatusSuccess;
    }

    virtual qvOta_Status_t Finalize()
    {
        // Finalize the download process, if needed.
        return qvOta_StatusSuccess;
    }

    // Called with the OTA header data.
    virtual qvOta_Status_t ProcessHeader(const qvOta_ImageHeader_t* imageHeader, uint16_t* header_size,
                                         size_t block_size, const uint8_t* header, size_t headerLen) = 0;

    // Called with each block of OTA image data.
    virtual qvOta_Status_t ProcessBlock(uint64_t* downloadedBytes, uint32_t* skipBytes, const uint8_t* block,
                                        size_t blockLen) = 0;

    // Called to apply the downloaded image.
    virtual qvOta_Status_t Apply() = 0;

    // Called to abort the OTA process and clean up.
    virtual qvOta_Status_t Abort()
    {
        // Reset progress info and clean up resources.
        qvOta_ResetProgressInfo();
        return qvOta_StatusSuccess;
    }

protected:
    // Factory method to create a sub-image processor based on the image type (Secure Element, Bootloader, Primary or Secondary app).
    std::unique_ptr<OTASubImageProcessor> mSubImageProcessor;
};

/**
 * @brief Factory function to create an OTA multi-protocol processor instance.
 *
 * Creates and returns a unique pointer to an OTAMultiProtocolImpl-derived object
 * based on the specified OTA protocol type.
 *
 * @param protocolType The OTA protocol type (e.g., Matter, Zigbee, BLE).
 * @return std::unique_ptr<OTAMultiProtocolImpl> A unique pointer to the created processor instance,
 *         or nullptr if the protocol type is not supported.
 */
std::unique_ptr<OTAMultiProtocolImpl> CreateProcessor(qvOta_ProtocolType_t protocolType);
