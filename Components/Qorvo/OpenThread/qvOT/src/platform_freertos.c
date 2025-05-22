/*
 * Copyright (c) 2017-2024, Qorvo Inc
 *
 * platform_qorvo.c
 *   This file contains the implementation of the qorvo platform api for openthread.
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
#define LOG_PREFIX "[Q] Platform------: "

/*****************************************************************************
 *                    Includes Definitions
 *****************************************************************************/
#if defined(QVOT_DIVERSITY_FREERTOS_APP_TYPE_RCP)
#include <openthread/ncp.h>
#else
#include <openthread/cli.h>
#endif
#include <openthread/instance.h>
#include <openthread/tasklet.h>
#include "openthread-system.h"

// #include "gpFreeRTOS.h"
#include "gpLog.h"
#include "FreeRTOS.h"
#include "semphr.h"

#include "alarm_qorvo.h"
#include "platform_qorvo.h"
#include "radio_qorvo.h"
#include "random_qorvo.h"
#include "uart_qorvo.h"

/*****************************************************************************
 *                    Compile Time Verifications
 *****************************************************************************/
GP_COMPILE_TIME_VERIFY(OPENTHREAD_API_VERSION >= 219); // "OpenThread version too old"

/*****************************************************************************
 *                    Macro Definitions
 *****************************************************************************/
#define THREAD_TASK_NAME "OTHR"

#ifndef THREAD_STACK_SIZE
#define THREAD_STACK_SIZE (1500)
#endif // THREAD_STACK_SIZE

/*****************************************************************************
 *                    Static Data Definitions
 *****************************************************************************/
static TaskHandle_t mThreadTask;
static StackType_t mThreadStack[THREAD_STACK_SIZE];
static StaticTask_t mThreadTaskStruct;
static SemaphoreHandle_t mThreadStackLock;
static StaticSemaphore_t mThreadStackLockMutex;

extern otInstance* localInstance;
#if defined(QVOT_DIVERSITY_FREERTOS_APP_TYPE_RCP)
extern void otAppNcpInit(otInstance* aInstance);
#else
extern void otAppCliInit(otInstance* aInstance);
#endif

/*****************************************************************************
 *                    Extern Definitions
 *****************************************************************************/
/**
 * Glue function called directly by the OpenThread stack when tasklet processing work
 * is pending.
 */
extern void otTaskletsSignalPending(otInstance* p_instance)
{
    if(mThreadTask != NULL)
    {
        xTaskNotifyGive(mThreadTask);
    }
}

/**
 * Glue function called directly by the OpenThread stack when system event processing work
 * is pending.
 */
extern void otSysEventSignalPending(void)
{
    BaseType_t yieldRequired = pdFALSE;

    if(mThreadTask != NULL)
    {
        vTaskNotifyGiveFromISR(mThreadTask, &yieldRequired);
    }

    portYIELD_FROM_ISR(yieldRequired);
}

/*****************************************************************************
 *                    Static Function Definitions
 *****************************************************************************/
static void ThreadTaskMain(void* pvParameter)
{
    GP_LOG_PRINTF(LOG_PREFIX "Thread task running", 0);

    while(!otSysPseudoResetWasRequested())
    // while (true)
    {
        xSemaphoreTake(mThreadStackLock, portMAX_DELAY);
        otTaskletsProcess(localInstance);
        otSysProcessDrivers(localInstance);
        xSemaphoreGive(mThreadStackLock);

        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}

static otError LockInit(void)
{
    mThreadStackLock = xSemaphoreCreateMutexStatic(&mThreadStackLockMutex);

    if(mThreadStackLock == NULL)
    {
        GP_LOG_SYSTEM_PRINTF(LOG_PREFIX "Failed to create Thread stack lock", 0);
        gpLog_Flush();
        return OT_ERROR_NO_BUFS;
    }

    mThreadTask = NULL;

    return OT_ERROR_NONE;
}

static otError StackInit(otInstance* otInst)
{
    otError err = OT_ERROR_NONE;

    localInstance = NULL;

    // If an OpenThread instance hasn't been supplied, call otInstanceInitSingle() to
    // create or acquire a singleton instance of OpenThread.
    if(otInst == NULL)
    {
        otInst = otInstanceInitSingle();
        if(otInst == NULL)
        {
            GP_LOG_SYSTEM_PRINTF(LOG_PREFIX "Failed to create otInstance: %s", 0, otThreadErrorToString(err));
            gpLog_Flush();
            return OT_ERROR_FAILED;
        }
    }

#if defined(QVOT_DIVERSITY_FREERTOS_APP_TYPE_RCP)
    otAppNcpInit(otInst);
#else
    otAppCliInit(otInst);
#endif

    localInstance = otInst;

    GP_LOG_PRINTF(LOG_PREFIX "OpenThread started: %s", 0, otThreadErrorToString(err));
    return err;
}

static otError InitThreadStack(otInstance* otInst)
{
    otError err = OT_ERROR_NONE;

    // Initialize Low level QPG OpenThread glue

    otSysInit(0, NULL);

    // Initialize the generic implementation base classes.
    err = LockInit();
    if(err != OT_ERROR_NONE)
    {
        return err;
    }
    err = StackInit(otInst);
    if(err != OT_ERROR_NONE)
    {
        return err;
    }

    return err;
}

static otError StartThreadTask(void)
{
    if(mThreadTask != NULL)
    {
        return OT_ERROR_INVALID_STATE;
    }

    mThreadTask = xTaskCreateStatic(ThreadTaskMain, THREAD_TASK_NAME, THREAD_STACK_SIZE, NULL, tskIDLE_PRIORITY + 1,
                                    mThreadStack, &mThreadTaskStruct);

    if(mThreadTask == NULL)
    {
        GP_LOG_SYSTEM_PRINTF(LOG_PREFIX "Failed to allocate app mThreadTask", 0);
        gpLog_Flush();
        return OT_ERROR_NO_BUFS;
    }

    /* Start FreeRTOS */
    vTaskStartScheduler();

    return OT_ERROR_NONE;
}

/*****************************************************************************
 *                    Public Function Definitions
 *****************************************************************************/
int qorvoPlatInitFreeRTOS(void)
{
    qorvoPlatInitBase();
    InitThreadStack(NULL);
    StartThreadTask();
    return 0;
}
