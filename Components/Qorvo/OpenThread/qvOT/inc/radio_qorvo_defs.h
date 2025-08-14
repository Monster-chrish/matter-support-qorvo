/*
 * Copyright (c) 2025, Qorvo Inc
 *
 * radio_qorvo_defs.h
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
 * Alternatively, this software may be distributed under the terms of the
 * modified BSD License or the 3-clause BSD License as published by the Free
 * Software Foundation @ https://directory.fsf.org/wiki/License:BSD-3-Clause
 *
 *
 */

/**
 * @file
 *   This file includes the definitions of the types used by the radio_qorvo.c
 *
 */

#ifndef _RADIO_QORVO_DEFS_H_
#define _RADIO_QORVO_DEFS_H_

#include <stdbool.h>
#include <stdint.h>
#include <openthread/platform/radio.h>

typedef struct {
    uintptr_t aFrame;
    otError err;
} runOn_qorvoRadioTransmit_t;

typedef struct {
    uint8_t channel;
} runOn_qorvoRadioSetCurrentChannel_t;

typedef struct {
    bool rxOnWhenIdle;
} runOn_qorvoRadioSetRxOnWhenIdle_t;

typedef struct {
    uint16_t panid;
} runOn_qorvoRadioSetPanId_t;

typedef struct {
    uintptr_t address;
} runOn_qorvoRadioSetExtendedAddress_t;

typedef struct {
    uint32_t address;
} runOn_qorvoRadioSetShortAddress_t;

typedef struct {
    uint16_t aShortAddress;
    uint16_t panid;
    otError err;
} runOn_qorvoRadioAddSrcMatchShortEntry_t;

typedef struct {
    uint16_t panid;
    uintptr_t aExtAddress;
    otError err;
} runOn_qorvoRadioAddSrcMatchExtEntry_t;

typedef struct {
    uint16_t aShortAddress;
    uint16_t panid;
    otError err;
} runOn_qorvoRadioClearSrcMatchShortEntry_t;

typedef struct {
    uint16_t panid;
    uintptr_t aExtAddress;
    otError err;
} runOn_qorvoRadioClearSrcMatchExtEntry_t;

typedef struct {
    uintptr_t aPower;
    otError err;
} runOn_qorvoRadioGetTransmitPower_t;

typedef struct {
    int8_t aPower;
    otError err;
} runOn_qorvoRadioSetTransmitPower_t;

typedef struct {
    uint8_t aScanChannel;
    uint16_t aScanDuration;
    otError err;
} runOn_qorvoRadioEnergyScan_t;

typedef struct {
    bool aEnable;
} runOn_radioSetPromiscuous_t;

typedef struct {
    uint8_t aKeyIdMode;
    uint8_t aKeyId;
    uint8_t aKeyType;
    uintptr_t aCurrKey;
} runOn_qorvoRadioSetMacKey_t;

typedef struct {
    uint8_t aChannel;
    uint32_t aStart;
    uint32_t aDuration;
    otError err;
} runOn_qorvoRadioReceiveAt_t;

typedef struct {
    uint32_t aMacFrameCounter;
} runOn_qorvoRadioSetMacFrameCounter_t;

typedef struct {
    uint16_t aCslPeriod;
    uint32_t aShortAddr;
    uintptr_t aExtAddr;
    otError err;
} runOn_qorvoRadioEnableCsl_t;

typedef struct {
    otLinkMetrics aLinkMetrics;
    uint16_t aShortAddress;
    uintptr_t aExtAddress;
    otError err;
} runOn_qorvoRadioConfigureEnhAckProbing_t;

typedef struct {
    uint16_t aShortAddress;
    uintptr_t aExtAddress;
} runOn_qorvoRadioHandleChildAdded_t;

typedef struct {
    uint16_t aShortAddress;
    uintptr_t aExtAddress;
} runOn_qorvoRadioHandleChildRemoved_t;

typedef union {
    runOn_qorvoRadioTransmit_t radioTransmit;
    runOn_qorvoRadioSetCurrentChannel_t radioSetCurrentChannel;
    runOn_qorvoRadioSetRxOnWhenIdle_t radioSetRxOnWhenIdle;
    runOn_qorvoRadioSetPanId_t radioSetPanId;
    runOn_qorvoRadioSetExtendedAddress_t radioSetExtendedAddress;
    runOn_qorvoRadioSetShortAddress_t radioSetShortAddress;
    runOn_qorvoRadioAddSrcMatchShortEntry_t radioAddSrcMatchShortEntry;
    runOn_qorvoRadioAddSrcMatchExtEntry_t radioAddSrcMatchExtEntry;
    runOn_qorvoRadioClearSrcMatchShortEntry_t radioClearSrcMatchShortEntry;
    runOn_qorvoRadioClearSrcMatchExtEntry_t radioClearSrcMatchExtEntry;
    runOn_qorvoRadioGetTransmitPower_t radioGetTransmitPower;
    runOn_qorvoRadioSetTransmitPower_t radioSetTransmitPower;
    runOn_qorvoRadioEnergyScan_t radioEnergyScan;
    runOn_radioSetPromiscuous_t radioSetPromiscuous;
    runOn_qorvoRadioSetMacKey_t radioSetMacKey;
    runOn_qorvoRadioReceiveAt_t radioReceiveAt;
    runOn_qorvoRadioSetMacFrameCounter_t radioSetMacFrameCounter;
    runOn_qorvoRadioEnableCsl_t radioEnableCsl;
    runOn_qorvoRadioConfigureEnhAckProbing_t radioConfigureEnhAckProbing;
    runOn_qorvoRadioHandleChildAdded_t radioHandleChildAdded;
    runOn_qorvoRadioHandleChildRemoved_t radioHandleChildRemoved;
} runOnParam_t;

#endif // _RADIO_QORVO_DEFS_H_
