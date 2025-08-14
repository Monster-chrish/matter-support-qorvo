/*
 * Copyright (c) 2025, Qorvo Inc
 *
 * Utility functions for secure boot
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

#include "qvMultiProtocolOta.h"
#include "qvMultiProtocolOta_Matter.h"
#include "qvMultiProtocolOta_Zigbee.h"

// TODO: Implement component functionality here.

std::unique_ptr<OTAMultiProtocolImpl> CreateProcessor(qvOta_ProtocolType_t protocolType)
{
    switch(protocolType)
    {
        case qvOta_ProtocolTypeMatter:
            return std::make_unique<MatterOTAImpl>();
        case qvOta_ProtocolTypeZigbee:
            return std::make_unique<ZigbeeOTAImpl>();
        // case qvOta_ProtocolTypeBLE:
        //     return std::make_unique<BLEOTAImpl>();
        default:
            return nullptr;
    }
}
