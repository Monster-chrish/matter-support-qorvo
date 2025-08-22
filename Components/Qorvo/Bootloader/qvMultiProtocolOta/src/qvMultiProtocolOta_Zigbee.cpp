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

#include <malloc.h>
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
    // We got the data and the first 4 bytes tell us the header version and the number of images, therefore the
    // header size
    if((m_nQorvoHeaderData == 0) && (block_size >= 4))
    {
        // Extract Qorvo header version and size
        uint16_t headerVersion = *reinterpret_cast<const uint16_t*>(header);
        uint16_t nbrOfImages = *reinterpret_cast<const uint16_t*>(header + 2);

        // Check header version
        if(headerVersion != SUPPORTED_HEADER_VERSION)
        {
            return qvOta_StatusFailedVersionError;
        }

        m_nQorvoHeaderSize = 4 + (nbrOfImages * sizeof(qvOta_SubImageHeader_t)) + PRIMARY_HEADER_SIGNATURE_SIZE;

        // Allocate memory for the Qorvo OTA header
        if(m_pQorvoHeader == NULL)
        {
            m_pQorvoHeader = (unsigned char*)malloc(m_nQorvoHeaderSize);
            if(m_pQorvoHeader == NULL)
            {
                GP_LOG_SYSTEM_PRINTF("Failed to allocate memory for Qorvo OTA header", 0);
                return qvOta_StatusFailedAllocation;
            }
        }
    }

    // Copy the received data to the allocated header memory
    uint16_t remainingSize = m_nQorvoHeaderSize - m_nQorvoHeaderData;
    uint16_t copyBytes = (block_size > remainingSize) ? remainingSize : block_size;
    GP_LOG_SYSTEM_PRINTF("Copying %u bytes to Qorvo OTA header, current size: %u", 0, copyBytes, m_nQorvoHeaderData);
    memcpy(m_pQorvoHeader + m_nQorvoHeaderData, header, copyBytes);
    m_nQorvoHeaderData += copyBytes;

    if(m_nQorvoHeaderData >= m_nQorvoHeaderSize)
    {
        // We have received the full header, validate it
        qvOta_Status_t status;
        status = qvOta_ValidateandStoreHeader(m_pQorvoHeader, m_nQorvoHeaderSize - PRIMARY_HEADER_SIGNATURE_SIZE,
                                              nullptr, nullptr, 128);

        if(header_size != nullptr)
        {
            // Return the header size before we reset it
            *header_size = m_nQorvoHeaderSize;
        }

        // Reset the data counter as we have processed the header
        m_nQorvoHeaderData = 0;
        free(m_pQorvoHeader);
        m_pQorvoHeader = NULL;
        m_nQorvoHeaderSize = 0;

        if(status != qvOta_StatusSuccess)
        {
            GP_LOG_SYSTEM_PRINTF("Failed to validate Zigbee OTA header (status: %d)", 0, status);
            return qvOta_StatusFailedVerify;
        }
        else
        {
            GP_LOG_PRINTF("Zigbee OTA header processed successfully", 0);
            qvOta_SetBlockSize(block_size);
            return qvOta_StatusSuccess;
        }
    }
    else
    {
        return qvOta_StatusIncompleteHeader;
    }
}

qvOta_Status_t ZigbeeOTAImpl::ProcessBlock(uint64_t* downloadedBytes, uint32_t* skip_bytes, const uint8_t* block,
                                           size_t blockLen)
{
    qvOta_SubImageHeader_t imageHeader;
    qvOta_ImageDownloadState_t imageState;
    uint8_t currentImageIndex = QVCHIP_OTA_MAX_IMAGES + 1;

    // Check if it's the first block for this sub-image and validate header
    while(currentImageIndex != 0xFF)
    {
        currentImageIndex = qvOta_GetCurrentImage(&imageHeader, &imageState);
        qvOta_ImageType_t imageType = imageHeader.imageIdentifier;
        uint32_t otaAreaOffset = imageHeader.dataOffset;
        GP_LOG_PRINTF("Current image index: %d, type= %lu, size=%ld, v=%lx do=%lx", 0, currentImageIndex,
                             imageType, imageHeader.imageSize, imageHeader.imageVersion, imageHeader.dataOffset);

        // Should not happen
        if(currentImageIndex == 0xFF)
        {
            GP_LOG_SYSTEM_PRINTF("Current image is invalid: 0xFF", 0);
            return qvOta_StatusIncorrectState;
        }

        // Create processor class if processor is null
        if(this->mSubImageProcessor == nullptr)
        {
            this->mSubImageProcessor = CreateSubImageProcessor(imageType, otaAreaOffset, imageHeader.imageSize);
            if(this->mSubImageProcessor == NULL)
            {
                GP_LOG_SYSTEM_PRINTF("Image processor is null", 0);
                return qvOta_StatusInvalidParam;
            }
        }

        if(imageState == qvOta_PendingApply)
        {
            GP_LOG_PRINTF("Current image state: qvOta_PendingApply", 0);

            // Verify update applied
            if(true == this->mSubImageProcessor->VerifyUpdate(imageHeader.imageVersion))
            {
                GP_LOG_PRINTF("Image index %d applied successfully !", 0, currentImageIndex);
            }
            else
            {
                // TODO: what to do when an image fails to flash ?
                GP_LOG_SYSTEM_PRINTF("Image index %d was not applied successfully !", 0, currentImageIndex);
            }

            // Adjust progress for current image and advance to next one
            qvOta_SetImageState(qvOta_DownloadCompleted);
            currentImageIndex = qvOta_GoNextImage();

            // Destroy this processor class and set the pointer to null
            this->mSubImageProcessor.reset();

            continue;
        }
        else if(imageState == qvOta_DownloadNotStarted)
        {
            GP_LOG_PRINTF("Current image state: qvOta_DownloadNotStarted", 0);

            if(false == this->mSubImageProcessor->ValidateHeader(imageHeader))
            {
                GP_LOG_SYSTEM_PRINTF("Header is not validated for image type %lu", 0, imageType);
                // Destroy this processor class and set the pointer to null
                this->mSubImageProcessor.reset();

                imageState = qvOta_DownloadIgnored;
                qvOta_SetImageState(imageState);
                currentImageIndex = qvOta_GoNextImage();

                continue;
            }

            GP_LOG_PRINTF("Starting download for image type: %lu, version: %lu, size %lu, offset in OTA: 0x%lx",
                           0, imageHeader.imageIdentifier, imageHeader.imageVersion, imageHeader.imageSize,
                           otaAreaOffset);

            imageState = qvOta_DownloadInProgress;
            qvOta_SetImageState(imageState);

            qvOta_EraseArea();
            qvOta_StartWrite();

            break;
        }
        else
        {
            break;
        }
    }
    if(currentImageIndex == 0xFF)
    {
        // This means it was the last image
        qvOta_ResetProgressInfo();
        this->mSubImageProcessor.reset();
        return qvOta_StatusSuccess;
    }

    if(imageState != qvOta_DownloadInProgress)
    {
        GP_LOG_SYSTEM_PRINTF("Invalid download state: %d (expected: %d)", 0, imageState, qvOta_DownloadInProgress);
        return qvOta_StatusIncorrectState;
    }

    // Do this to skip data from previous image
    // Note: if skip_bytes functionality is supported by the OTA provider,
    // it will be used to skip data from previous image at once
    uint32_t skipBytes = 0;
    if((static_cast<uint32_t>(*downloadedBytes) + blockLen) < imageHeader.dataOffset)
    {
        // Request corresponding block for the next image
        *downloadedBytes += blockLen;
        GP_LOG_PRINTF("Downloaded bytes: %" PRIu32, 0, static_cast<uint32_t>(*downloadedBytes));
        skipBytes = imageHeader.dataOffset - static_cast<uint32_t>(*downloadedBytes);
        *downloadedBytes += skipBytes;
        GP_LOG_PRINTF("Skipping this data, fetching block: %" PRIu32, 0,
                       static_cast<uint32_t>((*downloadedBytes + qvOta_GetBlockSize() - 1) / qvOta_GetBlockSize()));
        return qvOta_StatusSuccess;
    }

    // Check here if we need to trim the buffer in order to skip data from previous image
    uint32_t trimBytes = 0;
    // GP_LOG_SYSTEM_PRINTF("Downloaded bytes: %" PRIu32 ", image data offset: %" PRIu32, 0,
    //                   static_cast<uint32_t>(*downloadedBytes), imageHeader.dataOffset);
    if(static_cast<uint32_t>(*downloadedBytes) < imageHeader.dataOffset)
    {
        trimBytes = imageHeader.dataOffset - static_cast<uint32_t>(*downloadedBytes);
        GP_LOG_PRINTF("Trimming current block by: %" PRIu32, 0, trimBytes);
    }
    const uint8_t* trimmedBlock = block + trimBytes;
    size_t trimmedBlockLen = blockLen - trimBytes;

    if(false == this->mSubImageProcessor->ProcessBlock(trimmedBlock, trimmedBlockLen))
    {
        GP_LOG_SYSTEM_PRINTF("Processor ProcessBlock op failed", 0);
        return qvOta_StatusWriteError;
    }
    else
    {
        *downloadedBytes += blockLen;
        GP_LOG_PRINTF("Downloaded bytes: %" PRIu32, 0, static_cast<uint32_t>(*downloadedBytes));
        return qvOta_StatusSuccess;
    }
}

qvOta_Status_t ZigbeeOTAImpl::Apply()
{
    // TODO: Implement Zigbee-specific apply logic
    return qvOta_StatusSuccess;
}
