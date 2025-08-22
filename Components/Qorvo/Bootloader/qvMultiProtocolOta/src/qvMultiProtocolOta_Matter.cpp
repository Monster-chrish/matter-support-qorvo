/*
 * Copyright (c) 2025, Qorvo Inc
 *
 * Matter OTA top-level implementation and sub-image processors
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
// #define GP_LOCAL_LOG

#include "qvMultiProtocolOta_Matter.h"
#include "gpLog.h"

static std::unique_ptr<OTASubImageProcessor> CreateSubImageProcessor(qvOta_ImageType_t imageType,
                                                                     uint32_t otaAreaOffset, uint32_t imageSize)
{
    switch(imageType)
    {
        case qvOta_ImageTypeBootloader:
            return std::make_unique<MatterBLImageProcessor>(otaAreaOffset, imageSize);
        case qvOta_ImageTypeSecureElement:
            return std::make_unique<MatterSEImageProcessor>(otaAreaOffset, imageSize);
        case qvOta_ImageTypePrimaryApplication:
            return std::make_unique<MatterPrimaryAPPImageProcessor>(otaAreaOffset, imageSize);
        case qvOta_ImageTypeSecondaryApplication:
            return std::make_unique<MatterSecondaryAPPImageProcessor>(otaAreaOffset, imageSize);
        default:
            GP_LOG_SYSTEM_PRINTF("CreateSubImageProcessor: Wrong image type - %lu", 0, imageType);
            return nullptr;
    }
}

qvOta_Status_t MatterOTAImpl::ProcessHeader(const qvOta_ImageHeader_t* imageHeader, uint16_t* header_size,
                                            size_t block_size, const uint8_t* header, size_t headerLen)
{
    if(true != qvOta_ValidateImage(*imageHeader))
    {
        // Dropping image due to invalid Matter header
        return qvOta_StatusFailedVerify;
    }

    // Extract Qorvo header version and size
    uint16_t headerVersion = *reinterpret_cast<const uint16_t*>(header);

    // Check header version
    if(headerVersion != SUPPORTED_HEADER_VERSION)
    {
        return qvOta_StatusFailedVersionError;
    }

    // Validate header signature and store header content to NVM
    // Note: this will initialize progress storage structure; do not call anything else before it
    if(qvOta_StatusSuccess != qvOta_ValidateandStoreHeader(header, headerLen, header_size, nullptr, 128))
    {
        return qvOta_StatusFailedVerify;
    }

    // On the first block, get size and use it as block size - assumption is that all blocks
    // will have the same size (except maybe the last one). We need block size to convert
    // offset of download into block count
    qvOta_SetBlockSize(block_size);

    return qvOta_StatusSuccess;
}

qvOta_Status_t MatterOTAImpl::ProcessBlock(uint64_t* downloadedBytes, uint32_t* skip_bytes, const uint8_t* block,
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
        GP_LOG_SYSTEM_PRINTF("Current image index: %d, type= %lu, size=%ld, v=%lx do=%lx", 0, currentImageIndex,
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
            GP_LOG_SYSTEM_PRINTF("Current image state: qvOta_PendingApply", 0);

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

            GP_LOG_SYSTEM_PRINTF("Starting download for image type: %lu, version: %lu, size %lu, offset in OTA: 0x%lx",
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
    if((*downloadedBytes + blockLen) < imageHeader.dataOffset)
    {
        // Request corresponding block for the next image
        *downloadedBytes += blockLen;
        GP_LOG_PRINTF("Downloaded bytes: %" PRIu32, 0, static_cast<uint32_t>(*downloadedBytes));
#if USE_SKIP_BYTES_FOR_DOWNLOAD
        *skip_bytes = imageHeader.dataOffset - *downloadedBytes;
        *downloadedBytes += *skip_bytes;
#endif
        GP_LOG_PRINTF("Skipping this data, fetching block: %" PRIu32, 0,
                      static_cast<uint32_t>((*downloadedBytes + qvOta_GetBlockSize() - 1) / qvOta_GetBlockSize()));
        return qvOta_StatusSuccess;
    }

    // Check here if we need to trim the buffer in order to skip data from previous image
    uint32_t trimBytes = 0;
    if(*downloadedBytes < imageHeader.dataOffset)
    {
        trimBytes = imageHeader.dataOffset - *downloadedBytes;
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

qvOta_Status_t MatterOTAImpl::Apply()
{
    // TODO: Implement Matter-specific apply logic
    return qvOta_StatusSuccess;
}
