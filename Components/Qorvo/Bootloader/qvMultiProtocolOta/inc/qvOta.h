/*
 * Copyright (c) 2020, Qorvo Inc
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

/** @file "qvOta.h"
 *
 *  CHIP wrapper OTA Upgrade API
 *
 *  Declarations of the OTA specific public functions and enumerations of qvCHIP.
 */

#ifndef _QVCHIP_OTA_H_
#define _QVCHIP_OTA_H_

/*****************************************************************************
 *                    Includes Definitions
 *****************************************************************************/

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/*****************************************************************************
 *                    Macro Definitions
 *****************************************************************************/

#define CONTENT_HASH_SIZE (32)

#define QVCHIP_OTA_MAX_IMAGES (4)

#define PRIMARY_HEADER_SIGNATURE_SIZE (256)

/*****************************************************************************
 *                    Enum Definitions
 *****************************************************************************/

/** @enum qvOta_ImageType_t */
//@{
#define qvOta_ImageTypeInvalid              0x00
#define qvOta_ImageTypePrimaryApplication   0xF0
#define qvOta_ImageTypeSecureElement        0xF1
#define qvOta_ImageTypeBootloader           0xF2
#define qvOta_ImageTypeSecondaryApplication 0xF3
/** @typedef qvOta_ImageType_t
    @brief Type of an image contained in OTA package

    @li @c qvOta_ImageTypePrimaryApplication        Primary application image type (e.g. Matter).
    @li @c qvOta_ImageTypeSecureElement             Secure Element image type.
    @li @c qvOta_ImageTypeBootloader                Bootloader image type.
    @li @c qvOta_ImageTypeSecondaryApplication      Secondary application image type (e.g. Zigbee).
*/
typedef uint32_t qvOta_ImageType_t;
//@}

/** @enum qvOta_ImageDownloadState_t */
//@{
#define qvOta_DownloadNotStarted 0x00
#define qvOta_DownloadIgnored    0x01
#define qvOta_DownloadInProgress 0x02
#define qvOta_PendingApply       0x03
#define qvOta_DownloadCompleted  0x04
/** @typedef qvOta_ImageDownloadState_t
    @brief State of OTA download for a binary image

    @li @c qvOta_DownloadNotStarted       Download not started yet.
    @li @c qvOta_DownloadIgnored          Download for this image will be skipped.
    @li @c qvOta_DownloadInProgress       Download is in progress.
    @li @c qvOta_PendingApply             Download is completed and we rebooted to flash the new image.
    @li @c qvOta_DownloadCompleted        Download was completed.
*/
typedef uint8_t qvOta_ImageDownloadState_t;
//@}

/** @enum qvOta_Status_t */
//@{
#define qvOta_StatusSuccess               0x00
#define qvOta_StatusFailedChecksumError   0x01
#define qvOta_StatusFailedVerify          0x02
#define qvOta_StatusFailedVersionError    0x03
#define qvOta_StatusFailedProgramError    0x04
#define qvOta_StatusFailedRescueInstalled 0x05
#define qvOta_StatusWriteError            0x06
#define qvOta_StatusInvalidAddress        0x07
#define qvOta_StatusOutOfRange            0x08
#define qvOta_StatusStoreImageFailed      0x09
#define qvOta_StatusLoadImageFailed       0x0A
#define qvOta_StatusParseFailed           0x0B
#define qvOta_StatusInvalidImage          0x0C
#define qvOta_StatusPreCheckFailed        0x0D
#define qvOta_StatusInvalidParam          0x0E
#define qvOta_StatusIncorrectState        0x0F
#define qvOta_StatusFailedAllocation      0x10
#define qvOta_StatusIncompleteHeader      0x11
/** @typedef qvOta_Status_t
    @brief General return status for all functions of this API

    @li @c qvOta_StatusSuccess               The requested operation was completed successfully.
    @li @c qvOta_StatusFailedChecksumError   The requested operation failed due to checksum error.
    @li @c qvOta_StatusFailedVerify          The image verification failed.
    @li @c qvOta_StatusFailedVersionError    Version is not newer then currently running.
    @li @c qvOta_StatusFailedProgramError    The requested operation failed due to program error.
    @li @c qvOta_StatusFailedRescueInstalled Failed rescue image installment.
    @li @c qvOta_StatusWriteError            Failed to write to ota area.
    @li @c qvOta_StatusInvalidAddress        Unexpected Address.
    @li @c qvOta_StatusOutOfRange            Trying to access an address that is outside the range.
    @li @c qvOta_StatusStoreImageFailed      Failure in storing the image.
    @li @c qvOta_StatusLoadImageFailed       Failure in loading the image.
    @li @c qvOta_StatusParseFailed           Failure in parsing the image.
    @li @c qvOta_StatusInvalidImage          Invalid image.
    @li @c qvOta_StatusPreCheckFailed        Upgrade image pre-wipe check failed.
    @li @c qvOta_StatusInvalidParam          Pointer passed as an argument is NULL.
    @li @c qvOta_StatusIncorrectState        The algorithm ended up in an unexpected state.
    @li @c qvOta_StatusFailedAllocation      Memory allocation failed.
    @li @c qvOta_StatusIncompleteHeader      The header is incomplete, not enough data received.
*/
typedef uint8_t qvOta_Status_t;
//@}

/*****************************************************************************
 *                    Macro Definitions
 *****************************************************************************/

/*****************************************************************************
 *                    Functional Macro Definitions
 *****************************************************************************/

/*****************************************************************************
 *                    Type Definitions
 *****************************************************************************/

/*! Attribute structure */
typedef struct {
    uint16_t vendorId;             /*! VendorId info from image header */
    uint16_t productId;            /*! ProductId info from image header */
    uint32_t softwareVersion;      /*! Software version of the binary */
    uint32_t minApplicableVersion; /*! Minimum running software version to be compatible with the OTA image */
    uint32_t maxApplicableVersion; /*! Maximum running software version to be compatible with the OTA image */
} qvOta_ImageHeader_t;

/*! OTA sub-image structure definition for the multi-image OTA download */
typedef struct __attribute__((packed)) {
    qvOta_ImageType_t imageIdentifier;      /*! Image type identifier */
    uint32_t imageSize;                     /*! Size in bytes of the content starting at data offset */
    uint32_t imageVersion;                  /*! Image version */
    uint32_t dataOffset;                    /*! Offset of the image data in the package structure */
    uint8_t contentHash[CONTENT_HASH_SIZE]; /*! Hash over the image content to check integrity */
} qvOta_SubImageHeader_t;

/*! Overall structure for OTA download to store in NVM */
typedef struct {
    // Fixed side - this data will not change
    uint32_t blockSize;              // Store OTA block size in NVM structure
    uint64_t lastUsedProviderNodeID; // Store information about last used provider for next query
    uint16_t lastUsedProviderEndpoint;
    uint8_t lastUsedProviderFabricIndex;
    qvOta_SubImageHeader_t imageHeaders[QVCHIP_OTA_MAX_IMAGES];
    // Dynamic side - this data will change as OTA upgrade progresses
    uint8_t currentImageIndex; // Index of the currently processing image
    qvOta_ImageDownloadState_t imageState[QVCHIP_OTA_MAX_IMAGES];
} qvOta_ProgressStorage_t;

/** @pointer to function qvOta_ImageValidationCback_t
 *  @brief Application API: Pointer to callback for header validation.
 */
typedef bool (*qvOta_HeaderValidationCback_t)(qvOta_ImageHeader_t imageHeader);

/** @pointer to function qvOta_UpgradeHandledCback_t
 *  @brief Application API: Pointer to callback for upgrade complete.
 */
typedef void (*qvOta_UpgradeHandledCback_t)(bool upgradeHandled, qvOta_Status_t upgradeStatus);

/** @pointer to function qvOta_EraseCompleteCback_t
 *  @brief Application API: Pointer to callback for erase complete.
 */
typedef void (*qvOta_EraseCompleteCback_t)(void);

/*****************************************************************************
 *                    Public Function Prototypes
 *****************************************************************************/

#ifdef __cplusplus
extern "C" {
#endif

/*****************************************************************************
 *                    Flash API
 *****************************************************************************/

/** @brief Application API: call validation callback from application, if defined, or return False.
 */
bool qvOta_ValidateImage(qvOta_ImageHeader_t imageHeader);

/** @brief Application API: erase the OTA area (blocking).
 */
void qvOta_EraseArea(void);

/** @brief Application API: start non-blocking erase of the OTA area.
 *
 *   @param cb                        Pointer to erase complete callback
 */
void qvOta_StartEraseArea(qvOta_EraseCompleteCback_t cb);

/** @brief Application API: get total size of the OTA upgrade area.
 *
 *   @return size Number of bytes in the OTA upgrade area.
 */
uint32_t qvOta_GetAreaSize(void);

/** @brief Application API: initialize CRC so a writing operation can start.
 */
void qvOta_StartWrite(void);

qvOta_Status_t qvOta_GetHash(uint8_t* calculated_hash, uint32_t length);
/** @brief Application API: write chunk of data to external or internal storage device and update CRC.
 *
 *   @param offset                    offset of the data chunk.
 *   @param length                    Number of bytes to write.
 *   @param dataChunk                 Pointer to the data to write.
 *   @return result
 */
qvOta_Status_t qvOta_WriteChunk(uint32_t offset, uint16_t length, uint8_t* dataChunk);

/** @brief Application API: read chunk of data from external or internal storage device.
 *
 *   @param offset                    Offset of the data to read.
 *   @param length                    Number of bytes to read.
 *   @param dataChunk                 Pointer to the buffer to store read data.
 *   @return result
 */
qvOta_Status_t qvOta_ReadChunk(uint32_t offset, uint16_t length, uint8_t* dataChunk);

/** @brief Application API: get current value of CRC.
 *
 *   @return crcValue
 */
uint32_t qvOta_GetCrc(void);

/** @brief Application API: set the value of CRC.
 *
 *   @param crcValue
 */
void qvOta_SetCrc(uint32_t crcValue);

/** @brief Application API: set the new pending image information for the User Mode Bootloader.
 *
 *   This writes the flag that there is a image available in flash. The User Mode Bootloader
 *   inspects this information to determine whether to carry out an update, and if so where to find the update image.
 *
 *   @return status                   qvOta_StatusSuccess if the pending image set is successful,
 *                                    qvOta_StatusStoreImageFailed if the pending image set failed
 */
qvOta_Status_t qvOta_SetPendingImage(void);

/** @brief Application API: set the new pending image information for the User Mode Bootloader upgrade
 *
 *   This writes the flag that there is a image available in flash. The SE will
 *   inspect this information to determine whether to carry out an update, and if so where to find the update image.
 *
 *   @return status                   qvOta_StatusSuccess if the pending image set is successful,
 *                                    qvOta_StatusStoreImageFailed if the pending image set failed
 */
qvOta_Status_t qvOta_SetPendingBootloader();

/** @brief Application API: set the new pending image information for the Secure Element upgrade
 *
 *   This writes the flag that there is a image available in flash. The SE will
 *   inspect this information to determine whether to carry out an update, and if so where to find the update image.
 *
 *   @return status                   qvOta_StatusSuccess if the pending image set is successful,
 *                                    qvOta_StatusStoreImageFailed if the pending image set failed
 */
qvOta_Status_t qvOta_SetPendingSecureElement(void);
/** @brief Application API: this function stores an application callback to be
 *  invoked when the initialisation is done if an upgrade is handled.
 *
 *   The callback informs the application of the result of the update.
 *
 *   @return status                   qvOta_StatusSuccess if the pending image set is successful,
 *                                    qvOta_StatusStoreImageFailed if the pending image set failed
 */
void qvOta_SetUpgradeHandledCb(qvOta_UpgradeHandledCback_t upgradeHandledCb);

/** @brief Application API: this function stores an application callback to be
 *   invoked when an image download starts to validate the image header according to
 *   application specific criteria.
 *
 *   The callback does the validation and returns True or False, depending on if the image
 *   is accepted or not.
 *
 *   @param headerValidationCb     Parameter containing the pointer to the header validation callback
 */
void qvOta_SetHeaderValidationCb(qvOta_HeaderValidationCback_t headerValidationCb);

/** @brief Application API: trigger a hardware reset that will jump to the bootloader (to execute update).
 */
void qvOta_Reset(void);

/** @brief Application API: verifies image content with a hash. There are no parameters, as
 *                          qvOta_ layer already has all the information about current image.
 *
 *  @return true on success
 */
bool qvOta_VerifyContentHash();

/** @brief Application API: validates the header signature contained in the header and stored
 *                          information from the header into OTA progress structures.
 *
 *  @param header                        pointer to header data to be validated and stored
 *  @param data_size                     size in bytes of the data pointed by header pointer
 *  @param header_size                   size in bytes of the header consumed
 *  @param public_key                    pointer to data containing public key
 *  @param public_key_size               size in bytes of the data pointed by public key pointer
 *
 *  @return true on success
 */
qvOta_Status_t qvOta_ValidateandStoreHeader(const uint8_t* header, uint16_t data_size, uint16_t* header_size,
                                            const uint8_t* public_key, size_t public_key_size);

/** @brief Application API: returns a boolean result indicating if an OTA download is currently
 *                          in progress, based on the values in the progress info structure.
 *
 *  @return true if a download is in progress, false otherwise
 */
bool qvOta_ImageDownloadInProgress(void);

/** @brief Application API: changes the image state for the image at current index.
 *
 *  @param newState                     can take values from qvOta_ImageDownloadState_t enum
 */
void qvOta_SetImageState(qvOta_ImageDownloadState_t newState);

/** @brief Application API: returns the maximum size of the header that can be used in OTA upgrade.
 *
 *  @return uint16_t                    maximum size of the header in bytes
 */
uint16_t qvOta_GetMaxHeaderSize(void);

/** @brief Application API: store OTA block size in progress info structure.
 *
 *  @param blockSize                     block size in bytes for OTA transfer
 */
void qvOta_SetBlockSize(uint32_t blockSize);

/** @brief Application API: returns the OTA block size.
 *
 *  @return uint32_t                     block size in bytes for OTA transfer
 */
uint32_t qvOta_GetBlockSize(void);

/** @brief Application API: stores into the OTA progress structure information about last used provider.
 *
 *  @param nodeId                        Pointer to memory area for Matter Node ID of last used provider
 *  @param endpoint                      Pointer to memory area for Matter endpoint of last used provider
 *  @param fabricIndex                   Pointer to memory area for Matter fabric index of last used provider
 */
void qvOta_SetLastProvider(uint64_t nodeId, uint16_t endpoint, uint8_t fabricIndex);

/** @brief Application API: retrieves from progress structure information about last used provider.
 *
 *  @param nodeId                        Pointer to memory area for Matter Node ID of last used provider
 *  @param endpoint                      Pointer to memory area for Matter endpoint of last used provider
 *  @param fabricIndex                   Pointer to memory area for Matter fabric index of last used provider
 *
 *  @return true on success
 */
bool qvOta_GetLastProvider(uint64_t* nodeId, uint16_t* endpoint, uint8_t* fabricIndex);

/** @brief Application API: returns the index of the current image and loads into the parameters
 *                          more data about the current image in progress.
 *
 *  @param imageHeader                   pointer to load a structure containing header information
 *                                        about the current image
 *  @param imageState                    pointer to load information about the current state of the
 *                                        currently downloading image
 *
 *  @return uint8_t                      index of the next image in the progress structure array
 */
uint8_t qvOta_GetCurrentImage(qvOta_SubImageHeader_t* imageHeader, qvOta_ImageDownloadState_t* imageState);

/** @brief Application API: progress current image index in the OTA progress info structure.
 *
 *  @return uint8_t                      index of the next image in the progress structure array
 */
uint8_t qvOta_GoNextImage(void);

/** @brief Application API: clear the progress info structure.
 */
void qvOta_ResetProgressInfo(void);

#if defined(QPG6200) // Use GN define
/** @brief Application API: get the version of a bootloader image
 * @param version output written
 * @param app_changelist_specifier output written
 * @param version bootloader image to read, for active bootloader use NULL
 *
 * @return true on success
 */
bool qvOta_GetBootloaderVersion(uint32_t* version, uint32_t* app_changelist_specifier, const void* bootloader_header);

/** @brief compare bootloader versions
 * @param version_a, app_changelist_specifier_a first comparison input
 * @param version_b, app_changelist_specifier_b second comparison input
 *
 * @return integer  a > b -> >=1
 *                  a == b -> 0
 *                  b > a -> <=-1
 */
int qvOta_CompareBootloaderVersion(const uint32_t version_a, const uint32_t app_changelist_specifier_a,
                                   const uint32_t version_b, const uint32_t app_changelist_specifier_b);

/** @brief Application API: get the version of a secure element image.
 * @param version output written
 *
 * @return true on success
 */

bool qvOta_GetSecureElementVersion(uint32_t* version);

/** @brief Application API: get the version of the running application from header info in the binary.
 *  @param app_type      identifies primary or secondary application
 *  @param version_word  memory area to get the version information as 4 bytes
 *
 *  @return true on success
 */
bool qvOta_GetApplicationVersionFromHeader(qvOta_ImageType_t app_type, uint32_t* version_word);
#endif
#ifdef __cplusplus
}
#endif //__cplusplus

#endif //_QVCHIP_OTA_H_
