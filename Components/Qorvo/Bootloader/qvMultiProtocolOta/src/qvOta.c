/*
 * Copyright (c) 2025, Qorvo Inc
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
 */

/** @file "qvOta.c"
 *
 *  OTA Upgrade functionality
 *
 *  Implementation of qvOta API
 */

/*****************************************************************************
 *                    Includes Definitions
 *****************************************************************************/
/* <CodeGenerator Placeholder> Includes */

#define GP_COMPONENT_ID GP_COMPONENT_ID_QVMULTIPROTOCOLOTA

// #define GP_LOCAL_LOG

#include <stdlib.h>

#include "qvOta.h"
#include "gpLog.h"

#include "gpAssert.h"
#include "gpUpgrade.h"

#include "esec_features.h"
#include "esecure.h"
#include "eSecure_metadata.h"
#include "mbedtls/sha256.h"
#include "q_firmware_header.h"

/* </CodeGenerator Placeholder> Includes */

/*****************************************************************************
 *                    Macro Definitions
 *****************************************************************************/

/*****************************************************************************
 *                    Static Data Definitions
 *****************************************************************************/

/* <CodeGenerator Placeholder> StaticData */
qvOta_HeaderValidationCback_t pOtaHeaderValidationCb = NULL;
qvOta_UpgradeHandledCback_t pOtaUpgradeHandledCb = NULL;

static uint32_t OtaLastWriteAddress = 0;

static mbedtls_sha256_context payload_sha256_ctx;

/* </CodeGenerator Placeholder> StaticData */

/*****************************************************************************
 *                    Static Function Definitions
 *****************************************************************************/

/* <CodeGenerator Placeholder> StaticFunctionDefinitions */
static qvOta_Status_t OtaMapFileOffsetToMemoryMap(uint32_t chunk_offset, uint32_t length, uint32_t* memorymap_offset);
#if !defined(GP_UPGRADE_DIVERSITY_COMPRESSION) && !defined(GP_UPGRADE_DIVERSITY_USE_INTSTORAGE)
static bool OtaChunkExceedsJumpTableBoundary(uint32_t chunk_offset, uint32_t length, uint32_t* jump_table_data_size,
                                             uint32_t* ota_data_size);
static qvOta_Status_t OtaWritePartialData(uint32_t offset, uint16_t length, uint8_t* dataChunk);
#endif
/* </CodeGenerator Placeholder> StaticFunctionDefinitions */

/*****************************************************************************
 *                    Static Function Definitions
 *****************************************************************************/

/* <CodeGenerator Placeholder> StaticFunctionDefinitions */
static qvOta_Status_t OtaMapFileOffsetToMemoryMap(uint32_t chunk_offset, uint32_t length, uint32_t* memorymap_offset)
{
#if !defined(GP_DIVERSITY_GPHAL_XP4002)
    uint32_t jumptable_length = gpUpgrade_GetJumptableOtaAreaSize();
#endif

    if(!memorymap_offset)
    {
        GP_ASSERT_SYSTEM(memorymap_offset);
        return qvOta_StatusInvalidParam;
    }
#if defined(GP_DIVERSITY_GPHAL_XP4002)
    (*memorymap_offset) = chunk_offset + gpUpgrade_GetOtaAreaStartAddress();
    return qvOta_StatusSuccess;
#else

#if defined(GP_UPGRADE_DIVERSITY_COMPRESSION)
    if(chunk_offset + length > jumptable_length + gpUpgrade_GetOtaAreaSize())
    {
        return qvOta_StatusInvalidAddress;
    }

    (*memorymap_offset) = chunk_offset + gpUpgrade_GetOtaAreaStartAddress() - jumptable_length;
    return qvOta_StatusSuccess;
#else
    if(chunk_offset < jumptable_length)
    {
        /* Bridging the boundary is not accounted for in this function, so assert. */
        if(chunk_offset + length > jumptable_length)
        {
            return qvOta_StatusInvalidAddress;
        }
        GP_LOG_PRINTF("jt chunk sa %lx", 0, gpUpgrade_GetJumptableOtaAreaStartAddress());
        (*memorymap_offset) = chunk_offset + gpUpgrade_GetJumptableOtaAreaStartAddress();
        return qvOta_StatusSuccess;
    }
    else
    {
        (*memorymap_offset) = chunk_offset + gpUpgrade_GetOtaAreaStartAddress() - jumptable_length;
        return qvOta_StatusSuccess;
    }
#endif
#endif
}

#if !defined(GP_UPGRADE_DIVERSITY_COMPRESSION) && !defined(GP_UPGRADE_DIVERSITY_USE_INTSTORAGE)
static bool OtaChunkExceedsJumpTableBoundary(uint32_t chunk_offset, uint32_t length, uint32_t* jump_table_data_size,
                                             uint32_t* ota_data_size)
{
    uint32_t jumptable_length = gpUpgrade_GetJumptableOtaAreaSize();
    bool retVal = false;

    if(chunk_offset < jumptable_length)
    {
        if(chunk_offset + length > jumptable_length)
        {
            (*jump_table_data_size) = jumptable_length - chunk_offset;
            (*ota_data_size) = (chunk_offset + length) - jumptable_length;
            retVal = true;
        }
    }

    return retVal;
}

static qvOta_Status_t OtaWritePartialData(uint32_t offset, uint16_t length, uint8_t* dataChunk)
{
    qvOta_Status_t result = qvOta_StatusSuccess;
    uint32_t memorymap_offset = 0;

    result = OtaMapFileOffsetToMemoryMap(offset, length, &memorymap_offset);

    if(result != qvOta_StatusSuccess)
    {
        return result;
    }

    OtaLastWriteAddress = memorymap_offset + length;
    GP_LOG_PRINTF("gpUpgrade_WriteChunkaddr:%lx l:%u", 0, (unsigned long)memorymap_offset, length);
    return (qvOta_Status_t)gpUpgrade_WriteChunk(memorymap_offset, length, dataChunk);
}

#endif

static qvOta_Status_t OtaWriteProgressInfo(qvOta_ProgressStorage_t* progressStorage)
{
    qvOta_Status_t status;
    if(progressStorage == NULL)
    {
        return qvOta_StatusInvalidAddress;
    }
    uint32_t ota_end_address = gpUpgrade_GetOtaAreaStartAddress() + gpUpgrade_GetOtaAreaSize();
    status = (qvOta_Status_t)gpUpgrade_WriteChunk(ota_end_address - sizeof(qvOta_ProgressStorage_t),
                                                  sizeof(qvOta_ProgressStorage_t), (uint8_t*)progressStorage);

    GP_LOG_PRINTF("OtaWriteProgressInfo at %" PRIu32 ", status: %d", 0,
                  ota_end_address - sizeof(qvOta_ProgressStorage_t), status);
    // gpLog_PrintBuffer(sizeof(qvOta_ProgressStorage_t), (uint8_t *)progressStorage);

    return status;
}

static qvOta_Status_t OtaReadProgressInfo(qvOta_ProgressStorage_t* progressStorage)
{
    qvOta_Status_t status;
    if(progressStorage == NULL)
    {
        return qvOta_StatusInvalidAddress;
    }
    uint32_t ota_end_address = gpUpgrade_GetOtaAreaStartAddress() + gpUpgrade_GetOtaAreaSize();
    status = gpUpgrade_ReadChunk(ota_end_address - sizeof(qvOta_ProgressStorage_t), sizeof(qvOta_ProgressStorage_t),
                                 (uint8_t*)progressStorage);

    GP_LOG_PRINTF("OtaReadProgressInfo from %" PRIu32 ", status: %d", 0,
                  ota_end_address - sizeof(qvOta_ProgressStorage_t), status);
    // gpLog_PrintBuffer(sizeof(qvOta_ProgressStorage_t), (uint8_t *)progressStorage);

    return status;
}

/* </CodeGenerator Placeholder> StaticFunctionDefinitions */

/*****************************************************************************
 *                    Public Function Definitions
 *****************************************************************************/

bool qvOta_ValidateImage(qvOta_ImageHeader_t imageHeader)
{
    GP_LOG_PRINTF("qvOta_ValidateImage", 0);
    if(pOtaHeaderValidationCb == NULL)
    {
        return true;
    }

    return pOtaHeaderValidationCb(imageHeader);
}

void qvOta_EraseArea(void)
{
    GP_LOG_PRINTF("qvOta_EraseArea", 0);
    gpUpgrade_EraseOtaArea();
}

void qvOta_StartEraseArea(qvOta_EraseCompleteCback_t cb)
{
    GP_LOG_PRINTF("qvOta_StartEraseArea", 0);
    gpUpgrade_StartEraseOtaArea(cb);
}

uint32_t qvOta_GetAreaSize(void)
{
    GP_LOG_PRINTF("qvOta_GetAreaSize", 0);
    return gpUpgrade_GetOtaAreaSize();
}

void qvOta_StartWrite(void)
{
    GP_LOG_PRINTF("qvOta_StartWrite", 0);
    // Initialize the SHA-256 context
    mbedtls_sha256_init(&payload_sha256_ctx);
    mbedtls_sha256_starts(&payload_sha256_ctx, 0); // 0 indicates SHA-256 (not SHA-224)

    gpUpgrade_StartWrite();
}

qvOta_Status_t qvOta_WriteChunk(uint32_t offset, uint16_t length, uint8_t* dataChunk)
{
    qvOta_Status_t result = qvOta_StatusSuccess;
    uint32_t memorymap_offset = 0;
    GP_LOG_PRINTF("qvOta_WriteChunk addr:%lx l:%u", 0, (unsigned long)offset, length);

    mbedtls_sha256_update(&payload_sha256_ctx, dataChunk, length);
    if(NULL == dataChunk || 0 == length)
    {
        return qvOta_StatusInvalidParam;
    }

#if !defined(GP_UPGRADE_DIVERSITY_COMPRESSION) && !defined(GP_UPGRADE_DIVERSITY_USE_INTSTORAGE)
    uint32_t jump_table_data_size = 0;
    uint32_t ota_data_size = 0;

    if(OtaChunkExceedsJumpTableBoundary(offset, length, &jump_table_data_size, &ota_data_size))
    {
        // We received a block that contains data for Jumptable and data for upgrade application. This needs to be split
        // and stored in seperate sections in flash. See Figure 2.2 of the document below to understand how the
        // jumptables and the application are stored in flash (similar layout for external OTA and internal
        // non-compressed OTA)
        // Components/Qorvo/Bootloader/vlatest/apps/AppBootloader/doc/pdf/SW30236_AN_Vol_2_Secure_User_Mode_Bootloader_Implementation.pdf

        GP_ASSERT_SYSTEM(length == (jump_table_data_size + ota_data_size));

        result = OtaWritePartialData(offset, jump_table_data_size, dataChunk);
        if(result != qvOta_StatusSuccess)
        {
            return result;
        }

        result = OtaWritePartialData(offset + jump_table_data_size, ota_data_size, dataChunk + jump_table_data_size);
        if(result != qvOta_StatusSuccess)
        {
            return result;
        }

        return qvOta_StatusSuccess;
    }
#endif //! defined(GP_UPGRADE_DIVERSITY_COMPRESSION) && !defined(GP_UPGRADE_DIVERSITY_USE_INTSTORAGE)

    result = OtaMapFileOffsetToMemoryMap(offset, length, &memorymap_offset);

    OtaLastWriteAddress = offset + length;
    if(result != qvOta_StatusSuccess)
    {
        return result;
    }

    GP_LOG_PRINTF("gpUpgrade_WriteChunkaddr:%lx l:%u", 0, (unsigned long)memorymap_offset, length);
    return (qvOta_Status_t)gpUpgrade_WriteChunk(memorymap_offset, length, dataChunk);
}

qvOta_Status_t qvOta_ReadChunk(uint32_t offset, uint16_t length, uint8_t* dataChunk)
{
    qvOta_Status_t result;
    uint32_t memorymap_offset;
    GP_LOG_PRINTF("qvOta_ReadChunk addr:%lx l:%u", 0, (unsigned long)offset, length);
    if(NULL == dataChunk || 0 == length)
    {
        return qvOta_StatusInvalidParam;
    }

    result = OtaMapFileOffsetToMemoryMap(offset, length, &memorymap_offset);

    if(result != qvOta_StatusSuccess)
    {
        return result;
    }

    return (qvOta_Status_t)gpUpgrade_ReadChunk(memorymap_offset, length, dataChunk);
}

uint32_t qvOta_GetCrc(void)
{
    GP_LOG_PRINTF("qvOta_GetCrc", 0);
    return gpUpgrade_GetCrc();
}

void qvOta_SetCrc(uint32_t crcValue)
{
    GP_LOG_PRINTF("qvOta_SetCrc", 0);
    gpUpgrade_SetCrc(crcValue);
}
qvOta_Status_t qvOta_GetHash(uint8_t* calculated_hash, uint32_t length)
{
    if(length != 32)
    {
        return qvOta_StatusInvalidParam;
    }
    // Finalize the hash computation
    mbedtls_sha256_finish(&payload_sha256_ctx, calculated_hash);

    // Free the SHA-256 context
    mbedtls_sha256_free(&payload_sha256_ctx);

    return qvOta_StatusSuccess;
}

qvOta_Status_t qvOta_SetPendingImage(void)
{
    uint32_t swVer = 0;
    uint32_t hwVer = 0;
    uint32_t startAddr = gpUpgrade_GetOtaAreaStartAddress();
    uint32_t imgSz = OtaLastWriteAddress;

    GP_LOG_PRINTF("qvOta_SetPendingImage %lx len %ld", 0, startAddr, imgSz);

    // NOTE : In this implemenation the arguments provided in this API are unused.
    // Instead the License area based approach is used where the versions are stored
    // a dedicated programmable memory area during the factory flow.
    return (qvOta_Status_t)gpUpgrade_SetPendingImage(swVer, hwVer, startAddr, imgSz);
}

qvOta_Status_t qvOta_SetPendingBootloader(void)
{
    uint32_t startAddr = gpUpgrade_GetOtaAreaStartAddress();
    uint32_t imgSz = OtaLastWriteAddress;
    GP_LOG_PRINTF("qvOta_SetPendingBootloader %lx len %ld", 0, startAddr, imgSz);
    if(imgSz == 0)
    {
        return (qvOta_Status_t)qvOta_StatusInvalidImage;
    }

    gpUpgrade_Status_t result;
    result = gpUpgrade_SetPendingBootloaderImage(startAddr, imgSz);

    if(gpUpgrade_StatusSuccess == result)
    {
        return qvOta_StatusSuccess;
    }
    return (qvOta_Status_t)qvOta_StatusInvalidImage;
}
qvOta_Status_t qvOta_SetPendingSecureElement(void)
{
    uint32_t startAddr = gpUpgrade_GetOtaAreaStartAddress();
    uint32_t imgSz = OtaLastWriteAddress;
    gpUpgrade_Status_t result;
    GP_LOG_PRINTF("qvOta_SetPendingSecureElement %lx len %ld", 0, startAddr, imgSz);
    if(imgSz == 0)
    {
        return (qvOta_Status_t)qvOta_StatusInvalidImage;
    }

    result = gpUpgrade_SetPendingSecureElementImage(startAddr, imgSz);

    if(gpUpgrade_StatusSuccess == result)
    {
        return qvOta_StatusSuccess;
    }
    return (qvOta_Status_t)qvOta_StatusInvalidImage;
}

void qvOta_Reset(void)
{
    GP_LOG_PRINTF("qvOta_Reset", 0);
    gpLog_Flush();
    gpUpgrade_Reset();
}

void gpUpgrade_cbUpgradeHandled(bool upgradeHandled, qvOta_Status_t upgradeStatus)
{
    GP_LOG_PRINTF("gpUpgrade_cbUpgradeHandled", 0);
    if(pOtaUpgradeHandledCb != NULL)
    {
        pOtaUpgradeHandledCb(upgradeHandled, upgradeStatus);
    }
}

void qvOta_SetUpgradeHandledCb(qvOta_UpgradeHandledCback_t upgradeHandledCb)
{
    GP_LOG_PRINTF("qvOta_SetUpgradeHandledCb", 0);
    pOtaUpgradeHandledCb = upgradeHandledCb;
}

void qvOta_SetHeaderValidationCb(qvOta_HeaderValidationCback_t headerValidationCb)
{
    GP_LOG_PRINTF("qvOta_SetHeaderValidationCb", 0);
    pOtaHeaderValidationCb = headerValidationCb;
}
#if defined(GP_DIVERSITY_GPHAL_XP4002)
int qvOta_CompareBootloaderVersion(const uint32_t version_a, const uint32_t app_changelist_specifier_a,
                                   const uint32_t version_b, const uint32_t app_changelist_specifier_b)
{
    return version_a - version_b;
}

bool qvOta_GetBootloaderVersion(uint32_t* version, uint32_t* app_changelist_specifier, const void* bootloader_header)
{
    return gpUpgrade_GetBootloaderVersion(version, app_changelist_specifier, bootloader_header);
}

bool qvOta_GetSecureElementVersion(uint32_t* version)
{
    uint8_t buffer[128];
    bool result = false;

    result = gpUpgrade_GetSecureElementVersion(buffer, 128, NULL);
    if(true == result)
    {
        *version = ((buffer[7] - '0') << 16) | ((buffer[9] - '0') << 8) | (buffer[11] - '0');
    }
    else
    {
        *version = 0;
    }

    return result;
}

bool qvOta_GetApplicationVersionFromHeader(qvOta_ImageType_t app_type, uint32_t* version_word)
{
    if(qvOta_ImageTypePrimaryApplication == app_type)
    {
        /* In case of primary application in dual boot or standalone application,
         * we let the gpUpgrade API take care of finding the correct header. */
        return gpUpgrade_GetApplicationVersionFromHeader(version_word, NULL);
    }
    else if(qvOta_ImageTypeSecondaryApplication == app_type)
    {
#if defined(GP_UPGRADE_DIVERSITY_DUAL_BOOT)
        /* If the application does not support dual boot it should not accept
         * qvOta_ImageTypeSecondaryApplication, return false in this case. */
        return gpUpgrade_GetSecondaryApplicationVersionFromHeader(version_word, NULL);
#endif // GP_UPGRADE_DIVERSITY_DUAL_BOOT
    }

    return false;
}

#endif

bool qvOta_VerifyContentHash()
{
    qvOta_ProgressStorage_t otaProgressHeader;
    OtaReadProgressInfo(&otaProgressHeader);

    uint8_t index = otaProgressHeader.currentImageIndex;
    qvOta_SubImageHeader_t header = otaProgressHeader.imageHeaders[index];

    uint8_t calculated_hash[32]; // Buffer to hold the calculated hash

    qvOta_GetHash(calculated_hash, 32);
    // Compare the calculated hash with the expected hash
    if(memcmp(calculated_hash, header.contentHash, 32) == 0)
    {
        GP_LOG_SYSTEM_PRINTF("secondary header hash OK", 0);
        return true; // Hashes match
    }
    else
    {
        GP_LOG_SYSTEM_PRINTF("secondary hash mismatch", 0);
        return false; // Hashes do not match
    }
}

bool verify_signature(uint8_t* header, uint16_t header_size, uint8_t* signature)
{
    uint32_t status;
    uint8_t sha256sum[ESEC_HASH_STATE_SIZE_SHA256];

    // GP_LOG_SYSTEM_PRINTF("Header:", 0);
    // gpLog_PrintBuffer(header_size, header);

    mbedtls_sha256_init(&payload_sha256_ctx);

    if(mbedtls_sha256_starts(&payload_sha256_ctx, 0) != 0)
    {
        return false;
    }

    if(mbedtls_sha256_update(&payload_sha256_ctx, header, header_size))
    {
        return false;
    }

    /* Finish up */
    if(mbedtls_sha256_finish(&payload_sha256_ctx, sha256sum) != 0)
    {
        return false;
    }

    // GP_LOG_SYSTEM_PRINTF("Hash OK digest:", 0);
    // gpLog_PrintBuffer(sizeof(sha256sum), sha256sum);

    struct esec_ecc_key ecc_key;

    /* public key is of type ECC_P256 and used only for signature verification. */
    ecc_key.keyspec = ESEC_KEY_ECC_P256 | ESEC_KEY_PUB | ESEC_KEY_PERMS_SIGN;
    /* key mode is unprotected */
    ecc_key.storage.cfg = KEY_MODE_UNPROTECT << KEY_MODE_OFFSET;
    ecc_key.storage.auth = NULL;
    /* Location of key */
    extern const appuc_fw_header_t appuc_fw_header_content;
    appuc_fw_header_t* fw_header = (appuc_fw_header_t*)&appuc_fw_header_content;
    ecc_key.storage.material = (UInt8*)&fw_header->certificate.content.pubkey[0];

    // GP_LOG_SYSTEM_PRINTF("Key:", 0);
    // gpLog_PrintBuffer(64, ecc_key.storage.material);
    // GP_LOG_SYSTEM_PRINTF("Signature:", 0);
    // gpLog_PrintBuffer(256, signature);

    status = esec_ecdsa_verify_digest(ecc_key, sha256sum, ESEC_HASH_STATE_SIZE_SHA256, (void*)signature);
    if(status != ESEC_OKAY)
    {
        GP_LOG_SYSTEM_PRINTF("Header signature verify fail: %lx", 0, status);
        return false;
    }

    return true;
}

qvOta_Status_t qvOta_ValidateandStoreHeader(const uint8_t* header, uint16_t data_size, uint16_t* header_size_out,
                                            const uint8_t* public_key, size_t public_key_size)
{
    uint16_t header_size;
    if(header == NULL)
    {
        return qvOta_StatusInvalidParam;
    }
    uint8_t nbr_of_images = header[2]; // FIXME
    header_size = 4 + nbr_of_images * sizeof(qvOta_SubImageHeader_t);

    uint8_t* signature = (uint8_t*)&header[header_size]; // signature follows header, header_size excludes signature
    if(true != verify_signature((uint8_t*)header, header_size, signature))
    {
        GP_LOG_SYSTEM_PRINTF("Header signature verify failed !", 0);
        return qvOta_StatusInvalidImage;
    }
    GP_LOG_SYSTEM_PRINTF("Header signature verify succeeded !", 0);

    // Initialize structure to hold header information and upgrade progress, and store to NVM
    qvOta_ProgressStorage_t otaProgressHeader = {0};
    uint8_t offset = 4; // after header version and header size
    uint8_t imageIndex = 0;
    while((offset + sizeof(qvOta_SubImageHeader_t) <= data_size) && (imageIndex < nbr_of_images))
    {
        MEMCPY(&otaProgressHeader.imageHeaders[imageIndex], &header[offset], sizeof(qvOta_SubImageHeader_t));
        GP_LOG_PRINTF("qvOta_ValidateandStoreHeader: imageType: %lx", 0,
                      otaProgressHeader.imageHeaders[imageIndex].imageIdentifier);
        imageIndex += 1;
        offset += sizeof(qvOta_SubImageHeader_t);
    }
    // If we have fewer images than the maximum we can accommodate, set next image to invalid type
    if(imageIndex < QVCHIP_OTA_MAX_IMAGES)
    {
        otaProgressHeader.imageHeaders[imageIndex].imageIdentifier = qvOta_ImageTypeInvalid;
    }
    if(header_size_out != NULL)
    {
        (*header_size_out) = header_size + PRIMARY_HEADER_SIGNATURE_SIZE;
    }
    otaProgressHeader.currentImageIndex = 0;

    // Write header to NVM
    OtaWriteProgressInfo(&otaProgressHeader);

    return qvOta_StatusSuccess;
}

uint8_t qvOta_GetCurrentImage(qvOta_SubImageHeader_t* imageHeader, qvOta_ImageDownloadState_t* imageState)
{
    qvOta_ProgressStorage_t otaProgressHeader;

    // Invalid index if provided buffers are null
    if((imageHeader == NULL) || (imageState == NULL))
    {
        return 0xFF;
    }

    // Read header from NVM
    qvOta_Status_t res = OtaReadProgressInfo(&otaProgressHeader);
    if(res != qvOta_StatusSuccess)
    {
        return 0xFF;
    }
    // If block size is 0, this means the structure is not initialized
    if(otaProgressHeader.blockSize == 0)
    {
        return 0xFF;
    }

    uint8_t index = otaProgressHeader.currentImageIndex;

    if((index >= QVCHIP_OTA_MAX_IMAGES) ||
       (otaProgressHeader.imageHeaders[index].imageIdentifier == qvOta_ImageTypeInvalid))
    {
        return 0xFF;
    }

    MEMCPY(imageHeader, &otaProgressHeader.imageHeaders[index], sizeof(qvOta_SubImageHeader_t));
    *imageState = otaProgressHeader.imageState[index];
    GP_LOG_PRINTF("qvOta_GetCurrentImage: %d id: %lx", 0, index, otaProgressHeader.imageHeaders[index].imageIdentifier);

    return index;
}

void qvOta_ResetProgressInfo(void)
{
    qvOta_ProgressStorage_t otaProgressHeader = {0};
    GP_LOG_PRINTF("qvOta_ResetProgressInfo", 0);
    // Write header to NVM
    OtaWriteProgressInfo(&otaProgressHeader);
}

bool qvOta_ImageDownloadInProgress(void)
{
    // Read header from NVM
    qvOta_ProgressStorage_t otaProgressHeader;
    OtaReadProgressInfo(&otaProgressHeader);
    GP_LOG_PRINTF("qvOta_ImageDownloadInProgress: current image index is %d, block size is %lu", 0,
                  otaProgressHeader.currentImageIndex, otaProgressHeader.blockSize);

    if((0xFF != otaProgressHeader.currentImageIndex) && (otaProgressHeader.currentImageIndex < QVCHIP_OTA_MAX_IMAGES) &&
       (0 != otaProgressHeader.blockSize))
    {
        return true;
    }

    return false;
}

void qvOta_SetImageState(qvOta_ImageDownloadState_t newState)
{
    // Read header from NVM
    qvOta_ProgressStorage_t otaProgressHeader;
    OtaReadProgressInfo(&otaProgressHeader);

    uint8_t index = otaProgressHeader.currentImageIndex;
    otaProgressHeader.imageState[index] = newState;
    GP_LOG_PRINTF("qvOta_SetImageState: %d", 0, newState);

    // Write header to NVM
    OtaWriteProgressInfo(&otaProgressHeader);
}

uint16_t qvOta_GetMaxHeaderSize(void)
{
    // The header size is 4 bytes for version and size, plus the number of images times the size of each image header,
    // plus the signature size.
    uint8_t nbr_of_images = QVCHIP_OTA_MAX_IMAGES;
    uint16_t header_size = 4 + nbr_of_images * sizeof(qvOta_SubImageHeader_t) + PRIMARY_HEADER_SIGNATURE_SIZE;

    GP_LOG_PRINTF("qvOta_GetMaxHeaderSize: %d", 0, header_size);
    return header_size;
}

void qvOta_SetBlockSize(uint32_t blockSize)
{
    // Read header from NVM
    qvOta_ProgressStorage_t otaProgressHeader;
    OtaReadProgressInfo(&otaProgressHeader);

    otaProgressHeader.blockSize = blockSize;
    //   GP_LOG_PRINTF("qvOta_SetBlockSize: %lu", 0, blockSize);

    // Write header to NVM
    OtaWriteProgressInfo(&otaProgressHeader);
}

uint32_t qvOta_GetBlockSize(void)
{
    // Read header from NVM
    qvOta_ProgressStorage_t otaProgressHeader;
    OtaReadProgressInfo(&otaProgressHeader);
    //    GP_LOG_PRINTF("qvOta_GetBlockSize: %lu", 0, otaProgressHeader.blockSize);

    return otaProgressHeader.blockSize;
}

void qvOta_SetLastProvider(uint64_t nodeId, uint16_t endpoint, uint8_t fabricIndex)
{
    // Read header from NVM
    qvOta_ProgressStorage_t otaProgressHeader;
    OtaReadProgressInfo(&otaProgressHeader);

    otaProgressHeader.lastUsedProviderNodeID = nodeId;
    otaProgressHeader.lastUsedProviderEndpoint = endpoint;
    otaProgressHeader.lastUsedProviderFabricIndex = fabricIndex;

    GP_LOG_PRINTF("qvOta_SetLastProvider: endpoint - %i, fabric - %u", 0, otaProgressHeader.lastUsedProviderEndpoint,
                  otaProgressHeader.lastUsedProviderFabricIndex);

    // Write header to NVM
    OtaWriteProgressInfo(&otaProgressHeader);
}

bool qvOta_GetLastProvider(uint64_t* nodeId, uint16_t* endpoint, uint8_t* fabricIndex)
{
    if((nodeId == NULL) || (endpoint == NULL) || (fabricIndex == NULL))
    {
        return false;
    }
    // Read header from NVM
    qvOta_ProgressStorage_t otaProgressHeader;
    OtaReadProgressInfo(&otaProgressHeader);
    *nodeId = otaProgressHeader.lastUsedProviderNodeID;
    *endpoint = otaProgressHeader.lastUsedProviderEndpoint;
    *fabricIndex = otaProgressHeader.lastUsedProviderFabricIndex;
    GP_LOG_PRINTF("qvOta_GetLastProvider: endpoint - %i, fabric - %u", 0, otaProgressHeader.lastUsedProviderEndpoint,
                  otaProgressHeader.lastUsedProviderFabricIndex);

    return true;
}

uint8_t qvOta_GoNextImage(void)
{
    // Read header from NVM
    qvOta_ProgressStorage_t otaProgressHeader;
    OtaReadProgressInfo(&otaProgressHeader);

    otaProgressHeader.currentImageIndex += 1;
    if(otaProgressHeader.currentImageIndex > QVCHIP_OTA_MAX_IMAGES ||
       otaProgressHeader.imageHeaders[otaProgressHeader.currentImageIndex].imageIdentifier == qvOta_ImageTypeInvalid)
    {
        otaProgressHeader.currentImageIndex = 0xFF;
    }

    GP_LOG_PRINTF("qvOta_GoNextImage: %d", 0, otaProgressHeader.currentImageIndex);
    // Write header to NVM
    OtaWriteProgressInfo(&otaProgressHeader);

    return (otaProgressHeader.currentImageIndex);
}
