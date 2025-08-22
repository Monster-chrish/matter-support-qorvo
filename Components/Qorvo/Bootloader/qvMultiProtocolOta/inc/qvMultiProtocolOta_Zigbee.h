/*
 *   Copyright (c) 2025, Qorvo Inc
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

#include <cstdint>
#include <malloc.h>
#include "qvOta.h"
#include "gpLog.h"
#include "qvMultiProtocolOta.h"

/*****************************************************************************
 *                    Macro Definitions
 *****************************************************************************/

// Zigbee OTA top-level implementation class
class ZigbeeOTAImpl : public OTAMultiProtocolImpl {
    public:
        ZigbeeOTAImpl() = default;
        ~ZigbeeOTAImpl() override
        {
            if(m_pQorvoHeader)
            {
                free(m_pQorvoHeader);
                m_pQorvoHeader = NULL;
            }
            qvOta_ResetProgressInfo();
            mSubImageProcessor.reset();
        }

        qvOta_Status_t ProcessHeader(const qvOta_ImageHeader_t* imageHeader, uint16_t* header_size, size_t block_size,
                                    const uint8_t* header, size_t headerLen) override;
        qvOta_Status_t ProcessBlock(uint64_t* downloadedBytes, uint32_t* skipBytes, const uint8_t* block,
                                    size_t blockLen) override;
        qvOta_Status_t Apply() override;

    protected:
        // Pointer to the Qorvo OTA image header - construct header from multiple blocks in this area
        unsigned char *m_pQorvoHeader = NULL;
        // Hold actual data copied into the Qorvo OTA header memory area
        unsigned int m_nQorvoHeaderData = 0;
        // Size of the Qorvo OTA header memory area
        unsigned int m_nQorvoHeaderSize = 0;
};

// Zigbee OTA sub-image processor base class
// This class is responsible for processing the OTA image blocks and applying the updates.
class OTAZigbeeSubImageProcessor : public OTASubImageProcessor {
    public:
        virtual ~OTAZigbeeSubImageProcessor() = default;

        OTAZigbeeSubImageProcessor(uint32_t otaAreaOffset, uint32_t imageSize)
            : mOtaAreaOffset(otaAreaOffset), mImageSize(imageSize), mWrittenBytes(0)
        {
        }

        virtual bool ValidateHeader(const qvOta_SubImageHeader_t imageHeader) = 0;
        virtual void Apply() = 0;
        virtual bool VerifyUpdate(uint32_t newVersion) = 0;

        bool ProcessBlock(const uint8_t* block, size_t blockLen)
        {
            // The block might contain data for the next image, we need to just flash until
            // the declared image size
            uint16_t bytesToWrite = blockLen;
            if(mWrittenBytes + bytesToWrite > mImageSize)
            {
                bytesToWrite = static_cast<std::uint16_t>(mImageSize - mWrittenBytes);
            }

            GP_LOG_SYSTEM_PRINTF("Q: HandleProcessBlock written: %" PRIu32 ", to write: %u", 0, mWrittenBytes,
                                bytesToWrite);

            qvOta_Status_t status = qvOta_WriteChunk(mWrittenBytes, bytesToWrite, const_cast<uint8_t*>(block));
            if(status != qvOta_StatusSuccess)
            {
                GP_LOG_SYSTEM_PRINTF("Flash write failed", 0);
                return false;
            }

            mWrittenBytes += bytesToWrite;

            if(mWrittenBytes >= mImageSize)
            {
                // Check hash on content
                if(true == qvOta_VerifyContentHash())
                {
                    qvOta_SetImageState(qvOta_PendingApply);
                    Apply();
                }
                else
                {
                    // Invalid content downloaded
                    GP_LOG_SYSTEM_PRINTF("Failed content hash verification", 0);
                    return false;
                }
            }

            return true;
        }

    protected:
        uint32_t mOtaAreaOffset;
        uint32_t mImageSize;
        uint32_t mWrittenBytes;
        std::array<uint8_t, HASH_SIZE> mContentHash;
};

class ZigbeeBLImageProcessor : public OTAZigbeeSubImageProcessor {
    public:
        ZigbeeBLImageProcessor(uint32_t otaAreaOffset, uint32_t imageSize) : OTAZigbeeSubImageProcessor(otaAreaOffset, imageSize)
        {
        }

        bool ValidateHeader(const qvOta_SubImageHeader_t imageHeader) override
        {
            uint32_t actualVersion;
            uint32_t changelistSpecifier;

            // Compare image version with the current one - should be greater, otherwise we skip it
            if(true == qvOta_GetBootloaderVersion(&actualVersion, &changelistSpecifier, nullptr))
            {
                GP_LOG_SYSTEM_PRINTF("BL hdr validation: actual version: 0x%lx / image version: 0x%lx", 0, actualVersion,
                                    imageHeader.imageVersion);
                return (imageHeader.imageVersion > actualVersion);
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("BL version retrieval failed", 0);
                return false;
            }
        }

        void Apply() override
        {
            GP_LOG_SYSTEM_PRINTF("BL Apply", 0);
            if(qvOta_StatusSuccess == qvOta_SetPendingBootloader())
            {
                qvOta_Reset();
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("failed to set BL pending!", 0);
            }
        }

        bool VerifyUpdate(uint32_t newVersion) override
        {
            uint32_t actualVersion;
            uint32_t changelistSpecifier;

            if(true == qvOta_GetBootloaderVersion(&actualVersion, &changelistSpecifier, nullptr))
            {
                GP_LOG_SYSTEM_PRINTF("BL hdr validation: actual version: 0x%lx / image version: 0x%lx", 0, actualVersion,
                                    newVersion);
                return (newVersion == actualVersion);
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("BL version retrieval failed", 0);
                return false;
            }
        }
};

class ZigbeeSEImageProcessor : public OTAZigbeeSubImageProcessor {
    public:
        ZigbeeSEImageProcessor(uint32_t otaAreaOffset, uint32_t imageSize) : OTAZigbeeSubImageProcessor(otaAreaOffset, imageSize)
        {
        }

        bool ValidateHeader(const qvOta_SubImageHeader_t imageHeader) override
        {
            uint32_t actualVersion;

            // Compare image version with the current one - should be greater, otherwise we skip it
            if(true == qvOta_GetSecureElementVersion(&actualVersion))
            {
                GP_LOG_SYSTEM_PRINTF("SE hdr validation: actual version: 0x%lx / image version: 0x%lx", 0, actualVersion,
                                    imageHeader.imageVersion);
                return (imageHeader.imageVersion > actualVersion);
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("failed to retrieve running SE version!", 0);
                return false;
            }
        }

        void Apply() override
        {
            GP_LOG_SYSTEM_PRINTF("SE Apply", 0);
            if(qvOta_StatusSuccess == qvOta_SetPendingSecureElement())
            {
                qvOta_Reset();
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("failed to set SE pending!", 0);
            }
        }

        bool VerifyUpdate(uint32_t newVersion) override
        {
            uint32_t actualVersion;

            if(true == qvOta_GetSecureElementVersion(&actualVersion))
            {
                GP_LOG_SYSTEM_PRINTF("SE hdr validation: actual version: 0x%lx / image version: 0x%lx", 0, actualVersion,
                                    newVersion);
                return (newVersion == actualVersion);
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("failed to retrieve running SE version", 0);
                return false;
            }
        }
};

class ZigbeePrimaryAPPImageProcessor : public OTAZigbeeSubImageProcessor {
    public:
        ZigbeePrimaryAPPImageProcessor(uint32_t otaAreaOffset, uint32_t imageSize)
            : OTAZigbeeSubImageProcessor(otaAreaOffset, imageSize)
        {
        }

        bool ValidateHeader(const qvOta_SubImageHeader_t imageHeader) override
        {
            uint32_t actualVersion;

            // Compare image version with the current one - should be greater, otherwise we skip it
            if(true == qvOta_GetApplicationVersionFromHeader(qvOta_ImageTypePrimaryApplication, &actualVersion))
            {
                GP_LOG_SYSTEM_PRINTF("APP hdr validation: actual version: 0x%lx / image version: 0x%lx", 0, actualVersion,
                                    imageHeader.imageVersion);
                return (imageHeader.imageVersion > actualVersion);
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("failed to get running application version", 0);
                return false;
            }
        }

        void Apply() override
        {
            GP_LOG_SYSTEM_PRINTF("APP Apply", 0);
            // Assume application is the last to be flashed and we don't need the progress struct
            if(qvOta_StatusSuccess == qvOta_SetPendingImage())
            {
                qvOta_ResetProgressInfo();
                qvOta_Reset();
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("Failed to set pending flag for Primary application !", 0);
            }
        }

        bool VerifyUpdate(uint32_t newVersion) override
        {
            uint32_t actualVersion;

            if(true == qvOta_GetApplicationVersionFromHeader(qvOta_ImageTypePrimaryApplication, &actualVersion))
            {
                GP_LOG_SYSTEM_PRINTF("APP hdr validation: actual version: 0x%lx / image version: 0x%lx", 0, actualVersion,
                                    newVersion);
                return (newVersion == actualVersion);
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("failed to retrieve running application version", 0);
                return false;
            }
        }
};

class ZigbeeSecondaryAPPImageProcessor : public OTAZigbeeSubImageProcessor {
    public:
        ZigbeeSecondaryAPPImageProcessor(uint32_t otaAreaOffset, uint32_t imageSize)
            : OTAZigbeeSubImageProcessor(otaAreaOffset, imageSize)
        {
        }

        bool ValidateHeader(const qvOta_SubImageHeader_t imageHeader) override
        {
            uint32_t actualVersion;

            // Compare image version with the current one - should be greater, otherwise we skip it
            if(true == qvOta_GetApplicationVersionFromHeader(qvOta_ImageTypeSecondaryApplication, &actualVersion))
            {
                GP_LOG_SYSTEM_PRINTF("Secondary APP hdr validation: actual version: 0x%lx / image version: 0x%lx", 0,
                                    actualVersion, imageHeader.imageVersion);
                return (imageHeader.imageVersion > actualVersion);
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("Failed to get secondary application version", 0);
                return false;
            }
        }

        void Apply() override
        {
            GP_LOG_SYSTEM_PRINTF("Secondary APP Apply", 0);
            if(qvOta_StatusSuccess == qvOta_SetPendingImage())
            {
                qvOta_Reset();
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("Failed to set pending flag for Secondary application !", 0);
            }
        }

        bool VerifyUpdate(uint32_t newVersion) override
        {
            uint32_t actualVersion;

            if(true == qvOta_GetApplicationVersionFromHeader(qvOta_ImageTypeSecondaryApplication, &actualVersion))
            {
                GP_LOG_SYSTEM_PRINTF("Secondary APP hdr validation: actual version: 0x%lx / image version: 0x%lx", 0,
                                    actualVersion, newVersion);
                return (newVersion == actualVersion);
            }
            else
            {
                GP_LOG_SYSTEM_PRINTF("Failed to get secondary application version", 0);
                return false;
            }
        }
};
