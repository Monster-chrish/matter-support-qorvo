/*
 * Copyright (c) 2017-2020, Qorvo Inc
 *
 * radio_qorvo.c
 *   This file contains the implementation of the qorvo radio api for openthread.
 *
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

#define GP_COMPONENT_ID GP_COMPONENT_ID_QVOT

/*****************************************************************************
 *                    Logging options and shortcuts
 *****************************************************************************/

// #define GP_LOCAL_LOG

#define LOG_PREFIX               "[Q] Radio---------: "
#define LOG_EXT_ADDRESS          "%02x:%02x:%02x:%02x:%02x:%02x:%02x:%02x"
#define LOG_EXT_ADDRESS_VALUE(x) (x)[0], (x)[1], (x)[2], (x)[3], (x)[4], (x)[5], (x)[6], (x)[7]

/*****************************************************************************
 *                    Debug options
 *****************************************************************************/

/* Overall debug flag, required to enable one of the below, more specific features
 */
// #define QVOT_DEBUG // (uncomment or set on the cmd line when building)


#define GP_LOG_CSL_PRINTF GP_LOG_PRINTF

/*****************************************************************************
 *                    Includes Definitions
 *****************************************************************************/

#include "platform_qorvo.h"
#include <openthread/platform/radio.h>
#include <openthread/platform/diag.h>

#include "global.h"
#include "radio_qorvo.h"
#include "radio_qorvo_defs.h"
#include "alarm_qorvo.h"
#include "gpAssert.h"
#include "gpEncryption.h"
#include "gpLog.h"
#include "gpMacCore.h"
#include "gpMacCore_defsDefines.h"
#include "gpMacDispatcher.h"
#include "gpPd.h"
#include "gpSched.h"
#include "gpSched_runOn.h"

#ifdef GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS
#include "regional_settings_qorvo.h"
#endif // GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS

#ifdef QVOT_FILE_LOG
#include <stdio.h>
#endif // QVOT_FILE_LOG

/*****************************************************************************
 *                    Compile Time Verifications
 *****************************************************************************/

#ifndef GP_SCHED_FREE_CPU_TIME
GP_COMPILE_TIME_VERIFY(HAL_DEFAULT_GOTOSLEEP_THRES > 0);
#endif // GP_SCHED_FREE_CPU_TIME

/*****************************************************************************
 *                    Macro Definitions
 *****************************************************************************/

#if(defined(QVOT_MAX_CHILDREN) && QVOT_MAX_CHILDREN > 0)
#define QVOT_FTD 1
#else
#define QVOT_FTD 0
#endif // QVOT_MAX_CHILDREN

#ifndef QVOT_DATA_PENDING_MODE
#define QVOT_DATA_PENDING_MODE gpMacCore_DataPendingModeMac802154
#endif // QVOT_DATA_PENDING_MODE
#if QVOT_FTD && (QVOT_DATA_PENDING_MODE == gpMacCore_DataPendingModeForNonNeighbourDevices)
#define QVOT_NEIGHBOUR_CALLBACK
#endif // QVOT_FTD && (QVOT_DATA_PENDING_MODE == QVOT_DATA_PENDING_MODE_ZIGBEE)

#define CHILD_ID_MASK  0x1FF
#define ROUTER_ID_MASK 0xFC00

#define QVOT_IS_MAC_2015_FRAME(frameControl)                                                                           \
    (gpMacCore_MacVersion2015 == (MACCORE_FRAMECONTROL_FRAMEVERSION_GET((frameControl))))
#define QVOT_IS_ACK_FRAME(frameControl)                                                                                \
    (gpMacCore_FrameTypeAcknowledge == (MACCORE_FRAMECONTROL_FRAMETYPE_GET((frameControl))))
#define QVOT_ACKED_WITH_FP(frameControl)    (MACCORE_FRAMECONTROL_FRAMEPENDING_GET((frameControl)))
#define QVOT_SECURITY_ENABLED(frameControl) (MACCORE_FRAMECONTROL_SECURITY_GET((frameControl)))
#define QVOT_FRAME_GET_FCTRL(psdu)          ((uint16_t)(((psdu)[1] << 8) + (psdu)[0]))
#define QVOT_FRAME_GET_PANID(psdu)          ((uint16_t)(((psdu)[4] << 8) + (psdu)[3]))
#define QVOT_IS_ROUTER_ADDRESS(short_addr)  (((short_addr)&CHILD_ID_MASK) == 0)
#define QVOT_IS_CHILD_ADDRESS(short_addr)   (((short_addr)&CHILD_ID_MASK) != 0)

#ifdef GP_MACCORE_DIVERSITY_TIMEDTX
#ifndef QVOT_CSL_TX_OFFSET
#define QVOT_CSL_TX_OFFSET 0
#endif // QVOT_CSL_TX_OFFSET
#endif // GP_MACCORE_DIVERSITY_TIMEDTX

#ifdef GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS
#define QVOT_REGION_DEFAULT ISO3166_TO_UINT16(CountryCode_WorldWide)
#endif // GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS

#ifdef GP_MACCORE_DIVERSITY_TIMEDTX
#ifndef QVOT_CSL_TX_OFFSET
#define QVOT_CSL_TX_OFFSET 0
#endif // QVOT_CSL_TX_OFFSET
#endif // GP_MACCORE_DIVERSITY_TIMEDTX

/*****************************************************************************
 *                    Static Function Prototypes
 *****************************************************************************/

static void gpMacDispatcher_cbDataIndication(
    const gpMacCore_AddressInfo_t* pSrcAddrInfo, const gpMacCore_AddressInfo_t* pDstAddrInfo, uint8_t dsn,
    gpMacCore_Security_t* pSecOptions, gpPd_Loh_t pdLoh, gpMacCore_StackId_t stackId);
#ifdef GP_MACCORE_DIVERSITY_SCAN_ORIGINATOR
static void gpMacDispatcher_cbScanConfirm(gpMacCore_Result_t status, gpMacCore_ScanType_t scanType,
                                          uint32_t unscannedChannels, UInt8 resultListSize, UInt8* pResultList,
                                          gpMacCore_StackId_t stackId);
#endif // GP_MACCORE_DIVERSITY_SCAN_ORIGINATOR
static void gpMacDispatcher_cbDataConfirm(gpMacCore_Result_t status, uint8_t msduHandle, gpMacCore_StackId_t stackId);

static void gpMacDispatcher_cbDriverResetIndication(gpMacCore_Result_t status, gpMacCore_StackId_t stackId);

static void gpMacDispatcher_cbSecurityFrameCounterIndication(uint32_t frameCounter, gpMacDispatcher_StackId_t stackId);

static bool qorvoValidStackId(gpMacCore_StackId_t stackId);
static otError qorvoToThreadError(gpMacCore_Result_t res);
static uint8_t qorvoGetFrameCounterIndex(uint8_t* frame);
#ifdef GP_MACCORE_DIVERSITY_RX_WINDOWS
static void qorvoRadioCslDisable(void* arg);
#endif // GP_MACCORE_DIVERSITY_RX_WINDOWS

#ifdef QVOT_NEIGHBOUR_CALLBACK
static void qorvoRadioHandleChild(uint16_t aShortAddress, const uint8_t* aExtAddress, bool add);
#endif // QVOT_NEIGHBOUR_CALLBACK

static uint32_t qorvoRadioReset_Internal(void* arg);

/*****************************************************************************
 *                    Static Data Definitions
 *****************************************************************************/

static const gpMacDispatcher_Callbacks_t mac802154_callbacks = {
    gpMacDispatcher_cbDataIndication,
    gpMacDispatcher_cbDataConfirm,
    NULL, // gpMacDispatcher_cbPollIndication,
    NULL, // gpMacDispatcher_cbPollConfirm,
    NULL, // gpMacDispatcher_cbPurgeConfirm,
    NULL, // gpMacDispatcher_cbBeaconNotifyIndication,
#ifdef GP_MACCORE_DIVERSITY_SCAN_ORIGINATOR
    gpMacDispatcher_cbScanConfirm,
#else
#error "Thread Interfaces MUST perform ED and Active scans"
#endif    // GP_MACCORE_DIVERSITY_SCAN_ORIGINATOR
    NULL, // gpMacDispatcher_cbAssocIndication,
    NULL, // gpMacDispatcher_cbAssocConfirm,
    NULL, // gpMacDispatcher_cbOrphanIndication_t
    NULL, // gpMacDispatcher_cbSecurityFailureCommStatusIndication,
    NULL, // gpMacDispatcher_cbAssociateCommStatusIndication_t
    NULL, // gpMacDispatcher_cbOrphanCommStatusIndication_t
    gpMacDispatcher_cbDriverResetIndication,
    NULL, // gpMacDispatcher_cbPollNotify,
    gpMacDispatcher_cbSecurityFrameCounterIndication};

/*****************************************************************************
 *                    Type Definitions
 *****************************************************************************/

/*****************************************************************************
 *                    Static Data Definitions
 *****************************************************************************/

#ifdef QVOT_FILE_LOG
static FILE* fp = NULL;
#endif // QVOT_FILE_LOG
static otRadioFrame sReceiveFrame;

static uint8_t sTransmitPsdu[OT_RADIO_FRAME_MAX_SIZE];
static uint8_t sReceivePsdu[OT_RADIO_FRAME_MAX_SIZE];
static otError sTransmitStatus;
static uint32_t sFrameCounter;
static bool sFrameCounterSet;

#ifdef QVOT_THREAD_1_2
#define QVOT_THREAD_1_2_ENABLED 1
#else
#define QVOT_THREAD_1_2_ENABLED 0
#endif // QVOT_THREAD_1_2

#ifdef QVOT_THREAD_1_2
static bool qorvoDataConfirmReceived;
static bool qorvoDataIndicationReceived;
#endif // QVOT_THREAD_1_2

static uint32_t qorvoTimePreviousValue;
static uint32_t qorvoTimeWrapAroundCounter;

// Storage of MAC settings changed by OT
static MACAddress_t qorvoOriginalExtendedMac;
static MACAddress_t qorvoRadioExtendedMac;
static uint16_t qorvoRadioPanId;
static uint16_t qorvoRadioShortAddress;
static bool qorvoRadioRxOnWhenIdle;

static uint8_t qorvoScanResult[1];
static uint8_t qorvoThreadChannel;

#define OPENTHREAD_STRING_IDENTIFIER OTHR
static gpMacCore_StackId_t openThreadStackId = GP_MAC_DISPATCHER_INVALID_STACK_ID;


#ifdef GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS
static UInt16 sRegionCode = QVOT_REGION_DEFAULT;
#endif // GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS

/*****************************************************************************
 *                    Public Data Definitions
 *****************************************************************************/

// Accessed from radio.c OpenThread glue
otRadioFrame sTransmitFrame;


#ifdef GP_MACCORE_DIVERSITY_TIMEDTX
const int16_t qorvo_csl_tx_offset = QVOT_CSL_TX_OFFSET;
#endif // GP_MACCORE_DIVERSITY_TIMEDTX

/*****************************************************************************
 *                    Static Function Definitions
 *****************************************************************************/

static inline void runRadioFunction(uint32_t (*func)(void* arg), void* arg)
{
#ifdef GP_DIVERSITY_FREERTOS
    gpSched_RunOn(func, arg);
#else
    func(arg);
#endif // GP_DIVERSITY_FREERTOS
}

#ifdef QVOT_FILE_LOG
static void qorvoOpenLogFile(void)
{
    if(fp == NULL)
    {
        fp = fopen(QVOT_FILE_LOG, "w");
        if(fp == NULL)
        {
            GP_ASSERT_DEV_INT(0);
        }
        gpLog_SetFilePointer((void*)fp);
    }
}
#endif // QVOT_FILE_LOG

static bool qorvoValidStackId(gpMacCore_StackId_t stackId)
{
    bool result = true;
    if(stackId != openThreadStackId)
    {
        GP_LOG_SYSTEM_PRINTF(LOG_PREFIX "CRIT: stackId %u != qorvoStackId %u", 0, stackId, openThreadStackId);
        GP_ASSERT_DEV_INT(0);
        result = false;
    }
    return result;
}

static otError qorvoToThreadError(gpMacCore_Result_t res)
{
    switch(res)
    {
        case gpMacCore_ResultSuccess:
        {
            return OT_ERROR_NONE;
            break;
        }
        case gpMacCore_ResultTransactionOverflow:
        {
            return OT_ERROR_BUSY;
            break;
        }
        case gpMacCore_ResultInvalidParameter:
        {
            return OT_ERROR_INVALID_ARGS;
            break;
        }
        case gpMacCore_ResultChannelAccessFailure:
        {
            return OT_ERROR_CHANNEL_ACCESS_FAILURE;
            break;
        }
        case gpMacCore_ResultNoAck:
        {
            return OT_ERROR_NO_ACK;
            break;
        }
        default:
        {
            return OT_ERROR_GENERIC;
            break;
        }
    }
}

static uint8_t qorvoGetFrameCounterIndex(uint8_t* frame)
{

    uint8_t idx = 4; // FrameControl(2) + SequenceNumber(1) + SecurityHeader(1)

    uint16_t frameControl = QVOT_FRAME_GET_FCTRL(frame);

    // if there is a panid it is in bytes 3 and 4
    // we ignore the possibility of a second panid here
    if(QVOT_FRAME_GET_PANID(frame) == qorvoRadioPanId)
    {
        idx += 2;
    }

    if(MACCORE_FRAMECONTROL_DSTADDRMODE_GET(frameControl) == gpMacCore_AddressModeShortAddress)
    {
        idx += 2;
    }
    else if(MACCORE_FRAMECONTROL_DSTADDRMODE_GET(frameControl) == gpMacCore_AddressModeExtendedAddress)
    {
        idx += 8;
    }

    if(MACCORE_FRAMECONTROL_SRCADDRMODE_GET(frameControl) == gpMacCore_AddressModeShortAddress)
    {
        idx += 2;
    }
    else if(MACCORE_FRAMECONTROL_SRCADDRMODE_GET(frameControl) == gpMacCore_AddressModeExtendedAddress)
    {
        idx += 8;
    }
    return idx;
}

#ifdef GP_MACCORE_DIVERSITY_RX_WINDOWS
static void qorvoRadioCslDisable(void* arg)
{
    NOT_USED(arg);
    gpMacDispatcher_DisableRxWindows(openThreadStackId);
}
#endif // GP_MACCORE_DIVERSITY_RX_WINDOWS

#ifdef QVOT_NEIGHBOUR_CALLBACK
static void qorvoRadioHandleChild(uint16_t aShortAddress, const uint8_t* aExtAddress, bool add)
{
#ifdef GP_LOCAL_LOG
    const char* action = (add) ? "added" : "removed";
#endif // GP_LOCAL_LOG
    if(aExtAddress != NULL)
    {
        if(aShortAddress != GP_MACCORE_SHORT_ADDR_UNALLOCATED)
        {
            GP_LOG_PRINTF(LOG_PREFIX "Child %s: 0x%04x | " LOG_EXT_ADDRESS, 0, action, aShortAddress,
                          LOG_EXT_ADDRESS_VALUE(aExtAddress));
        }
        else
        {
            GP_LOG_PRINTF(LOG_PREFIX "Child %s: " LOG_EXT_ADDRESS, 0, action, LOG_EXT_ADDRESS_VALUE(aExtAddress));
        }
    }
    else
    {
        if(aShortAddress != GP_MACCORE_SHORT_ADDR_UNALLOCATED)
        {
            GP_LOG_PRINTF(LOG_PREFIX "Child %s: 0x%04x", 0, action, aShortAddress);
        }
        else
        {
            GP_LOG_PRINTF(LOG_PREFIX "[E] No valid addresses provided", 0);
            return;
        }
    }

    if(aShortAddress != GP_MACCORE_SHORT_ADDR_UNALLOCATED)
    {
        if(!QVOT_IS_CHILD_ADDRESS(aShortAddress))
        {
            GP_LOG_SYSTEM_PRINTF(LOG_PREFIX "[W] Address 0x%04x is not a child address", 0, aShortAddress);
        }
        gpMacCore_AddressInfo_t addressInfo = {
            .address.Short = aShortAddress, .panId = qorvoRadioPanId, .addressMode = gpMacCore_AddressModeShortAddress};
        if(add)
        {
            gpMacDispatcher_AddNeighbour(&addressInfo, openThreadStackId);
        }
        else
        {
            gpMacDispatcher_RemoveNeighbour(&addressInfo, openThreadStackId);
        }
    }
    if(aExtAddress != NULL)
    {
        gpMacCore_AddressInfo_t addressInfo = {
            .address.Extended = {0, 0}, .panId = qorvoRadioPanId, .addressMode = gpMacCore_AddressModeExtendedAddress};
        for(UInt8 i = 0; i < sizeof(MACAddress_t); i++)
        {
            ((UInt8*)&addressInfo.address.Extended)[i] = aExtAddress[sizeof(MACAddress_t) - i - 1];
        }
        if(add)
        {
            gpMacDispatcher_AddNeighbour(&addressInfo, openThreadStackId);
        }
        else
        {
            gpMacDispatcher_RemoveNeighbour(&addressInfo, openThreadStackId);
        }
    }
}
#endif // QVOT_NEIGHBOUR_CALLBACK

/*****************************************************************************
 *                    gpMacDispatcher callbacks
 *****************************************************************************/

static void gpMacDispatcher_cbDataIndication(
    const gpMacCore_AddressInfo_t* pSrcAddrInfo, const gpMacCore_AddressInfo_t* pDstAddrInfo, uint8_t dsn,
    gpMacCore_Security_t* pSecOptions, gpPd_Loh_t pdLoh, gpMacCore_StackId_t stackId)
{
    /* Note: the cbDataIndication is used for reporting
     * - Received data/command frames
     * - Received Enhanced Acks
     */

    NOT_USED(pSecOptions);
    NOT_USED(pSrcAddrInfo);
    NOT_USED(pDstAddrInfo);
    NOT_USED(dsn);

    if(!qorvoValidStackId(stackId))
    {
        return;
    }

    // Copy packet into OT structure
    gpPd_ReadByteStream(pdLoh.handle, pdLoh.offset, pdLoh.length, &sReceiveFrame.mPsdu[0]);

    // Frame Control bytes of the received frame
    uint16_t fctrlPsdu = (sReceiveFrame.mPsdu[1] << 8) + sReceiveFrame.mPsdu[0];

    sReceiveFrame.mPsdu[pdLoh.length] = 0x00;     // dummy crc byte
    sReceiveFrame.mPsdu[pdLoh.length + 1] = 0x00; // dummy crc byte
    sReceiveFrame.mLength = pdLoh.length + 2;
    sReceiveFrame.mChannel = gpPd_GetRxChannel(pdLoh.handle);
#ifdef QVOT_THREAD_1_2
    UInt32 rxTs = gpPd_GetRxTimestamp(pdLoh.handle);
    sReceiveFrame.mInfo.mRxInfo.mTimestamp =
        (uint64_t)rxTs + ((uint64_t)(qorvoTimeWrapAroundCounter + ((rxTs < qorvoTimePreviousValue ? 1 : 0))) << 32);
#else
    sReceiveFrame.mInfo.mRxInfo.mTimestamp = (uint64_t)gpPd_GetRxTimestamp(pdLoh.handle);
#endif // QVOT_THREAD_1_2

#ifdef QVOT_THREAD_1_2
    uint16_t fctrlAck = 0;
#endif // QVOT_THREAD_1_2

    if(!QVOT_IS_ACK_FRAME(fctrlPsdu))
    {
#ifdef QVOT_THREAD_1_2
        // Frame Control bytes of the transmitted Ack frame (in response the received pdLoh)
        fctrlAck = gpPd_GetFrameControlFromTxAckAfterRx(pdLoh.handle);

        sReceiveFrame.mInfo.mRxInfo.mAckedWithFramePending = QVOT_ACKED_WITH_FP(fctrlAck);
        sReceiveFrame.mInfo.mRxInfo.mAckedWithSecEnhAck = QVOT_SECURITY_ENABLED(fctrlAck);
        sReceiveFrame.mInfo.mRxInfo.mAckFrameCounter = gpPd_GetFrameCounterFromTxAckAfterRx(pdLoh.handle);
#else
        sReceiveFrame.mInfo.mRxInfo.mAckedWithFramePending = true;
        sReceiveFrame.mInfo.mRxInfo.mAckedWithSecEnhAck = false;
#endif // QVOT_THREAD_1_2
        sReceiveFrame.mInfo.mRxInfo.mRssi = gpPd_GetRssi(pdLoh.handle);
        sReceiveFrame.mInfo.mRxInfo.mLqi = gpPd_GetLqi(pdLoh.handle);
    }
    else
    {
        // Received Ack frame
        sReceiveFrame.mInfo.mRxInfo.mRssi = gpPd_GetTxAckRssi(pdLoh.handle);
        sReceiveFrame.mInfo.mRxInfo.mLqi = gpPd_GetTxAckLqi(pdLoh.handle);
    }

    gpPd_FreePd(pdLoh.handle);

#ifdef QVOT_THREAD_1_2
    GP_LOG_CSL_PRINTF(LOG_PREFIX "cbDataInd: sn:%u ch:%u t:%u fp:%u secAck:%u ts: %lu", 0, sReceiveFrame.mPsdu[2],
                      sReceiveFrame.mChannel, MACCORE_FRAMECONTROL_FRAMETYPE_GET(fctrlPsdu),
                      QVOT_ACKED_WITH_FP((!QVOT_IS_ACK_FRAME(fctrlPsdu)) ? fctrlAck : fctrlPsdu),
                      sReceiveFrame.mInfo.mRxInfo.mAckedWithSecEnhAck,
                      (unsigned long)sReceiveFrame.mInfo.mRxInfo.mTimestamp);
#else
    GP_LOG_PRINTF(LOG_PREFIX "cbDataInd: sn:%u ch:%u t:%u fp:%u secAck:%u ts: %lu", 0, sReceiveFrame.mPsdu[2],
                  sReceiveFrame.mChannel, MACCORE_FRAMECONTROL_FRAMETYPE_GET(fctrlPsdu), false,
                  sReceiveFrame.mInfo.mRxInfo.mAckedWithSecEnhAck,
                  (unsigned long)sReceiveFrame.mInfo.mRxInfo.mTimestamp);
#endif // QVOT_THREAD_1_2

#ifdef QVOT_THREAD_1_2
    bool isEnhancedAckFrame = (QVOT_IS_MAC_2015_FRAME(fctrlPsdu) && QVOT_IS_ACK_FRAME(fctrlPsdu));


    if(isEnhancedAckFrame)
    {
        if(qorvoDataConfirmReceived)
        {
            cbQorvoRadioTransmitDone_AckFrame(&sTransmitFrame, &sReceiveFrame, sTransmitStatus);
            qorvoDataIndicationReceived = false;
            qorvoDataConfirmReceived = false;
        }
        else
        {
            qorvoDataIndicationReceived = true;
            qorvoDataConfirmReceived = false;
        }
    }
    else
#endif // QVOT_THREAD_1_2
    {
        cbQorvoRadioReceiveDone(&sReceiveFrame, OT_ERROR_NONE);
    }
}

static void gpMacDispatcher_cbDataConfirm(gpMacCore_Result_t status, uint8_t msduHandle, gpMacCore_StackId_t stackId)
{
    if(!qorvoValidStackId(stackId))
    {
        return;
    }

    // We reuse the value from the DataRequest, which is already written in @sTransmitFrame
    // do not change @sTransmitFrame.mChannel
    sTransmitStatus = qorvoToThreadError(status);

    // Copy the transmitted frame from the Pd to the sTransmitFrame
    // But the length of the transmitted frame was already stored in the sTransmitFrame
    // when receiving the transmit request
    gpPd_ReadByteStream(msduHandle, 0, sTransmitFrame.mLength, sTransmitFrame.mPsdu);

    uint16_t fctrl = QVOT_FRAME_GET_FCTRL(sTransmitFrame.mPsdu);

    if(!sTransmitFrame.mInfo.mTxInfo.mIsHeaderUpdated)
    {
        // if mIsHeaderUpdated was already `1`, then OpenThread handled the frameCounter and IEs already
        // We don't need to update frameCounter nor this flag

        if(sFrameCounterSet)
        {
            // The frame counter as written by RT is not in the gpPd. We can only extract
            // it through cbSecurityFrameCounterIndication (which set @sFrameCounterSet).
            // sTransmitFrame still needs to be updated
            uint8_t fc_idx = qorvoGetFrameCounterIndex(sTransmitFrame.mPsdu);
            MEMCPY(&sTransmitFrame.mPsdu[fc_idx], &sFrameCounter, sizeof(sFrameCounter));
            sFrameCounterSet = false;
            sTransmitFrame.mInfo.mTxInfo.mIsHeaderUpdated = true;
        }
        if(MACCORE_FRAMECONTROL_IE_PRESENT_GET(fctrl))
        {
            // IEs are present, but not set by OpenThread, so we updated the Header
            sTransmitFrame.mInfo.mTxInfo.mIsHeaderUpdated = true;
        }
    }

    GP_LOG_PRINTF(LOG_PREFIX "cbDataCfm: sn:%u res:%x l:%u ch:%u rtx: %u", 0, gpPd_ReadByte(msduHandle, 2), status,
                  sTransmitFrame.mLength, sTransmitFrame.mChannel, gpPd_GetTxRetryCntr(msduHandle));

    // Make sure we always fall back to original channel after Announce commands on different channels.
    gpMacDispatcher_SetCurrentChannel(qorvoThreadChannel, openThreadStackId);

#ifdef QVOT_THREAD_1_2
    if(QVOT_IS_MAC_2015_FRAME(fctrl))
    {
        if(qorvoDataIndicationReceived)
        {
            cbQorvoRadioTransmitDone_AckFrame(&sTransmitFrame, &sReceiveFrame, sTransmitStatus);
            qorvoDataConfirmReceived = false;
            qorvoDataIndicationReceived = false;
        }
        else if(status != gpMacCore_ResultSuccess)
        {
            // Transmission failed, we don't expect the ack anymore
            cbQorvoRadioTransmitDone_AckFrame(&sTransmitFrame, &sReceiveFrame, sTransmitStatus);
            qorvoDataConfirmReceived = false;
            qorvoDataIndicationReceived = false;
        }
        else
        {
            qorvoDataConfirmReceived = true;
            qorvoDataIndicationReceived = false;
        }
    }
    else
#endif // QVOT_THREAD_1_2
    {
        bool aFramePending = true;
        uint8_t fp;

        fp = gpPd_GetFramePendingAfterTx(msduHandle);
        /* use the fp value unless it's invalid (0xff), then use 'true' */
        aFramePending = (fp == 0xff) ? true : (fp == 1);

#ifdef QVOT_THREAD_1_2
        // Fill out the ack receive frame parameters
        sReceiveFrame.mLength = GP_MACCORE_MIN_FRAME_OVERHEAD;
        uint16_t fctrl = gpMacCore_FrameTypeAcknowledge;
        MACCORE_FRAMECONTROL_FRAMEPENDING_SET(fctrl, aFramePending);

        sReceiveFrame.mPsdu[0] = (uint8_t)(fctrl & 0xFF);
        sReceiveFrame.mPsdu[1] = (uint8_t)((fctrl >> 8) & 0xFF);
        sReceiveFrame.mPsdu[2] = sTransmitFrame.mPsdu[2]; // sequence number
        sReceiveFrame.mInfo.mRxInfo.mAckedWithFramePending = aFramePending;
        sReceiveFrame.mInfo.mRxInfo.mRssi = gpPd_GetTxAckRssi(msduHandle);
        sReceiveFrame.mInfo.mRxInfo.mLqi = gpPd_GetTxAckLqi(msduHandle);
        cbQorvoRadioTransmitDone_AckFrame(&sTransmitFrame, &sReceiveFrame, sTransmitStatus);
#else
        cbQorvoRadioTransmitDone(&sTransmitFrame, aFramePending, sTransmitStatus);
#endif // QVOT_THREAD_1_2
    }
    gpPd_FreePd(msduHandle);
}

#ifdef GP_MACCORE_DIVERSITY_SCAN_ORIGINATOR
void gpMacDispatcher_cbScanConfirm(gpMacCore_Result_t status, gpMacCore_ScanType_t scanType, uint32_t unscannedChannels,
                                   uint8_t resultListSize, uint8_t* pResultList, gpMacCore_StackId_t stackId)
{
    NOT_USED(status);
    NOT_USED(scanType);
    NOT_USED(unscannedChannels);
    NOT_USED(resultListSize);

    if(!qorvoValidStackId(stackId))
    {
        return;
    }

    int8_t aEnergyScanMaxRssi = ((uint8_t*)pResultList)[0];

    cbQorvoRadioEnergyScanDone(aEnergyScanMaxRssi);
}
#endif // GP_MACCORE_DIVERSITY_SCAN_ORIGINATOR

static void gpMacDispatcher_cbDriverResetIndication(gpMacCore_Result_t status, gpMacCore_StackId_t stackId)
{
    NOT_USED(status);

    if(!qorvoValidStackId(stackId))
    {
        return;
    }

    gpMacDispatcher_StringIdentifier_t openThreadStringId = {{XSTRINGIFY(OPENTHREAD_STRING_IDENTIFIER)}};

    // register NWK layer to MAC layer
    openThreadStackId = gpMacDispatcher_RegisterNetworkStack(&openThreadStringId);
    gpMacDispatcher_RegisterCallbacks(openThreadStackId, (gpMacDispatcher_Callbacks_t*)&mac802154_callbacks);

    qorvoRadioReset_Internal(NULL);
    gpMacDispatcher_SetRxOnWhenIdle(qorvoRadioRxOnWhenIdle, openThreadStackId);
    gpMacDispatcher_SetExtendedAddress(&qorvoRadioExtendedMac, openThreadStackId);
    gpMacDispatcher_SetShortAddress(qorvoRadioShortAddress, openThreadStackId);
    gpMacDispatcher_SetPanId(qorvoRadioPanId, openThreadStackId);
}

/*****************************************************************************
 *                    Public Function Definitions
 *****************************************************************************/

static uint32_t qorvoRadioReset_Internal(void* arg)
{
    NOT_USED(arg);

    gpMacDispatcher_Reset(true, openThreadStackId);
    GP_LOG_PRINTF(LOG_PREFIX "otst=%d bl=%x", 0, openThreadStackId, 0xFF);
    // For simplicity Zigbee mode is selected always
    gpMacDispatcher_SetDataPendingMode(QVOT_DATA_PENDING_MODE, openThreadStackId);

#ifdef GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS
    gpMacDispatcher_SetRegionalDomainSettings(0, (gpMacCore_TxPower_t*)qvOT_MapCountryToPowerTable(sRegionCode),
                                              openThreadStackId);
#endif // GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS

    gpMacDispatcher_SetStackInRawMode(1, openThreadStackId);

    gpMacDispatcher_SetRetransmitOnCcaFail(QVOT_THREAD_1_2_ENABLED, openThreadStackId);
    gpMacDispatcher_SetRetransmitRandomBackoff(QVOT_THREAD_1_2_ENABLED, openThreadStackId);
    gpMacDispatcher_EnableEnhancedFramePending(QVOT_THREAD_1_2_ENABLED, openThreadStackId);

    gpMacDispatcher_SetTransactionPersistenceTime(0, openThreadStackId);
    gpMacDispatcher_SetMacVersion(gpMacCore_MacVersion2006, openThreadStackId);

#ifdef QVOT_THREAD_1_2
    qorvoTimePreviousValue = gpMacDispatcher_GetCurrentTimeUs();
    qorvoTimeWrapAroundCounter = 0;
#endif // QVOT_THREAD_1_2
    qorvoThreadChannel = GP_MACCORE_INVALID_CHANNEL;


    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioReset(void)
{
    runRadioFunction(qorvoRadioReset_Internal, NULL);
}

static uint32_t qorvoRadioInit_Internal(void* arg)
{
    NOT_USED(arg);

    const gpMacDispatcher_StringIdentifier_t openThreadStringId = {{XSTRINGIFY(OPENTHREAD_STRING_IDENTIFIER)}};

    sTransmitFrame.mLength = 0;
    sTransmitFrame.mPsdu = sTransmitPsdu;
    sReceiveFrame.mLength = 0;
    sReceiveFrame.mPsdu = sReceivePsdu;

    // register NWK layer to MAC layer
    openThreadStackId = gpMacDispatcher_RegisterNetworkStack((gpMacDispatcher_StringIdentifier_t*)&openThreadStringId);
    gpMacDispatcher_RegisterCallbacks(openThreadStackId, (gpMacDispatcher_Callbacks_t*)&mac802154_callbacks);

    qorvoRadioReset_Internal(NULL);

    // Save initial IEEE MAC address
    gpMacDispatcher_GetExtendedAddress(&qorvoOriginalExtendedMac, openThreadStackId);
    MEMCPY(&qorvoRadioExtendedMac, &qorvoOriginalExtendedMac, sizeof(MACAddress_t));
    qorvoRadioShortAddress = GP_MACCORE_SHORT_ADDR_UNALLOCATED;
    qorvoRadioPanId = GP_MACCORE_SHORT_ADDR_UNALLOCATED;

#ifdef QVOT_FILE_LOG
    qorvoOpenLogFile();
#endif // QVOT_FILE_LOG


    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioInit(void)
{
    runRadioFunction(qorvoRadioInit_Internal, NULL);
}

static uint32_t qorvoRadioTransmit_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    otRadioFrame* aFrame = (otRadioFrame*)((runOnParam_t*)arg)->radioTransmit.aFrame;

    uint8_t offset = 0;
    gpPd_Loh_t pdLoh;
    gpMacCore_Security_t secOptions;
    gpMacCore_MultiChannelOptions_t multiChannelOptions;
    gpMacCore_AddressMode_t srcAddrMode;
    gpMacCore_AddressInfo_t dstAddrInfo;
    uint8_t txOptions = GP_MACCORE_TX_OPT_NONE;

    pdLoh.handle = gpPd_GetPd();
    if(pdLoh.handle == GP_PD_INVALID_HANDLE)
    {
        GP_LOG_SYSTEM_PRINTF(LOG_PREFIX "WARN: no more pd handles!", 0);
        ((runOnParam_t*)arg)->radioTransmit.err = OT_ERROR_NO_BUFS;
        return GPSCHED_RUNON_STATUS_OK;
    }

    pdLoh.length = aFrame->mLength - offset;
    pdLoh.length -= 2; // drop the 2 crc bytes

    pdLoh.offset = 0;
    gpPd_WriteByteStream(pdLoh.handle, pdLoh.offset, pdLoh.length, aFrame->mPsdu + offset);

    if(aFrame->mChannel < 11 || aFrame->mChannel > 26)
    {
        GP_ASSERT_DEV_INT(aFrame->mChannel >= 11);
        GP_ASSERT_DEV_INT(aFrame->mChannel <= 26);
        ((runOnParam_t*)arg)->radioTransmit.err = OT_ERROR_INVALID_ARGS;
        return GPSCHED_RUNON_STATUS_OK;
    }

    // If we want to transmit on a different channel we need to make gpMacDispatcher aware.
    gpMacDispatcher_SetCurrentChannel(aFrame->mChannel, openThreadStackId);

    multiChannelOptions.channel[0] = aFrame->mChannel;
    multiChannelOptions.channel[1] = GP_MACCORE_INVALID_CHANNEL;
    multiChannelOptions.channel[2] = GP_MACCORE_INVALID_CHANNEL;

    MEMSET(&secOptions, 0, sizeof(gpMacCore_Security_t));

    uint16_t fctrl = QVOT_FRAME_GET_FCTRL(aFrame->mPsdu);
    srcAddrMode = MACCORE_FRAMECONTROL_SRCADDRMODE_GET(fctrl);
    dstAddrInfo.addressMode = MACCORE_FRAMECONTROL_DSTADDRMODE_GET(fctrl);

    // Handle mIsSecurityProcessed
    if(QVOT_SECURITY_ENABLED(fctrl) && !aFrame->mInfo.mTxInfo.mIsSecurityProcessed)
    {
        secOptions.securityLevel = gpEncryption_SecLevelENC_MIC32;
    }
    else
    {
        // No absolute need to set it, the memset took care or this, but it's clearer
        secOptions.securityLevel = gpEncryption_SecLevelNothing;
    }

    // Set the Raw option for the frame
    txOptions |= GP_MACCORE_TX_OPT_RAW;

    gpMacDispatcher_SetNumberOfRetries(aFrame->mInfo.mTxInfo.mMaxFrameRetries, openThreadStackId);

#ifdef GP_MACCORE_DIVERSITY_TIMEDTX
    // handle delayed tx
    if(aFrame->mInfo.mTxInfo.mTxDelayBaseTime)
    {
        txOptions |= GP_MACCORE_TX_OPT_TIMEDTX;
        gpMacDispatcher_SetCsmaMode(gpHal_CollisionAvoidanceModeNoCCA, openThreadStackId);
    }

    // Handle mIsCsmaCaEnable (CsmaCa is incompatible with timed tx)
    else if(aFrame->mInfo.mTxInfo.mCsmaCaEnabled)
#endif // GP_MACCORE_DIVERSITY_TIMEDTX
    {
        gpMacDispatcher_SetMaxCsmaBackoffs(aFrame->mInfo.mTxInfo.mMaxCsmaBackoffs, openThreadStackId);
    }

    // Handle mIsHeaderUpdated
    if(aFrame->mInfo.mTxInfo.mIsHeaderUpdated)
    {
        // OpenThread has set the CSL IEs and/or FrameCounter,
        // MacCore/RT should not update those anymore
        txOptions |= GP_MACCORE_TX_OPT_RAW_KEEP_FRAMECOUNTER;
    }

    // Reset FrameCounter, will be set by the cbFrameCounterIndication
    sFrameCounterSet = false;

    gpMacDispatcher_DataRequest(srcAddrMode, &dstAddrInfo, txOptions, &secOptions, multiChannelOptions, pdLoh,
                                openThreadStackId);

#ifdef GP_MACCORE_DIVERSITY_TIMEDTX
    if(aFrame->mInfo.mTxInfo.mTxDelayBaseTime)
    {
        gpMacCore_Result_t result = gpMacCore_ResultSuccess;
        gpMacDispatcher_SetCsmaMode(gpHal_CollisionAvoidanceModeCSMA, openThreadStackId);
        gpMacCore_TxTimingOptions_t timingOptions = {.txTimestamp = aFrame->mInfo.mTxInfo.mTxDelayBaseTime +
                                                                    aFrame->mInfo.mTxInfo.mTxDelay +
                                                                    qorvo_csl_tx_offset};

        result = gpMacDispatcher_ScheduleTimedTx(pdLoh.handle, timingOptions, openThreadStackId);

        GP_LOG_PRINTF(
            LOG_PREFIX "DataReq: sn:%u fctrl:%04x l:%u ch: %u, csma:%u csl:%u sec:%u|%u hdrU:%u retr:%u bT:%lu dt:%lu",
            0, aFrame->mPsdu[2], fctrl, aFrame->mLength, aFrame->mChannel, aFrame->mInfo.mTxInfo.mCsmaCaEnabled,
            aFrame->mInfo.mTxInfo.mCslPresent, aFrame->mInfo.mTxInfo.mIsSecurityProcessed, QVOT_SECURITY_ENABLED(fctrl),
            aFrame->mInfo.mTxInfo.mIsHeaderUpdated, aFrame->mInfo.mTxInfo.mMaxFrameRetries,
            (unsigned long)aFrame->mInfo.mTxInfo.mTxDelayBaseTime, (unsigned long)aFrame->mInfo.mTxInfo.mTxDelay);

        ((runOnParam_t*)arg)->radioTransmit.err = qorvoToThreadError(result);
        return GPSCHED_RUNON_STATUS_OK;
    }
#endif // GP_MACCORE_DIVERSITY_TIMEDTX

    GP_LOG_PRINTF(LOG_PREFIX "DataReq: sn:%u fctrl:%04x l:%u ch: %u, csma:%u csl:%u sec:%u|%u hdrU:%u retr:%u", 0,
                  aFrame->mPsdu[2], fctrl, aFrame->mLength, aFrame->mChannel, aFrame->mInfo.mTxInfo.mCsmaCaEnabled,
                  aFrame->mInfo.mTxInfo.mCslPresent, aFrame->mInfo.mTxInfo.mIsSecurityProcessed,
                  QVOT_SECURITY_ENABLED(fctrl), aFrame->mInfo.mTxInfo.mIsHeaderUpdated,
                  aFrame->mInfo.mTxInfo.mMaxFrameRetries);

    sTransmitFrame.mLength = aFrame->mLength;

    ((runOnParam_t*)arg)->radioTransmit.err = OT_ERROR_NONE;
    return GPSCHED_RUNON_STATUS_OK;
}

otError qorvoRadioTransmit(otRadioFrame* aFrame)
{
    runOnParam_t param = {
        .radioTransmit =
            {
                .aFrame = (uintptr_t)aFrame,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioTransmit_Internal, (void*)&param);

    return param.radioTransmit.err;
}

void gpMacDispatcher_cbSecurityFrameCounterIndication(uint32_t frameCounter, gpMacDispatcher_StackId_t stackId)
{
    if(!qorvoValidStackId(stackId))
    {
        return;
    }
    sFrameCounter = frameCounter;
    sFrameCounterSet = true;
}

void qorvoRadioProcess(void)
{
}

void qorvoRadioGetIeeeEui64(uint8_t* aIeeeEui64)
{
    for(uint8_t i = 0; i < OT_EXT_ADDRESS_SIZE; i++)
    {
        aIeeeEui64[i] = ((uint8_t*)(&qorvoOriginalExtendedMac))[7 - i];
    }
    GP_LOG_PRINTF(LOG_PREFIX "otPlatRadioGetIeeeEui64 = " LOG_EXT_ADDRESS, 0, LOG_EXT_ADDRESS_VALUE(aIeeeEui64));
}

static uint32_t qorvoRadioSetCurrentChannel_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint8_t channel = ((runOnParam_t*)arg)->radioSetCurrentChannel.channel;

    if(qorvoThreadChannel == GP_MACCORE_INVALID_CHANNEL)
    {
        // No Thread channel known, accept channel
        GP_LOG_PRINTF(LOG_PREFIX "initiate channel to %u", 0, channel);
        gpMacDispatcher_SetCurrentChannel(channel, openThreadStackId);
        qorvoThreadChannel = channel;
    }
    else if(qorvoThreadChannel != gpMacDispatcher_GetCurrentChannel(openThreadStackId))
    {
        // We assume CSL is ongoing, so we store the new channel, but do not switch
        qorvoThreadChannel = channel;
        GP_LOG_PRINTF(LOG_PREFIX "update thread channel to %u, working on csl channel %u", 0, channel,
                      gpMacDispatcher_GetCurrentChannel(openThreadStackId));
    }
    else if(qorvoThreadChannel != channel)
    {
        GP_LOG_PRINTF(LOG_PREFIX "update channel to %u from %u", 0, channel, qorvoThreadChannel);
        gpMacDispatcher_SetCurrentChannel(channel, openThreadStackId);
        qorvoThreadChannel = channel;
    }
    else
    {
        // Channel doesn't change
    }

    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioSetCurrentChannel(uint8_t channel)
{
    runOnParam_t param = {
        .radioSetCurrentChannel =
            {
                .channel = channel,
            },
    };

    runRadioFunction(qorvoRadioSetCurrentChannel_Internal, (void*)&param);
}

static uint32_t qorvoRadioSetRxOnWhenIdle_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    bool rxOnWhenIdle = ((runOnParam_t*)arg)->radioSetRxOnWhenIdle.rxOnWhenIdle;

    {
        // store the new value of rxOnWhenIdle
        qorvoRadioRxOnWhenIdle = rxOnWhenIdle;
        gpMacDispatcher_SetRxOnWhenIdle(rxOnWhenIdle, openThreadStackId);
    }
    GP_LOG_PRINTF(LOG_PREFIX "RxOnWhenIdle: %u", 0, rxOnWhenIdle);

    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioSetRxOnWhenIdle(bool rxOnWhenIdle)
{
    runOnParam_t param = {
        .radioSetRxOnWhenIdle =
            {
                .rxOnWhenIdle = rxOnWhenIdle,
            },
    };

    runRadioFunction(qorvoRadioSetRxOnWhenIdle_Internal, (void*)&param);
}

static uint32_t qorvoRadioSetPanId_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint16_t panid = (uint16_t)((runOnParam_t*)arg)->radioSetPanId.panid;

    GP_LOG_PRINTF(LOG_PREFIX "SetPanId: 0x%04x", 0, panid);
    qorvoRadioPanId = panid;
    gpMacDispatcher_SetPanId(panid, openThreadStackId);

    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioSetPanId(uint16_t panid)
{
    runOnParam_t param = {
        .radioSetPanId =
            {
                .panid = panid,
            },
    };

    runRadioFunction(qorvoRadioSetPanId_Internal, (void*)&param);
}

static uint32_t qorvoRadioSetExtendedAddress_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    const uint8_t* address = (const uint8_t*)((runOnParam_t*)arg)->radioSetExtendedAddress.address;

    MEMCPY(&qorvoRadioExtendedMac, address, sizeof(MACAddress_t));
    GP_LOG_PRINTF(LOG_PREFIX "SetExtendedAddress: " LOG_EXT_ADDRESS, 0, LOG_EXT_ADDRESS_VALUE(address));
    gpMacDispatcher_SetExtendedAddress(&qorvoRadioExtendedMac, openThreadStackId);

    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioSetExtendedAddress(const uint8_t* address)
{
    runOnParam_t param = {
        .radioSetExtendedAddress =
            {
                .address = (uintptr_t)address,
            },
    };

    runRadioFunction(qorvoRadioSetExtendedAddress_Internal, (void*)&param);
}

static uint32_t qorvoRadioSetShortAddress_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint16_t address = ((runOnParam_t*)arg)->radioSetShortAddress.address;

    GP_LOG_PRINTF(LOG_PREFIX "SetShortAddress: 0x%04x", 0, address);
    qorvoRadioShortAddress = address;
    gpMacDispatcher_SetShortAddress(address, openThreadStackId);
#ifdef QVOT_NEIGHBOUR_CALLBACK
    if(QVOT_IS_ROUTER_ADDRESS(address))
    {
        // Only register the callback when we are a Router
        qorvoRegisterNeighbourTableCallback(true);
    }
    else
    {
        // If the device becomes a child, clear the neighbour table
        // Note: on radio reset, the address will be set to 0xFFFE and
        //       this code will be triggered as well.
        qorvoRegisterNeighbourTableCallback(false);
        gpMacDispatcher_ClearNeighbours(openThreadStackId);
    }
#endif // QVOT_NEIGHBOUR_CALLBACK

    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioSetShortAddress(uint16_t address)
{
    runOnParam_t param = {
        .radioSetShortAddress =
            {
                .address = address,
            },
    };

    runRadioFunction(qorvoRadioSetShortAddress_Internal, (void*)&param);
}

void qorvoRadioEnableSrcMatch(bool aEnable)
{
    // always enabled, no need to turn it on or off
    NOT_USED(aEnable);
}

static uint32_t qorvoRadioAddSrcMatchShortEntry_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    const uint16_t aShortAddress = ((runOnParam_t*)arg)->radioAddSrcMatchShortEntry.aShortAddress;
    uint16_t panid = ((runOnParam_t*)arg)->radioAddSrcMatchShortEntry.panid;

    gpMacCore_Result_t res = gpMacCore_ResultSuccess;
    gpMacCore_AddressInfo_t addrInfo;

    addrInfo.addressMode = gpMacCore_AddressModeShortAddress;
    addrInfo.panId = panid;
    addrInfo.address.Short = aShortAddress;

    res = gpMacDispatcher_DataPending_QueueAdd(&addrInfo, openThreadStackId);
    GP_LOG_PRINTF(LOG_PREFIX "Add SrcMatchEntry (res: %u): panid: %04x, addr: %04x", 0, res, panid, aShortAddress);
    ((runOnParam_t*)arg)->radioAddSrcMatchShortEntry.err = qorvoToThreadError(res);

    return GPSCHED_RUNON_STATUS_OK;
}

otError qorvoRadioAddSrcMatchShortEntry(const uint16_t aShortAddress, uint16_t panid)
{
    runOnParam_t param = {
        .radioAddSrcMatchShortEntry =
            {
                .aShortAddress = aShortAddress,
                .panid = panid,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioAddSrcMatchShortEntry_Internal, (void*)&param);

    return param.radioAddSrcMatchShortEntry.err;
}

static uint32_t qorvoRadioAddSrcMatchExtEntry_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint16_t panid = ((runOnParam_t*)arg)->radioAddSrcMatchExtEntry.panid;
    const uint8_t* aExtAddress = (const uint8_t*)((runOnParam_t*)arg)->radioAddSrcMatchExtEntry.aExtAddress;

    gpMacCore_Result_t res = gpMacCore_ResultSuccess;
    gpMacCore_AddressInfo_t addrInfo;

    addrInfo.addressMode = gpMacCore_AddressModeExtendedAddress;
    addrInfo.panId = panid;
    MEMCPY(&addrInfo.address.Extended, aExtAddress, sizeof(MACAddress_t));

    res = gpMacDispatcher_DataPending_QueueAdd(&addrInfo, openThreadStackId);
    GP_LOG_PRINTF(LOG_PREFIX "Add SrcMatchEntry (res: %u): panid: %04x, addr: " LOG_EXT_ADDRESS, 0, res, panid,
                  LOG_EXT_ADDRESS_VALUE(aExtAddress));
    ((runOnParam_t*)arg)->radioAddSrcMatchExtEntry.err = qorvoToThreadError(res);

    return GPSCHED_RUNON_STATUS_OK;
}

otError qorvoRadioAddSrcMatchExtEntry(const uint8_t* aExtAddress, uint16_t panid)
{
    runOnParam_t param = {
        .radioAddSrcMatchExtEntry =
            {
                .panid = panid,
                .aExtAddress = (uintptr_t)aExtAddress,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioAddSrcMatchExtEntry_Internal, (void*)&param);

    return param.radioAddSrcMatchExtEntry.err;
}

static uint32_t qorvoRadioClearSrcMatchShortEntry_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    const uint16_t aShortAddress = ((runOnParam_t*)arg)->radioClearSrcMatchShortEntry.aShortAddress;
    uint16_t panid = (const uint16_t)((runOnParam_t*)arg)->radioClearSrcMatchShortEntry.panid;

    gpMacCore_Result_t res = gpMacCore_ResultSuccess;
    gpMacCore_AddressInfo_t addrInfo;

    addrInfo.addressMode = gpMacCore_AddressModeShortAddress;
    addrInfo.panId = panid;
    addrInfo.address.Short = aShortAddress;

    res = gpMacDispatcher_DataPending_QueueRemove(&addrInfo, openThreadStackId);
    GP_LOG_PRINTF(LOG_PREFIX "Del SrcMatchEntry (res: %u): panid: %04x, addr: %04x", 0, res, panid, aShortAddress);
    ((runOnParam_t*)arg)->radioClearSrcMatchShortEntry.err = qorvoToThreadError(res);

    return GPSCHED_RUNON_STATUS_OK;
}

otError qorvoRadioClearSrcMatchShortEntry(const uint16_t aShortAddress, uint16_t panid)
{
    runOnParam_t param = {
        .radioClearSrcMatchShortEntry =
            {
                .aShortAddress = aShortAddress,
                .panid = panid,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioClearSrcMatchShortEntry_Internal, (void*)&param);

    return param.radioClearSrcMatchShortEntry.err;
}

static uint32_t qorvoRadioClearSrcMatchExtEntry_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint16_t panid = ((runOnParam_t*)arg)->radioClearSrcMatchExtEntry.panid;
    const uint8_t* aExtAddress = (const uint8_t*)((runOnParam_t*)arg)->radioClearSrcMatchExtEntry.aExtAddress;

    gpMacCore_Result_t res = gpMacCore_ResultSuccess;
    gpMacCore_AddressInfo_t addrInfo;

    addrInfo.addressMode = gpMacCore_AddressModeExtendedAddress;
    addrInfo.panId = panid;
    MEMCPY(&addrInfo.address.Extended, aExtAddress, sizeof(MACAddress_t));

    res = gpMacDispatcher_DataPending_QueueRemove(&addrInfo, openThreadStackId);
    GP_LOG_PRINTF(LOG_PREFIX "Del SrcMatchEntry (res: %u): panid: %04x, addr: " LOG_EXT_ADDRESS, 0, res, panid,
                  LOG_EXT_ADDRESS_VALUE(aExtAddress));
    ((runOnParam_t*)arg)->radioClearSrcMatchExtEntry.err = qorvoToThreadError(res);

    return GPSCHED_RUNON_STATUS_OK;
}

otError qorvoRadioClearSrcMatchExtEntry(const uint8_t* aExtAddress, uint16_t panid)
{
    runOnParam_t param = {
        .radioClearSrcMatchExtEntry =
            {
                .panid = panid,
                .aExtAddress = (uintptr_t)aExtAddress,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioClearSrcMatchExtEntry_Internal, (void*)&param);

    return param.radioClearSrcMatchExtEntry.err;
}

static uint32_t qorvoRadioClearSrcMatchEntries_Internal(void* arg)
{
    NOT_USED(arg);

    /* clear both short and extended addresses here */
    GP_LOG_PRINTF(LOG_PREFIX "Clear all SrcMatchEntries", 0);
    gpMacDispatcher_DataPending_QueueClear(openThreadStackId);

    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioClearSrcMatchEntries(void)
{
    runRadioFunction(qorvoRadioClearSrcMatchEntries_Internal, NULL);
}

static uint32_t qorvoRadioGetTransmitPower_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    int8_t* aPower = (int8_t*)((runOnParam_t*)arg)->radioGetTransmitPower.aPower;

    uint8_t channel = gpMacDispatcher_GetCurrentChannel(openThreadStackId);
    if(channel == GP_MACCORE_INVALID_CHANNEL)
    {
        ((runOnParam_t*)arg)->radioGetTransmitPower.err = OT_ERROR_INVALID_STATE;
        return GPSCHED_RUNON_STATUS_OK;
    }
    *aPower = gpMacDispatcher_GetTransmitPower(openThreadStackId);
    ((runOnParam_t*)arg)->radioGetTransmitPower.err = OT_ERROR_NONE;

    return GPSCHED_RUNON_STATUS_OK;
}

otError qorvoRadioGetTransmitPower(int8_t* aPower)
{
    runOnParam_t param = {
        .radioGetTransmitPower =
            {
                .aPower = (uintptr_t)aPower,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioGetTransmitPower_Internal, (void*)&param);

    return param.radioGetTransmitPower.err;
}

static uint32_t qorvoRadioSetTransmitPower_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    int8_t aPower = ((runOnParam_t*)arg)->radioSetTransmitPower.aPower;

    uint8_t channel = gpMacDispatcher_GetCurrentChannel(openThreadStackId);
    if(channel == GP_MACCORE_INVALID_CHANNEL)
    {
        ((runOnParam_t*)arg)->radioSetTransmitPower.err = OT_ERROR_INVALID_STATE;
        return GPSCHED_RUNON_STATUS_OK;
    }
    gpMacDispatcher_SetTransmitPower(aPower, openThreadStackId);
    ((runOnParam_t*)arg)->radioSetTransmitPower.err = OT_ERROR_NONE;

    return GPSCHED_RUNON_STATUS_OK;
}

otError qorvoRadioSetTransmitPower(int8_t aPower)
{
    runOnParam_t param = {
        .radioSetTransmitPower =
            {
                .aPower = aPower,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioSetTransmitPower_Internal, (void*)&param);

    return param.radioSetTransmitPower.err;
}

static uint32_t qorvoRadioEnergyScan_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint8_t aScanChannel = ((runOnParam_t*)arg)->radioEnergyScan.aScanChannel;
    uint16_t aScanDuration = ((runOnParam_t*)arg)->radioEnergyScan.aScanDuration;

    uint32_t scanChannels = 1 << aScanChannel;
    uint8_t scanDuration = 0;
    uint32_t durationInUs =
        (((uint32_t)GP_MACCORE_BASE_SUPERFRAME_DURATION * ((uint32_t)(((uint16_t)1) << scanDuration) + 1)) *
         GP_MACCORE_SYMBOL_DURATION);
    uint8_t resultListSize = 1;
    uint8_t* pResultList = qorvoScanResult;

    if(aScanDuration < 16)
    {
        ((runOnParam_t*)arg)->radioEnergyScan.err = OT_ERROR_INVALID_ARGS;
        return GPSCHED_RUNON_STATUS_OK;
    }

    while((durationInUs < ((uint32_t)aScanDuration * 1000)) && (scanDuration < 15))
    {
        scanDuration++;
        durationInUs =
            (((uint32_t)GP_MACCORE_BASE_SUPERFRAME_DURATION * ((uint32_t)(((uint16_t)1) << scanDuration) + 1)) *
             GP_MACCORE_SYMBOL_DURATION);
    }

    gpMacDispatcher_ScanRequest(gpMacCore_ScanTypeED, scanChannels, scanDuration, resultListSize, pResultList,
                                openThreadStackId);

    ((runOnParam_t*)arg)->radioEnergyScan.err = OT_ERROR_NONE;

    return GPSCHED_RUNON_STATUS_OK;
}

otError qorvoRadioEnergyScan(uint8_t aScanChannel, uint16_t aScanDuration)
{
    runOnParam_t param = {
        .radioEnergyScan =
            {
                .aScanChannel = aScanChannel,
                .aScanDuration = aScanDuration,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioEnergyScan_Internal, (void*)&param);

    return param.radioEnergyScan.err;
}

bool qorvoRadioGetPromiscuous(void)
{
    return gpMacDispatcher_GetPromiscuousMode(openThreadStackId);
}

static uint32_t qorvoRadioSetPromiscuous_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    bool aEnable = ((runOnParam_t*)arg)->radioSetPromiscuous.aEnable;

    gpMacDispatcher_SetPromiscuousMode(aEnable, openThreadStackId);

    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioSetPromiscuous(bool aEnable)
{
    runOnParam_t param = {
        .radioSetPromiscuous =
            {
                .aEnable = aEnable,
            },
    };

    runRadioFunction(qorvoRadioSetPromiscuous_Internal, (void*)&param);
}
#if defined(GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION)
static uint32_t qorvoRadioSetMacKey_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint8_t aKeyIdMode = ((runOnParam_t*)arg)->radioSetMacKey.aKeyIdMode;
    uint8_t aKeyId = ((runOnParam_t*)arg)->radioSetMacKey.aKeyId;
    uint8_t aKeyType = ((runOnParam_t*)arg)->radioSetMacKey.aKeyType;
    const uint8_t* aCurrKey = (const uint8_t*)((runOnParam_t*)arg)->radioSetMacKey.aCurrKey;

    if((aKeyType != OT_KEY_TYPE_LITERAL_KEY) || (aCurrKey == NULL))
    {
        // We cannot set the new Current Key, and we cannot communicate the failure
        GP_LOG_SYSTEM_PRINTF(LOG_PREFIX "CRIT: Key not set properly", 0);
        GP_ASSERT_DEV_INT(aKeyType == OT_KEY_TYPE_LITERAL_KEY); // Requires literal key
        GP_ASSERT_DEV_INT(aCurrKey != NULL);                    // key needs to be valid
        return GPSCHED_RUNON_STATUS_OK;
    }

    // The value obtained from OT is as read from the frame control byte
    UInt8 keyIdMode = MACCORE_SECCONTROL_KEYIDMODE_GET(aKeyIdMode);
    gpMacDispatcher_SetRawModeEncryptionKeys(keyIdMode, aKeyId, (UInt8*)aCurrKey, openThreadStackId);

    return GPSCHED_RUNON_STATUS_OK;
}
#endif // defined(GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION)

void qorvoRadioSetMacKey(uint8_t aKeyIdMode, uint8_t aKeyId, const uint8_t* aPrevKey, const uint8_t* aCurrKey,
                         const uint8_t* aNextKey, uint8_t aKeyType)
{
    NOT_USED(aPrevKey);
    NOT_USED(aNextKey);
#if !defined(GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION)
    NOT_USED(aKeyIdMode);
    NOT_USED(aKeyId);
    NOT_USED(aCurrKey);
    NOT_USED(aKeyType);
#else
    runOnParam_t param = {
        .radioSetMacKey =
            {
                .aKeyIdMode = aKeyIdMode,
                .aKeyId = aKeyId,
                .aKeyType = aKeyType,
                .aCurrKey = (uintptr_t)aCurrKey,
            },
    };

    runRadioFunction(qorvoRadioSetMacKey_Internal, (void*)&param);
#endif // ! defined(GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION)
}

uint64_t qorvoRadioGetNow(void)
{
    uint32_t newValue = gpMacDispatcher_GetCurrentTimeUs();
    if(newValue < qorvoTimePreviousValue)
    {
        qorvoTimeWrapAroundCounter++;
    }
    qorvoTimePreviousValue = newValue;
    uint64_t time = ((uint64_t)qorvoTimeWrapAroundCounter << 32) + newValue;
    GP_LOG_PRINTF(LOG_PREFIX "qorvoRadioGetNow: %lu", 0, (unsigned long)time);
    return time;
}

#if defined(GP_MACCORE_DIVERSITY_RX_WINDOWS)
static uint32_t qorvoRadioReceiveAt_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint8_t aChannel = ((runOnParam_t*)arg)->radioReceiveAt.aChannel;
    uint32_t aStart = ((runOnParam_t*)arg)->radioReceiveAt.aStart;
    uint32_t aDuration = ((runOnParam_t*)arg)->radioReceiveAt.aDuration;

    if((qorvoThreadChannel != GP_MACCORE_INVALID_CHANNEL) && (aChannel != qorvoThreadChannel))
    {
        GP_LOG_PRINTF(LOG_PREFIX "Switch to CSL channel: %u", 0, aChannel);
        gpMacDispatcher_SetCurrentChannel(aChannel, openThreadStackId);
    }
    GP_LOG_PRINTF(LOG_PREFIX "rx wd: start at %lu, for %lu us on ch:%u", 0, (unsigned long)aStart,
                  (unsigned long)aDuration, aChannel);



    uint8_t repeats = 0;
#if(defined(GP_DIVERSITY_GPHAL_XP4002))
    /* The call from OpenThread arrives so late, that the window should have been open by the time we get the request,
     * therefore, we open the window immediately. We use OPENTHREAD_CONFIG_MAC_CSL_RECEIVER_ENABLE to be sure the
     * window is open in time to receive the packet
     */
    // Option 1: OPENTHREAD_CONFIG_MAC_CSL_RECEIVER_ENABLE early by OT, needs an additional 50us to warm up
    Int32 processingDelay = 100;
    // Schedule the open and close of the rx wd
    uint32_t qStart = aStart - processingDelay;
    uint32_t qDuration = aDuration + processingDelay;
    gpMacDispatcher_EnableRxWindows(qDuration, qDuration, repeats, qStart, openThreadStackId);
    // we only get `now` after the scheduling is complete, so we don't cause additional delays
    uint32_t now = gpMacDispatcher_GetCurrentTimeUs();
#else // (defined(GP_DIVERSITY_GPHAL_XP4002))

    /* Note the processing delay is the number of us that has to be subtracted from the window start time, so the window
     * opens at the expected moment. This is, logically, depending on the amount of calculations/printing that happens
     * between the call to `Get<Radio>().ReceiveAt()` and the call to `gpMacDispatcher_EnableRxWindows()`. A call to
     * `gpMacDispatcher_GetCurrentTimeUs` and printing the result takes ~130us.
     * The amount of time between _now_ and the opening of the window is dominated by
     * `OPENTHREAD_CONFIG_MAC_CSL_RECEIVER_ENABLE`. With a default value of 320us, the opening of the window lies
     * already in the past, the moment we get _here_. When the value exceeds 1250 the calculation of `start` ends up
     * negative.
     */
    uint32_t now = gpMacDispatcher_GetCurrentTimeUs();
    uint32_t durationStartingFromNow = aDuration + ((aStart > now) ? aStart - now : 0);
    gpMacDispatcher_EnableRxWindows(durationStartingFromNow, durationStartingFromNow, repeats, now, openThreadStackId);
#endif // (defined(GP_DIVERSITY_GPHAL_XP4002))

    // Schedule the disabling of Csl, otherwise, the radio remains in DutyCycle state after
    // all instances of EnableRxWindows have been executed
    int32_t t_disable = aStart - now + aDuration;
    uint32_t end = (t_disable < 0) ? 0 : (uint32_t)t_disable;
    gpSched_ScheduleEventInSecAndUs(end / 1000000, end % 1000000, (gpSched_EventCallback_t)qorvoRadioCslDisable, NULL);

    GP_LOG_PRINTF(LOG_PREFIX "now: %lu, wd[: %lu, wd<>: %lu: wd: ->[ %li ; %lu ]", 0, (unsigned long)now,
                  (unsigned long)aStart, (unsigned long)aDuration, (signed long)aStart - now, (unsigned long)end);

    ((runOnParam_t*)arg)->radioReceiveAt.err = OT_ERROR_NONE;
    return GPSCHED_RUNON_STATUS_OK;
}
#endif // GP_MACCORE_DIVERSITY_RX_WINDOWS

otError qorvoRadioReceiveAt(uint8_t aChannel, uint32_t aStart, uint32_t aDuration)
{
#ifndef GP_MACCORE_DIVERSITY_RX_WINDOWS
    NOT_USED(aChannel);
    NOT_USED(aStart);
    NOT_USED(aDuration);
    GP_LOG_PRINTF(LOG_PREFIX "RxWindows not implemented", 0);
    return OT_ERROR_NOT_IMPLEMENTED;
#else
    runOnParam_t param = {
        .radioReceiveAt =
            {
                .aChannel = aChannel,
                .aStart = aStart,
                .aDuration = aDuration,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioReceiveAt_Internal, (void*)&param);

    return param.radioReceiveAt.err;

#endif // GP_MACCORE_DIVERSITY_RX_WINDOWS
}

#if defined(GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION)
static uint32_t qorvoRadioSetMacFrameCounter_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint32_t aMacFrameCounter = ((runOnParam_t*)arg)->radioSetMacFrameCounter.aMacFrameCounter;

    GP_LOG_PRINTF(LOG_PREFIX "set frame counter: %lu", 0, (unsigned long)aMacFrameCounter);
    gpMacDispatcher_SetFrameCounter(aMacFrameCounter, openThreadStackId);

    return GPSCHED_RUNON_STATUS_OK;
}
#endif // GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION

void qorvoRadioSetMacFrameCounter(uint32_t aMacFrameCounter)
{
#if !defined(GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION)
    NOT_USED(aMacFrameCounter);
#else
    runOnParam_t param = {
        .radioSetMacFrameCounter =
            {
                .aMacFrameCounter = aMacFrameCounter,
            },
    };

    runRadioFunction(qorvoRadioSetMacFrameCounter_Internal, (void*)&param);

#endif // !defined(GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION)
}

#if defined(GP_MACCORE_DIVERSITY_RX_WINDOWS)
static uint32_t qorvoRadioEnableCsl_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint32_t aCslPeriod = ((runOnParam_t*)arg)->radioEnableCsl.aCslPeriod;
    uint16_t aShortAddr = ((runOnParam_t*)arg)->radioEnableCsl.aShortAddr;
    const uint8_t* aExtAddr = (const uint8_t*)((runOnParam_t*)arg)->radioEnableCsl.aExtAddr;

    NOT_USED(aShortAddr);
    NOT_USED(aExtAddr);

    // Note: This function enables/disables the CSL receiver on this device.
    //       It also provides the long and short address of its CSL peer
    if(aCslPeriod)
    {
        GP_LOG_PRINTF(LOG_PREFIX "enable CSL for neighbour device 0x%04X, period: %lu", 0, aShortAddr,
                      (unsigned long)aCslPeriod);

    }
    else
    {
        GP_LOG_PRINTF(LOG_PREFIX "disable CSL for neighbour device 0x%04X", 0, aShortAddr);
        // Leave the CSL channel, go back to the Thread Channel
        gpMacDispatcher_SetCurrentChannel(qorvoThreadChannel, openThreadStackId);
    }
    gpMacDispatcher_EnableCsl(aCslPeriod > 0xFFFF ? 0xFFFF : (UInt16)aCslPeriod, openThreadStackId);

    ((runOnParam_t*)arg)->radioEnableCsl.err = OT_ERROR_NONE;
    return GPSCHED_RUNON_STATUS_OK;
}
#endif // GP_MACCORE_DIVERSITY_RX_WINDOWS

otError qorvoRadioEnableCsl(uint32_t aCslPeriod, uint16_t aShortAddr, const uint8_t* aExtAddr)
{
    NOT_USED(aShortAddr);
    NOT_USED(aExtAddr);
#ifndef GP_MACCORE_DIVERSITY_RX_WINDOWS
    NOT_USED(aCslPeriod);
    return OT_ERROR_NOT_IMPLEMENTED;
#else

    runOnParam_t param = {
        .radioEnableCsl =
            {
                .aCslPeriod = aCslPeriod,
                .aShortAddr = aShortAddr,
                .aExtAddr = (uintptr_t)aExtAddr,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioEnableCsl_Internal, (void*)&param);

    return param.radioEnableCsl.err;

#endif // GP_MACCORE_DIVERSITY_RX_WINDOWS
}

void qorvoRadioUpdateCslSampleTime(uint32_t aCslSampleTime)
{
#ifndef GP_MACCORE_DIVERSITY_RX_WINDOWS
    NOT_USED(aCslSampleTime);
#else
    GP_LOG_PRINTF(LOG_PREFIX "update CSL sample time: %lu", 0, (unsigned long)aCslSampleTime);
    gpMacDispatcher_UpdateCslSampleTime(aCslSampleTime, openThreadStackId);
#endif // GP_MACCORE_DIVERSITY_RX_WINDOWS
}

#if defined(QVOT_THREAD_1_2)
static uint32_t qorvoRadioConfigureEnhAckProbing_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    otLinkMetrics aLinkMetrics = ((runOnParam_t*)arg)->radioConfigureEnhAckProbing.aLinkMetrics;
    uint16_t aShortAddress = ((runOnParam_t*)arg)->radioConfigureEnhAckProbing.aShortAddress;
    const uint8_t* aExtAddress = (const uint8_t*)((runOnParam_t*)arg)->radioConfigureEnhAckProbing.aExtAddress;

    if(aExtAddress == NULL)
    {
        GP_LOG_PRINTF(LOG_PREFIX "WARN: Invalid extended address", 0);
        ((runOnParam_t*)arg)->radioConfigureEnhAckProbing.err = OT_ERROR_INVALID_ARGS;
        return GPSCHED_RUNON_STATUS_OK;
    }

    gpMacCore_Result_t res;

    MACAddress_t extendedAddress;
    MEMCPY(&extendedAddress, aExtAddress, sizeof(MACAddress_t));

    uint8_t link_metrics = 0;
    if(aLinkMetrics.mPduCount)
    {
        BIT_SET(link_metrics, 0);
    }
    if(aLinkMetrics.mLqi)
    {
        BIT_SET(link_metrics, 1);
    }
    if(aLinkMetrics.mLinkMargin)
    {
        BIT_SET(link_metrics, 2);
    }
    if(aLinkMetrics.mRssi)
    {
        BIT_SET(link_metrics, 3);
    }

    res = gpMacDispatcher_ConfigureEnhAckProbing(link_metrics, &extendedAddress, (uint16_t)aShortAddress,
                                                 openThreadStackId);
#ifdef GP_LOCAL_LOG
    if(res == gpMacCore_ResultSuccess)
    {
        GP_LOG_PRINTF(LOG_PREFIX "link metrics %02x configuration for 0x%04x | " LOG_EXT_ADDRESS " succeeded", 0,
                      link_metrics, aShortAddress, LOG_EXT_ADDRESS_VALUE(aExtAddress));
    }
    else
    {
        GP_LOG_PRINTF(LOG_PREFIX "link metrics %02x configuration for 0x%04x | " LOG_EXT_ADDRESS " failed: 0x%02x", 0,
                      link_metrics, aShortAddress, LOG_EXT_ADDRESS_VALUE(aExtAddress), res);
    }
#endif // GP_LOCAL_LOG

    ((runOnParam_t*)arg)->radioConfigureEnhAckProbing.err = qorvoToThreadError(res);
    return GPSCHED_RUNON_STATUS_OK;
}
#endif // QVOT_THREAD_1_2

otError qorvoRadioConfigureEnhAckProbing(otLinkMetrics aLinkMetrics, uint16_t aShortAddress, const uint8_t* aExtAddress)
{
#ifndef QVOT_THREAD_1_2
    NOT_USED(aLinkMetrics);
    NOT_USED(aShortAddress);
    NOT_USED(aExtAddress);
    return OT_ERROR_NOT_IMPLEMENTED;
#else

    runOnParam_t param = {
        .radioConfigureEnhAckProbing =
            {
                .aLinkMetrics = aLinkMetrics,
                .aShortAddress = aShortAddress,
                .aExtAddress = (uintptr_t)aExtAddress,
                .err = OT_ERROR_GENERIC,
            },
    };

    runRadioFunction(qorvoRadioConfigureEnhAckProbing_Internal, (void*)&param);

    return param.radioConfigureEnhAckProbing.err;

#endif // QVOT_THREAD_1_2
}

otRadioCaps qorvoRadioGetCaps(void)
{
    otRadioCaps caps = OT_RADIO_CAPS_NONE;  ///< Radio supports no capability.
    caps |= OT_RADIO_CAPS_ACK_TIMEOUT;      ///< Radio supports AckTime event.
    caps |= OT_RADIO_CAPS_TRANSMIT_RETRIES; ///< Radio supports tx retry logic with collision avoidance (CSMA).
    caps |= OT_RADIO_CAPS_CSMA_BACKOFF;     ///< Radio supports CSMA backoff for frame transmission (but no retry).
    caps |= OT_RADIO_CAPS_ENERGY_SCAN;      ///< Radio supports Energy Scans.
    caps |= OT_RADIO_CAPS_SLEEP_TO_TX;      ///< Radio supports direct transition from sleep to TX with CSMA.
#ifdef GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION
    caps |= OT_RADIO_CAPS_TRANSMIT_SEC; ///< Radio supports tx security.
#endif                                  // GP_HAL_DIVERSITY_RAW_FRAME_ENCRYPTION
#ifdef GP_MACCORE_DIVERSITY_TIMEDTX
    caps |= OT_RADIO_CAPS_TRANSMIT_TIMING; ///< Radio supports tx at specific time.
#endif                                     // GP_MACCORE_DIVERSITY_TIMEDTX
#ifdef GP_MACCORE_DIVERSITY_RX_WINDOWS
    caps |= OT_RADIO_CAPS_RECEIVE_TIMING; ///< Radio supports rx at specific time.
#endif                                    // GP_MACCORE_DIVERSITY_RX_WINDOWS

    return caps;
}

#ifdef QVOT_NEIGHBOUR_CALLBACK

static uint32_t qorvoRadioHandleChild_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint16_t aShortAddress = ((runOnParam_t*)arg)->radioHandleChildAdded.aShortAddress;
    const uint8_t* aExtAddress = (const uint8_t*)((runOnParam_t*)arg)->radioHandleChildAdded.aExtAddress;

    bool add = true;
    qorvoRadioHandleChild(aShortAddress, aExtAddress, add);

    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioHandleChildAdded(uint16_t aShortAddress, const uint8_t* aExtAddress)
{
    runOnParam_t param = {
        .radioHandleChildAdded =
            {
                .aShortAddress = aShortAddress,
                .aExtAddress = (uintptr_t)aExtAddress,
            },
    };

    runRadioFunction(qorvoRadioHandleChild_Internal, (void*)&param);
}

static uint32_t qorvoRadioHandleChildRemoved_Internal(void* arg)
{
    GP_ASSERT_DEV_EXT(arg != NULL);
    uint16_t aShortAddress = ((runOnParam_t*)arg)->radioHandleChildRemoved.aShortAddress;
    const uint8_t* aExtAddress = (const uint8_t*)((runOnParam_t*)arg)->radioHandleChildRemoved.aExtAddress;

    bool remove = false;
    qorvoRadioHandleChild(aShortAddress, aExtAddress, remove);

    return GPSCHED_RUNON_STATUS_OK;
}

void qorvoRadioHandleChildRemoved(uint16_t aShortAddress, const uint8_t* aExtAddress)
{
    runOnParam_t param = {
        .radioHandleChildRemoved =
            {
                .aShortAddress = aShortAddress,
                .aExtAddress = (uintptr_t)aExtAddress,
            },
    };

    runRadioFunction(qorvoRadioHandleChildRemoved_Internal, (void*)&param);
}
#endif // QVOT_NEIGHBOUR_CALLBACK

otError qorvoRadioSetRegion(uint16_t aRegionCode)
{
#ifdef GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS
    sRegionCode = aRegionCode;
    gpMacDispatcher_SetRegionalDomainSettings(0, (gpMacCore_TxPower_t*)qvOT_MapCountryToPowerTable(sRegionCode),
                                              openThreadStackId);
    return OT_ERROR_NONE;
#else
    NOT_USED(aRegionCode);
    return OT_ERROR_NOT_IMPLEMENTED;
#endif // GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS
}

otError qorvoRadioGetRegion(uint16_t* aRegionCode)
{
#ifdef GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS
    if(aRegionCode == NULL)
    {
        return OT_ERROR_INVALID_ARGS;
    }
    *aRegionCode = sRegionCode;
    return OT_ERROR_NONE;
#else
    NOT_USED(aRegionCode);
    return OT_ERROR_NOT_IMPLEMENTED;
#endif // GP_MACCORE_DIVERSITY_REGIONALDOMAINSETTINGS
}

int8_t qorvoRadioGetReceiveSensitivity()
{
    return gpMacDispatcher_GetRadioSensitivity();
}

#ifdef GP_MACCORE_DIVERSITY_RX_WINDOWS
uint8_t qorvoRadioGetCslAccuracy()
{
    return gpMacDispatcher_GetCslAccuracy();
}

uint8_t qorvoRadioGetCslUncertainty()
{
    return gpMacDispatcher_GetCslUncertainty();
}
#endif // GP_MACCORE_DIVERSITY_RX_WINDOWS
