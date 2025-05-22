/*
 *   Copyright (c) 2017, Qorvo Inc
 *
 *   Upgrade functionality
 *   Implementation of gpUpgrade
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

/*****************************************************************************
 *                    Includes Definitions
 *****************************************************************************/

#define GP_COMPONENT_ID GP_COMPONENT_ID_UPGRADE

#include "gpHal.h"
#include "gpUtils.h"
#include "gpUpgrade.h"
#include "gpUpgrade_defs.h"

#if defined(GP_DIVERSITY_LOG)
#include "gpLog.h"
#endif

#include "gpUpgrade_flash.h"
#include "gpUpgrade_hash.h"

#ifdef GP_UPGRADE_DIVERSITY_USE_EXTSTORAGE
#include "gpExtStorage.h"
#endif // GP_UPGRADE_DIVERSITY_USE_EXTSTORAGE

#ifdef GP_UPGRADE_DIVERSITY_COMPRESSION
#include "lzma.h"
#endif // GP_UPGRADE_DIVERSITY_COMPRESSION

#include "hal_user_license.h"


extern const UInt32 appImageLowerFlashStart;

#if defined(GP_UPGRADE_DIVERSITY_USE_EXTSTORAGE) || defined(GP_UPGRADE_DIVERSITY_COMPRESSION)
extern UInt32 upgrade_image_user_license_start__;
#endif // GP_UPGRADE_DIVERSITY_USE_EXTSTORAGE || GP_UPGRADE_DIVERSITY_COMPRESSION

#if defined(GP_DIVERSITY_GPHAL_XP4002)
#include "mm.h"
#include "hal_SEMailbox.h"
#define GP_MM_RAM_LINEAR_SIZE GP_MM_AKUMA_RAM_LINEAR_CODE_SIZE
#define GP_MM_FLASH_START       GP_MM_CMA_NVM_LINEAR_START + GP_HAL_NVM_APPUC_OFFSET
#define GP_MM_FLASH_ALT_START   GP_MM_CMA_NVM_LINEAR_START + GP_HAL_NVM_APPUC_OFFSET
#define NVM_USER_LICENSE_OFFSET 0x200
#endif
/*****************************************************************************
 *                    Static Function Prototypes
 *****************************************************************************/

#if !defined(GP_DIVERSITY_APPUC_FW_HEADER)
static gpUpgrade_Status_t Upgrade_InstallImage();
#endif

/*****************************************************************************
 *                    Static Function Definitions
 *****************************************************************************/

void hal__AtomicOn(void)
{

}

void hal__AtomicOff (void)
{

}

#if defined(GP_UPGRADE_DIVERSITY_USE_EXTSTORAGE)
static gpUpgrade_Status_t Upgrade_InstallImage()
{
    UInt8 retries = GP_UPGRADE_UPGRADE_MAX_RETRIES;

    UInt32 section1Offset;
    UInt32 section1Size;
    UInt32 section2Offset;
    UInt32 section2Size;

    const UInt32 externalUserLicenseAddr = (UInt32)&upgrade_image_user_license_start__;

    gpHal_FlashRead(externalUserLicenseAddr + EXTENDED_USER_LICENSE_SECTION_1_START_ADDRESS_OFFSET_OFFSET, sizeof(UInt32), (UInt8*)&section1Offset);
    gpHal_FlashRead(externalUserLicenseAddr + EXTENDED_USER_LICENSE_SECTION_1_SIZE_OFFSET, sizeof(UInt32), (UInt8*)&section1Size);
    gpHal_FlashRead(externalUserLicenseAddr + EXTENDED_USER_LICENSE_SECTION_2_START_ADDRESS_OFFSET_OFFSET, sizeof(UInt32), (UInt8*)&section2Offset);
    gpHal_FlashRead(externalUserLicenseAddr + EXTENDED_USER_LICENSE_SECTION_2_SIZE_OFFSET, sizeof(UInt32), (UInt8*)&section2Size);

    UInt16 numSectors_section1 = ((section1Size + section1Offset - FLASH_ALIGN_SECTOR(section1Offset)) % FLASH_SECTOR_SIZE) == 0 ?
        ((section1Size + section1Offset - FLASH_ALIGN_SECTOR(section1Offset)) / FLASH_SECTOR_SIZE) :
        ((section1Size + section1Offset - FLASH_ALIGN_SECTOR(section1Offset)) / FLASH_SECTOR_SIZE) + 1;
    UInt16 numSectors_section2 = ((section2Size + section2Offset - FLASH_ALIGN_SECTOR(section2Offset)) % FLASH_SECTOR_SIZE) == 0 ?
        ((section2Size + section2Offset - FLASH_ALIGN_SECTOR(section2Offset)) / FLASH_SECTOR_SIZE) :
        ((section2Size + section2Offset - FLASH_ALIGN_SECTOR(section2Offset)) / FLASH_SECTOR_SIZE) + 1;
    UInt16 numSectors_licenses = ((LOADED_USER_LICENSE_TOTAL_SIZE + EXTENDED_USER_LICENSE_TOTAL_SIZE) % FLASH_SECTOR_SIZE) == 0 ?
        ((LOADED_USER_LICENSE_TOTAL_SIZE + EXTENDED_USER_LICENSE_TOTAL_SIZE) / FLASH_SECTOR_SIZE) :
        ((LOADED_USER_LICENSE_TOTAL_SIZE + EXTENDED_USER_LICENSE_TOTAL_SIZE) / FLASH_SECTOR_SIZE) + 1;

    /* Wipe all related areas */
    gpUpgrade_FlashErase(GP_MM_FLASH_ALT_START + FLASH_ALIGN_SECTOR(section1Offset), numSectors_section1);
    if (section2Offset != EXTENDED_USER_LICENSE_SECTION_NOT_IN_USE)
    {
        gpUpgrade_FlashErase(GP_MM_FLASH_ALT_START + FLASH_ALIGN_SECTOR(section2Offset), numSectors_section2);
    }
    gpUpgrade_FlashErase(appImageLowerFlashStart, numSectors_licenses);

    /* Install image part 1 */
    while(retries--)
    {
        if(gpUpgrade_FlashInstallImage(GP_MM_FLASH_ALT_START + section1Offset, section1Offset, section1Size) == gpUpgrade_StatusSuccess)
        {
            if(gpUpgrade_FlashCompare(GP_MM_FLASH_ALT_START + section1Offset, section1Offset, section1Size))
            {
                break;
            }
        }
    }

    /* Install image part 2 if needed */
    if (section2Offset != EXTENDED_USER_LICENSE_SECTION_NOT_IN_USE)
    {
        retries = GP_UPGRADE_UPGRADE_MAX_RETRIES;
        while(retries--)
        {
            if(gpUpgrade_FlashInstallImage(GP_MM_FLASH_ALT_START + section2Offset, section2Offset, section2Size) == gpUpgrade_StatusSuccess)
            {
                if(gpUpgrade_FlashCompare(GP_MM_FLASH_ALT_START + section2Offset, section2Offset, section2Size))
                {
                    break;
                }
            }
        }
    }

    /* Install user license, copy from internal flash! */
    retries = GP_UPGRADE_UPGRADE_MAX_RETRIES;
    gpUpgrade_SetFlashLoadSource(gpUpgrade_FlashLoadSourceInternal);
    while(retries--)
    {
        if(gpUpgrade_FlashInstallImage(appImageLowerFlashStart, externalUserLicenseAddr, LOADED_USER_LICENSE_TOTAL_SIZE + EXTENDED_USER_LICENSE_TOTAL_SIZE) == gpUpgrade_StatusSuccess)
        {
            if(gpUpgrade_FlashCompare(appImageLowerFlashStart, externalUserLicenseAddr, LOADED_USER_LICENSE_TOTAL_SIZE + EXTENDED_USER_LICENSE_TOTAL_SIZE))
            {
                gpUpgrade_SetFlashLoadSource(gpUpgrade_FlashLoadSourceExternal);
                return gpUpgrade_StatusSuccess;
            }
        }
    }

    gpUpgrade_SetFlashLoadSource(gpUpgrade_FlashLoadSourceExternal);
    return gpUpgrade_StatusFailedVerify;
}

#elif defined(GP_UPGRADE_DIVERSITY_COMPRESSION)

#if !defined(GP_DIVERSITY_APPUC_FW_HEADER)
static gpUpgrade_Status_t Upgrade_InstallImage()
{
    UInt8 retries = GP_UPGRADE_UPGRADE_MAX_RETRIES;

    UInt32 comprSection1Offset, comprSection1Size, comprSection1Addr;
    UInt32 comprSection2Offset, comprSection2Size;
    UInt32 otaSectionAddr;
    UInt32 AppLoadCompMW = LOADED_USER_LICENSE_LOAD_COMPLETED_MAGIC_WORD;
#if defined(GP_UPGRADE_DIVERSITY_DUAL_BOOT)
    uint32_t appVppAddr;
#endif
    gpHal_FlashError_t res = gpHal_FlashError_Success;

    const UInt32 compressedUserLicenseAddr = (UInt32)&upgrade_image_user_license_start__;

    // FIXME: return specific read error
    res = gpHal_FlashRead(compressedUserLicenseAddr + EXTENDED_USER_LICENSE_SECTION_1_START_ADDRESS_OFFSET_OFFSET, sizeof(UInt32), (UInt8*)&comprSection1Offset);

    if (res != gpHal_FlashError_Success)
    {
        return gpUpgrade_StatusFailedVerify;
    }
    res = gpHal_FlashRead(compressedUserLicenseAddr + EXTENDED_USER_LICENSE_SECTION_1_SIZE_OFFSET, sizeof(UInt32), (UInt8*)&comprSection1Size);
    if (res != gpHal_FlashError_Success)
    {
        return gpUpgrade_StatusFailedVerify;
    }
    res = gpHal_FlashRead(compressedUserLicenseAddr + EXTENDED_USER_LICENSE_SECTION_2_START_ADDRESS_OFFSET_OFFSET, sizeof(UInt32), (UInt8*)&comprSection2Offset);
    if (res != gpHal_FlashError_Success)
    {
        return gpUpgrade_StatusFailedVerify;
    }
    res = gpHal_FlashRead(compressedUserLicenseAddr + EXTENDED_USER_LICENSE_SECTION_2_SIZE_OFFSET, sizeof(UInt32), (UInt8*)&comprSection2Size);
    if (res != gpHal_FlashError_Success)
    {
        return gpUpgrade_StatusFailedVerify;
    }
#if defined(GP_UPGRADE_DIVERSITY_DUAL_BOOT)
    res = gpHal_FlashRead(compressedUserLicenseAddr + USER_LICENSE_VPP_OFFSET, sizeof(UInt32), (UInt8*)&appVppAddr);
    if(res != gpHal_FlashError_Success)
    {
        return gpUpgrade_StatusFailedVerify;
    }
#endif

    // Set addresses of compressed sections
    comprSection1Addr = GP_MM_FLASH_ALT_START + comprSection1Offset;

    // Validate the lzma image header
    if (lzma_IsValidInput((UInt8*)(comprSection1Addr), comprSection1Size) != lzma_ResultSuccess)
    {
        return gpUpgrade_StatusPreCheckFailed;
    }

    // Fetch decompressed image size from the compressed image header
    UInt32 decompressedSize = lzma_GetDecompressedSize((UInt8*)(comprSection1Addr), comprSection1Size);

    // Basic check, make sure that the decompressed image will not overwrite the ota area with the compressed image
    if (comprSection2Offset != EXTENDED_USER_LICENSE_SECTION_NOT_IN_USE)
    {
        otaSectionAddr = GP_MM_FLASH_ALT_START + comprSection2Offset;
    }
    else
    {
        otaSectionAddr = comprSection1Addr - FLASH_SECTOR_SIZE;
    }
    if ((appImageLowerFlashStart + decompressedSize) > (otaSectionAddr))
    {
        return gpUpgrade_StatusPreCheckFailed;
    }

    // Determine section sizes to erase
#if !defined(GP_DIVERSITY_GPHAL_XP4002)
    UInt16 numSectors_section1 = ((decompressedSize) % FLASH_SECTOR_SIZE) == 0 ?
        ((decompressedSize) / FLASH_SECTOR_SIZE) :
        ((decompressedSize) / FLASH_SECTOR_SIZE) + 1;
    UInt16 numSectors_section2 = ((comprSection2Size) % FLASH_SECTOR_SIZE) == 0 ?
        ((comprSection2Size) / FLASH_SECTOR_SIZE) :
        ((comprSection2Size) / FLASH_SECTOR_SIZE) + 1;
#endif // GP_DIVERSITY_GPHAL_XP4002
    // Validate the output buffer is aligned
    if (lzma_IsValidOutput((UInt8*)appImageLowerFlashStart) != lzma_ResultSuccess)
    {
        return gpUpgrade_StatusPreCheckFailed;
    }

#if !defined(GP_DIVERSITY_GPHAL_XP4002)
    /* Wipe all related areas */
    gpUpgrade_FlashErase(appImageLowerFlashStart, numSectors_section1);
#endif // GP_DIVERSITY_GPHAL_XP4002

    if(comprSection2Offset != EXTENDED_USER_LICENSE_SECTION_NOT_IN_USE && comprSection2Size != 0)
    {
#if !defined(GP_DIVERSITY_GPHAL_XP4002)
        gpUpgrade_FlashErase(GP_UPGRADE_APP_JUMP_TABLE_ADDR(appImageLowerFlashStart), numSectors_section2);
#endif // GP_DIVERSITY_GPHAL_XP4002
        /* Install jump tables */
        while(retries--)
        {
            if(gpUpgrade_FlashInstallImage(GP_UPGRADE_APP_JUMP_TABLE_ADDR(appImageLowerFlashStart), GP_MM_FLASH_ALT_START + comprSection2Offset, comprSection2Size) == gpUpgrade_StatusSuccess)
            {
                if(gpUpgrade_FlashCompare(GP_UPGRADE_APP_JUMP_TABLE_ADDR(appImageLowerFlashStart), GP_MM_FLASH_ALT_START + comprSection2Offset, comprSection2Size))
                {
                    break;
                }
            }
        }
        retries = GP_UPGRADE_UPGRADE_MAX_RETRIES;
    }

    /* Install application image with license */
    HAL_SET_MCU_CLOCK_SPEED(GP_WB_ENUM_CLOCK_SPEED_M64);
    lzma_result lzmares = lzma_ResultDataError;
    while(retries--)
    {
#if defined(GP_UPGRADE_DIVERSITY_DUAL_BOOT) &&                                                                         \
    defined(GP_DIVERSITY_GPHAL_XP4002)
        // Application address for OTA must be appropriate for primary and secondary applications
        lzmares = lzma_Decode((UInt8*)comprSection1Addr, comprSection1Size,
                              (UInt8*)(appVppAddr << 8) - NVM_USER_LICENSE_OFFSET);
#else
        lzmares = lzma_Decode((UInt8*)comprSection1Addr, comprSection1Size, (UInt8*)appImageLowerFlashStart);
#endif
        if(lzmares == lzma_ResultSuccess)
        {
            // Still need to set the program loaded magic word, the license got extracted with the app and the MW is
            // therefore not yet set
            if(gpHal_FlashProgramSector(appImageLowerFlashStart + LOADED_USER_LICENSE_LOAD_COMPLETED_MAGIC_WORD_OFFSET,
                                        sizeof(AppLoadCompMW), (UInt8*)&AppLoadCompMW) == gpHal_FlashError_Success)
            {
                HAL_SET_MCU_CLOCK_SPEED(GP_WB_ENUM_CLOCK_SPEED_M32);
                return gpUpgrade_StatusSuccess;
            }
            break;
        }
        else
        {
#if defined(GP_DIVERSITY_LOG)
            GP_LOG_PRINTF("ERR: lzma decode error: %ld", 0, lzmares);
#endif
        }
    }
    HAL_SET_MCU_CLOCK_SPEED(GP_WB_ENUM_CLOCK_SPEED_M32);
    if(lzmares == lzma_ResultSuccess)
    {
        return gpUpgrade_StatusSuccess;
    }
    else
    {
        return gpUpgrade_StatusFailedVerify;
    }
}
#endif

#endif

/*****************************************************************************
 *                    Public Function Definitions
 *****************************************************************************/
/* Used in the bootloader build */

/** @brief This function returns type of pending image for installation. Intended for bootloader implementation.
 *   @return pending                  Returns:
 *   @li @c gpUpgrade_ImagePending_NoImage                           No pending image upgrade found
 *   @li @c gpUpgrade_ImagePending_LoadedUpperFlashImage             Found upgrade image loaded in upper flash
 *   @li @c gpUpgrade_ImagePending_LoadedLowerAndUpperFlashImages    Found upgrade images loaded in Lower and upper
 * flash
 */
gpUpgrade_ImagePending_t gpUpgrade_PendingImageType(void)
{
    UInt32 lowerFlashAppLoadedMW, upperFlashAppLoadedMW;

#if   defined(GP_UPGRADE_DIVERSITY_USE_EXTSTORAGE) || defined(GP_UPGRADE_DIVERSITY_COMPRESSION)
    /* The user license of the external image is copied to internal flash */
    const UInt32 appImageUpperFlashStart = (UInt32)&upgrade_image_user_license_start__;
#endif
#if defined(GP_DIVERSITY_APPUC_FW_HEADER)
    gpHal_FlashRead(appImageUpperFlashStart + BOOTLOADER_MAILBOX_OTA_ADDRESS_OFFSET, sizeof(lowerFlashAppLoadedMW),
                    (UInt8*)&lowerFlashAppLoadedMW);
    if(lowerFlashAppLoadedMW == 0)
    {
        return gpUpgrade_ImagePending_NoImage;
    }
    else
    {
        return gpUpgrade_ImagePending_LoadedUpperFlashImage;
    }
#endif

    gpHal_FlashRead(appImageLowerFlashStart + USER_LICENSE_PROGRAM_LOADED_MAGIC_WORD_OFFSET, sizeof(UInt32),
                    (UInt8*)&lowerFlashAppLoadedMW);
    gpHal_FlashRead(appImageUpperFlashStart + USER_LICENSE_PROGRAM_LOADED_MAGIC_WORD_OFFSET, sizeof(UInt32),
                    (UInt8*)&upperFlashAppLoadedMW);

#if defined(GP_DIVERSITY_LOG)
    GP_LOG_SYSTEM_PRINTF("LowFSCompMW=%lx UpFSCompMW=%lx", 0, lowerFlashAppLoadedMW, upperFlashAppLoadedMW);
#endif

    /* If both flash areas have no valid load completed magic word, it
     * could be the first time an application is loaded into Flash and no
     * new firmware images have been downloaded yet
     */
    if((lowerFlashAppLoadedMW != USER_LICENSE_PROGRAM_LOADED_MAGIC_WORD) &&
       (upperFlashAppLoadedMW != USER_LICENSE_PROGRAM_LOADED_MAGIC_WORD))
    {
        return gpUpgrade_ImagePending_NoImage;
    }
    else if(upperFlashAppLoadedMW == USER_LICENSE_PROGRAM_LOADED_MAGIC_WORD)
    {
        return gpUpgrade_ImagePending_LoadedUpperFlashImage;
    }
    else
    {
#if defined(GP_DIVERSITY_LOG)
        GP_LOG_SYSTEM_PRINTF("Upgrade image NOT loaded", 0);
#endif
        return gpUpgrade_ImagePending_NoImage;
    }
}
#if   defined(GP_DIVERSITY_APPUC_FW_HEADER)
gpUpgrade_Status_t gpUpgrade_AppLicenseInstallImage(void)
{
    UInt8 retries = GP_UPGRADE_UPGRADE_MAX_RETRIES;
    UInt32 otaAddress;
    UInt32 comprSection1Addr, comprSection1Size;
    UInt32* OtaFirmwareHeader;
    UInt32 bootloaderMailboxAddress = (UInt32)&upgrade_image_user_license_start__;
    gpHal_FlashError_t res = gpHal_FlashError_Success;
#if defined(GP_UPGRADE_DIVERSITY_DUAL_BOOT)
    uint32_t appVppAddr;
#endif

    res = gpHal_FlashRead(bootloaderMailboxAddress + BOOTLOADER_MAILBOX_OTA_ADDRESS_OFFSET, sizeof(otaAddress),
                          (UInt8*)&otaAddress);
    if(res != gpHal_FlashError_Success)
    {
        return gpUpgrade_StatusPreCheckFailed;
    }

    OtaFirmwareHeader = (UInt32*)otaAddress;

#if defined(GP_UPGRADE_DIVERSITY_DUAL_BOOT)
    res = gpHal_FlashRead(bootloaderMailboxAddress + BOOTLOADER_MAILBOX_BOOT_ADDRESS_OFFSET, sizeof(UInt32),
                          (UInt8*)&appVppAddr);
    if(res != gpHal_FlashError_Success)
    {
        return gpUpgrade_StatusPreCheckFailed;
    }
#endif

    if(OtaFirmwareHeader[APPUC_FW_HEADER_IMAGE_TYPE_OFFSET / 4] != APPUC_FW_HEADER_IMAGE_TYPE_COMPRESSED_APP)
    {
        return gpUpgrade_StatusPreCheckFailed;
    }
    comprSection1Size = OtaFirmwareHeader[APPUC_FW_HEADER_COMPRESSED_SIZE_OFFSET / 4];
    if(comprSection1Size == 0)
    {
        return gpUpgrade_StatusPreCheckFailed;
    }

    comprSection1Addr = (otaAddress + 0x200);
    // Validate the lzma image header
    if(lzma_IsValidInput((UInt8*)(comprSection1Addr), comprSection1Size) != lzma_ResultSuccess)
    {
        return gpUpgrade_StatusPreCheckFailed;
    }

    // Fetch decompressed image size from the compressed image header
    //    UInt32 decompressedSize = lzma_GetDecompressedSize((UInt8*)comprSection1Addr, comprSection1Size);

    // Validate the output buffer is aligned
    if(lzma_IsValidOutput((UInt8*)appImageLowerFlashStart) != lzma_ResultSuccess)
    {
        return gpUpgrade_StatusPreCheckFailed;
    }

    /* Install application image with license */
    HAL_SET_MCU_CLOCK_SPEED(GP_WB_ENUM_CLOCK_SPEED_M64);
    lzma_result lzmares = lzma_ResultDataError;
    while(retries--)
    {
        lzmares = lzma_Decode((UInt8*)comprSection1Addr, comprSection1Size, (UInt8*)appImageLowerFlashStart);
        if(lzmares == lzma_ResultSuccess)
        {
            HAL_SET_MCU_CLOCK_SPEED(GP_WB_ENUM_CLOCK_SPEED_M32);
            return gpUpgrade_StatusSuccess;
            break;
        }
        else
        {
#if defined(GP_DIVERSITY_LOG)
            GP_LOG_PRINTF("ERR: lzma decode error: %ld", 0, lzmares);
#endif
        }
    }
    HAL_SET_MCU_CLOCK_SPEED(GP_WB_ENUM_CLOCK_SPEED_M32);
    if(lzmares == lzma_ResultSuccess)
    {
        return gpUpgrade_StatusSuccess;
    }
    else
    {
        return gpUpgrade_StatusFailedVerify;
    }
}
#elif defined(GP_UPGRADE_DIVERSITY_USE_EXTSTORAGE) || defined(GP_UPGRADE_DIVERSITY_COMPRESSION)
gpUpgrade_Status_t gpUpgrade_AppLicenseInstallImage(void)
{
    gpUpgrade_Status_t status;

    /* The user license of the external image is copied to internal flash */
    const UInt32 appImageUpperFlashStart = (UInt32)&upgrade_image_user_license_start__;
    UInt32 upperFlashAppCrc;

    gpHal_FlashRead(appImageUpperFlashStart + USER_LICENSE_CRC_VALUE_OFFSET, sizeof(UInt32), (UInt8*)&upperFlashAppCrc);

    // Check the CRC of the upgrade image
    if(upperFlashAppCrc != gpUpgrade_HashImageCrc(appImageUpperFlashStart))
    {
#if defined(GP_DIVERSITY_LOG)
        GP_LOG_SYSTEM_PRINTF("Failed CRC don't upgrade", 0);
#endif
        return gpUpgrade_StatusPreCheckFailed;
    }
    else
    {
#if defined(GP_DIVERSITY_LOG)
        GP_LOG_SYSTEM_PRINTF("Image CRC OK", 0);
#endif
    }

    status = Upgrade_InstallImage();
    if(gpUpgrade_StatusSuccess != status)
    {
#if defined(GP_DIVERSITY_LOG)
        GP_LOG_SYSTEM_PRINTF("ERR: Install image status %d", 0, status);
#endif
    }
    else
    {
#if defined(GP_DIVERSITY_LOG)
        GP_LOG_SYSTEM_PRINTF("Install image OK", 0);
#endif
    }
    return status;
}
#endif
