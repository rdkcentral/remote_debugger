/*
 *
 * If not stated otherwise in this file or this component's Licenses.txt file the
 * following copyright and licenses apply:
 *
 * Copyright 2018 RDK Management
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "rrdInterface.h"
#include "rrdRbus.h"
#include "rrdRunCmdThread.h"
#include "rrdJsonParser.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#ifdef ENABLE_RDK_OTLP
#include <rdk_otlp_instrumentation.h>
#endif
#if !defined(GTEST_ENABLE)
#ifndef DISABLE_WEBCONFIG
#include "webconfig_framework.h"
#endif

extern int msqid;
#else
int msqid = 0;
key_t key = 1234;
#endif
#define RRD_TMP_DIR "/tmp/"
#ifndef DISABLE_WEBCONFIG
uint32_t gWebCfgBloBVersion = 0;
#endif
rbusHandle_t    rrdRbusHandle;

// File-local storage for profile category
static char RRDProfileCategory[BUF_LEN_256] = "all";
#define MAX_PROFILE_JSON_SIZE 32768

// Helper functions for profile category file-based storage
int load_profile_category(void) {
    FILE *fp = fopen(RRD_PROFILE_CATEGORY_FILE, "r");
    if (fp) {
        if (fgets(RRDProfileCategory, sizeof(RRDProfileCategory), fp)) {
            // Remove trailing newline
            char *newline = strchr(RRDProfileCategory, '\n');
            if (newline) *newline = '\0';
            fclose(fp);
            return 0;
        }
        fclose(fp);
    }
    // Default to "all" if file doesn't exist or read fails
    strncpy(RRDProfileCategory, "all", sizeof(RRDProfileCategory) - 1);
    RRDProfileCategory[sizeof(RRDProfileCategory) - 1] = '\0';
    return -1;
}

int save_profile_category(void) {
    int fd, ret = -1;
    fd = open(RRD_PROFILE_CATEGORY_FILE, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd >= 0) {
        FILE *fp = fdopen(fd, "w");
        if (fp) {
            if (fprintf(fp, "%s\n", RRDProfileCategory) > 0) {
                ret = 0;
            }
            fclose(fp); // This also closes the underlying fd
        } else {
            close(fd); // Close fd if fdopen failed
        }
    }
    return ret;
}

#define DATA_HANDLER_SET_MACRO \
    { \
        NULL, \
        rrd_SetHandler, \
        NULL, \
        NULL, \
        NULL, \
        NULL \
    }

#define DATA_HANDLER_GET_MACRO \
    { \
        rrd_GetHandler, \
        NULL, \
        NULL, \
        NULL, \
        NULL, \
        NULL \
    }

// Data elements for profile data RBUS provider
rbusDataElement_t profileDataElements[2] = {
    {
        RRD_SET_PROFILE_EVENT,
        RBUS_ELEMENT_TYPE_PROPERTY,
        DATA_HANDLER_SET_MACRO
    },
    {
        RRD_GET_PROFILE_EVENT,
        RBUS_ELEMENT_TYPE_PROPERTY, 
        DATA_HANDLER_GET_MACRO
    }
};

/*Function: RRD_subscribe
 *Details: This helps to perform Bus init/connect and event handler registration for receiving
 *events from the TR181 parameter.
 *Input: NULL
 *Output: 0 for success and non 0 for failure
 */

int RRD_subscribe()
{
    int ret = 0;

    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: ...Entering... \n", __FUNCTION__, __LINE__);
#ifdef IARMBUS_SUPPORT
    ret = RRD_IARM_subscribe();
    if (ret != 0)
    {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: IARM Subscribe!!! \n ", __FUNCTION__, __LINE__);
	return ret;
    }
#endif
    //RBUS Event Subscribe for RRD
    ret = rbus_open(&rrdRbusHandle, REMOTE_DEBUGGER_RBUS_HANDLE_NAME);
    if (ret != 0)
    {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: RBUS Open Failed!!! \n ", __FUNCTION__, __LINE__);
        return ret;
    }
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: SUCCESS: RBUS Open! \n", __FUNCTION__, __LINE__);
#if !defined(GTEST_ENABLE)
    subscriptions[0].eventName = RRD_SET_ISSUE_EVENT;
    subscriptions[0].filter = NULL;
    subscriptions[0].duration = 0;
    subscriptions[0].handler  = _remoteDebuggerEventHandler;
    subscriptions[0].userData = NULL;

#ifndef DISABLE_WEBCONFIG
    subscriptions[1].eventName = RRD_WEBCFG_ISSUE_EVENT;
    subscriptions[1].filter = NULL;
    subscriptions[1].duration = 0;
    subscriptions[1].handler  = _remoteDebuggerWebCfgDataEventHandler;
    subscriptions[1].userData = NULL;
#endif

#ifdef IARMBUS_SUPPORT
#ifdef USE_L2_SUPPORT
#ifndef DISABLE_WEBCONFIG
   subscriptions[2].eventName = RDM_DOWNLOAD_EVENT;
   subscriptions[2].filter = NULL;
   subscriptions[2].duration = 0;
   subscriptions[2].handler  = _rdmDownloadEventHandler;
   subscriptions[2].userData = NULL;
   ret = rbusEvent_SubscribeEx(rrdRbusHandle, subscriptions, 3, 60);
#else
    subscriptions[1].eventName = RDM_DOWNLOAD_EVENT;
    subscriptions[1].filter = NULL;
    subscriptions[1].duration = 0;
    subscriptions[1].handler  = _rdmDownloadEventHandler;
    subscriptions[1].userData = NULL;
    ret = rbusEvent_SubscribeEx(rrdRbusHandle, subscriptions, 2, 60);
#endif
#else
#ifndef DISABLE_WEBCONFIG
   ret = rbusEvent_SubscribeEx(rrdRbusHandle, subscriptions, 2, 60);
#else
    ret = rbusEvent_SubscribeEx(rrdRbusHandle, subscriptions, 1, 60);
#endif
#endif
#else
#ifndef DISABLE_WEBCONFIG
   subscriptions[2].eventName = RDM_DOWNLOAD_EVENT;
   subscriptions[2].filter = NULL;
   subscriptions[2].duration = 0;
   subscriptions[2].handler  = _rdmDownloadEventHandler;
   subscriptions[2].userData = NULL;
   ret = rbusEvent_SubscribeEx(rrdRbusHandle, subscriptions, 3, 60);
#else
    subscriptions[1].eventName = RDM_DOWNLOAD_EVENT;
    subscriptions[1].filter = NULL;
    subscriptions[1].duration = 0;
    subscriptions[1].handler  = _rdmDownloadEventHandler;
    subscriptions[1].userData = NULL;
    ret = rbusEvent_SubscribeEx(rrdRbusHandle, subscriptions, 2, 60);
#endif
#endif
#endif
    if(ret != 0)
    {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: RBUS Event Subscribe for RRD return value is : %s \n ", __FUNCTION__, __LINE__, rbusError_ToString((rbusError_t)ret));
    }
    else
    {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: SUCCESS: RBUS Event Subscribe for RRD done! \n", __FUNCTION__, __LINE__);
    }

    // Load profile category from file
    if (load_profile_category() == 0) {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Loaded profile category: %s\n", __FUNCTION__, __LINE__, RRDProfileCategory);
    } else {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: No stored profile category, defaulting to 'all'\n", __FUNCTION__, __LINE__);
    }

    // Register RBUS data elements for profile data provider
    int res = rbus_regDataElements(rrdRbusHandle, 2, profileDataElements);
    if (res != RBUS_ERROR_SUCCESS) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: RBUS regDataElements failed with error: %d\n", __FUNCTION__, __LINE__, res);
        if (ret == RBUS_ERROR_SUCCESS) {
            ret = res;
        }
    } else {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: SUCCESS: RBUS profile data elements registered\n", __FUNCTION__, __LINE__);
    }

#ifndef DISABLE_WEBCONFIG
    webconfigFrameworkInit();
#endif
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: ...Exiting.. \n", __FUNCTION__, __LINE__);
    return ret;
}

bool checkAppendRequest(char *issueRequest)
{
    size_t issuestr_len = strlen(issueRequest);
    size_t suffixstr_len = strlen(APPEND_SUFFIX);
    char *suffixptr = NULL;

    suffixptr = issueRequest + issuestr_len - suffixstr_len;

    if (issuestr_len >= suffixstr_len)
    {
        if (strcmp(suffixptr, APPEND_SUFFIX) == 0)
        {
            RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]:Remove suffix from the issuetype to process the request \n", __FUNCTION__, __LINE__);
            issueRequest[issuestr_len - suffixstr_len] = '\0';
            return true;
        }
    }
    return false;
}

#ifndef DISABLE_WEBCONFIG
void webconfigFrameworkInit()
{
    char *sub_doc = "remotedebugger";

    blobRegInfo *blobData;
    blobData = (blobRegInfo*) malloc( sizeof(blobRegInfo));
    memset(blobData, 0, sizeof(blobRegInfo));
    strncpy( blobData->subdoc_name, sub_doc, sizeof(blobData->subdoc_name) - 1);
    blobData->subdoc_name[sizeof(blobData->subdoc_name) - 1] = '\0';

    register_sub_docs(blobData, 1 /*SubDoc Count*/, NULL, NULL);
}

uint32_t getBlobVersion(char* subdoc)
{
        return gWebCfgBloBVersion;
}

/* API to update the subdoc version */
int setBlobVersion(char* subdoc,uint32_t version)
{
        gWebCfgBloBVersion = version;
        return 0;
}
#endif

void RRDMsgDeliver(int msgqid, data_buf *sbuf)
{
    msgRRDHdr msgHdr;
    size_t msgLen = -1;

    if (!sbuf)
    {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: NULL data buffer passed to message queue deliver\n", __FUNCTION__, __LINE__);
        return;
    }

    msgHdr.type = RRD_EVENT_MSG_REQUEST;
    msgHdr.mbody = (void *)sbuf;
    msgLen = sizeof(msgHdr.mbody);

    if (msgsnd(msgqid, (void *)&msgHdr, msgLen, 0) < 0)
    {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Message Sending failed with ID=%d MSG=%s Size=%d Type=%u MbufSize=%d !!! \n", __FUNCTION__, __LINE__, msgqid, sbuf->mdata, sizeof(sbuf->mdata), sbuf->mtype, msgLen);
        RRD_data_buff_deAlloc(sbuf);
        exit(1);
    }
}

/*Function:  RRD_data_buff_init
 *  *Details: Initialize the data buffer for MSG Queue
 *  *Input: Pointer to Data Buffer and Event Id
 *  *Output: NULL
 *    */
void RRD_data_buff_init(data_buf *sbuf, message_type_et sndtype, deepsleep_event_et deepSleepEvent)
{
    sbuf->mtype = sndtype;
    sbuf->mdata = NULL;
    sbuf->jsonPath = NULL;
    sbuf->inDynamic = false;
    sbuf->appendMode = false;
    sbuf->dsEvent = deepSleepEvent;
    sbuf->suffix = NULL;
#ifdef ENABLE_RDK_OTLP
    sbuf->traceparent[0] = '\0';
#endif
}

/*Function:  RRD_data_buff_deAlloc
 *  *Details: De Aollocate Data Buffer
 *  *Input: Pointer to Data Buffer
 *  *Output:void
 *    */
void RRD_data_buff_deAlloc(data_buf *sbuf)
{
    if (sbuf)
    {
        if (sbuf->mdata)
        {
            free(sbuf->mdata);
        }

        if (sbuf->jsonPath)
        {
            free(sbuf->jsonPath);
        }
        if (sbuf->suffix)
        {
            free(sbuf->suffix);
        }
        free(sbuf);
    }
}

/*
 * @function _remoteDebuggerEventHandler
 * @brief Receives the RBUS event and sends the value as a message in the message-queue to the thread function.
 * @param rbusHandle_t handle - RBUS handle.
 * @param rbusEvent_t const* event - RBUS event object.
 * @param rbusEventSubscription_t* subscription - RBUS event subscription object.
 * @return void
 */
#if !defined(GTEST_ENABLE)
void _rdmDownloadEventHandler(rbusHandle_t handle, rbusEvent_t const* event, rbusEventSubscription_t* subscription)
{
    data_buf *sendbuf;
    int recPkglen = 0, rrdjsonlen = 0, recPkgNamelen = 0;
    cacheData *cache = NULL;

    rbusError_t retCode = RBUS_ERROR_BUS_ERROR;
    rbusValue_t value = NULL;
    rbusValue_Init(&value);
    char const* issue = NULL;
    retCode = rbus_get(rrdRbusHandle, RRD_SET_ISSUE_EVENT, &value);
    if(retCode != RBUS_ERROR_SUCCESS || value == NULL)
    {
         RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: RBUS get failed for the event [%s]\n", __FUNCTION__, __LINE__, RRD_SET_ISSUE_EVENT);
	 return;
    }	
    RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: issue type_value: = [%s]\n", __FUNCTION__, __LINE__, rbusValue_GetString(value, NULL));
    issue =rbusValue_GetString(value, NULL);
    char *dot_position = strchr(issue, '.'); // Find the first occurrence of '.'
    if (dot_position != NULL) 
    {
        *dot_position = '\0'; // Replace '.' with null terminator
    }
    size_t len = strlen(RDM_PKG_PREFIX) + strlen(issue) + 1;

    char *pkg_name = (char *)malloc(len);
    if(pkg_name == NULL)
    {
        return;
    }
    strncpy(pkg_name, RDM_PKG_PREFIX, len - 1);
    pkg_name[len - 1] = '\0';
    strncat(pkg_name, issue, len - strlen(RDM_PKG_PREFIX) - 1);
    RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: pkg_name : [%s]\n",  __FUNCTION__, __LINE__, pkg_name);

    char *pkg_inst_path = (char *)malloc(strlen(RRD_TMP_DIR) + strlen(pkg_name) + 1);
    if( pkg_inst_path == NULL)
    {
        return;
    }
    snprintf(pkg_inst_path, strlen(RRD_TMP_DIR) + strlen(pkg_name) + 1, "%s%s", RRD_TMP_DIR, pkg_name);
    RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: pkg_inst_path : [%s]\n",  __FUNCTION__, __LINE__, pkg_inst_path);
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: ...Entering... \n", __FUNCTION__, __LINE__);

    (void)(handle);
    (void)(subscription);
    RDK_LOG(RDK_LOG_INFO, LOG_REMDEBUG, "[%s:%d]: Received event for RDM_DOWNLOAD_EVENT %s \n", __FUNCTION__, __LINE__, RDM_DOWNLOAD_EVENT);
    cache = findPresentInCache(pkg_name);
    if (cache != NULL)
    {
    	RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Package found in Cache...%s \n", __FUNCTION__, __LINE__, cache->issueString);
    	RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Package Details jsonPath: %s \n", __FUNCTION__, __LINE__, pkg_inst_path);
    	rrdjsonlen = strlen(RRD_JSON_FILE);
    	recPkglen = strlen(pkg_inst_path) + 1;
    	recPkgNamelen = strlen(cache->issueString) + 1;
    	RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]:recPkgNamelen=%d recPkglen=%d rrdjsonlen=%d \n", __FUNCTION__, __LINE__, recPkgNamelen, recPkglen, rrdjsonlen);
	sendbuf = (data_buf *)malloc(sizeof(data_buf));
    	RRD_data_buff_init(sendbuf, EVENT_MSG, RRD_DEEPSLEEP_RDM_PKG_INSTALL_COMPLETE);
    	sendbuf->mdata = (char *) calloc(recPkgNamelen, sizeof(char));
	if(!sendbuf->mdata)
        {
            RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Memory Allocation Failed for the rdm download event \n", __FUNCTION__, __LINE__);
            RRD_data_buff_deAlloc(sendbuf);
            return;
        }
	RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]:JSON_PATH_LEN=%d \n", __FUNCTION__, __LINE__, recPkglen + rrdjsonlen);
    	sendbuf->jsonPath = (char *)calloc(recPkglen + rrdjsonlen, sizeof(char));
    	if (!sendbuf->jsonPath)
        {
            RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Memory Allocation Failed for the rdm download event \n", __FUNCTION__, __LINE__);
            RRD_data_buff_deAlloc(sendbuf);
            return;
        }
	RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Cache.issueString=%s Cache.issueString.Len=%d\n", __FUNCTION__, __LINE__, cache->issueString, strlen(cache->issueString));
    	strncpy((char *)sendbuf->mdata, cache->issueString, recPkgNamelen);
	RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: IssueType: %s...\n", __FUNCTION__, __LINE__, (char *)sendbuf->mdata);
        snprintf(sendbuf->jsonPath, strlen(pkg_inst_path) + rrdjsonlen + 1, "%s%s", pkg_inst_path, RRD_JSON_FILE);
    	sendbuf->inDynamic = true;
	if (checkAppendRequest(sendbuf->mdata))
    	{
        	RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]:Received command apppend request for the issue \n", __FUNCTION__, __LINE__);
        	sendbuf->inDynamic = false;
        	sendbuf->appendMode = true;
    	}		    
    	RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: IssueType: %s... jsonPath: %s... \n", __FUNCTION__, __LINE__, (char *)sendbuf->mdata, sendbuf->jsonPath);
    	RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Copying Message Received to the queue.. \n", __FUNCTION__, __LINE__);
    	RRDMsgDeliver(msqid, sendbuf);
	RDK_LOG(RDK_LOG_INFO, LOG_REMDEBUG, "[%s:%d]: SUCCESS: Message sending Done, ID=%d MSG=%s Size=%d Type=%u AppendMode=%d! \n", __FUNCTION__, __LINE__, msqid, sendbuf->mdata, strlen(sendbuf->mdata), sendbuf->mtype, sendbuf->appendMode);
	/* coverity[leaked_storage] */
	remove_item(cache);
    }
    else
    {
    RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Package not requested... %s \n", __FUNCTION__, __LINE__, pkg_name);
    }
    free(pkg_name);
    free(pkg_inst_path);
}
void _remoteDebuggerEventHandler(rbusHandle_t handle, rbusEvent_t const* event, rbusEventSubscription_t* subscription)
{
    char *dataMsg = NULL;
#ifdef ENABLE_RDK_OTLP
    char traceparent[RRD_TRACE_CONTEXT_MAX] = {0};
    char tracestate[RRD_TRACE_CONTEXT_MAX] = {0};
#endif
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: ...Entering... \n", __FUNCTION__, __LINE__);

	(void)(handle);
    (void)(subscription);

    rbusValue_t value = rbusObject_GetValue(event->data, "value");

    RDK_LOG(RDK_LOG_INFO, LOG_REMDEBUG, "[%s:%d]: Received event for RRD_SET_ISSUE_EVENT %s \n", __FUNCTION__, __LINE__, RRD_SET_ISSUE_EVENT);
    if(!value)
    {
        RDK_LOG(RDK_LOG_INFO, LOG_REMDEBUG, "[%s:%d]: event->data value is NULL \n", __FUNCTION__, __LINE__);
        return;
    }

    int len = strlen(rbusValue_GetString(value, NULL))+1;
    dataMsg = (char *) calloc(1, len);
    if(!dataMsg)
    {
        RDK_LOG(RDK_LOG_ERROR,LOG_REMDEBUG,"[%s:%d]: Memory Allocation Failed for %s \n", __FUNCTION__, __LINE__, rbusValue_ToString(value, NULL, 0));
        return;
    }
    strncpy(dataMsg, rbusValue_GetString(value, NULL), len-1);
    dataMsg[len-1]='\0';
    if (dataMsg[0] == '\0' || len <= 0  )
    {
        RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: Message Received is empty, Exit Processing!!! \n", __FUNCTION__, __LINE__);
        free(dataMsg);
    }
    else
    {
#ifdef ENABLE_RDK_OTLP
        if (rbusHandle_GetTraceContextAsString(handle, traceparent, sizeof(traceparent), tracestate, sizeof(tracestate)) == RBUS_ERROR_SUCCESS && traceparent[0] != '\0')
        {
            rdk_otlp_start_child_from_traceparent(traceparent, "remotedebugger.rbus_callback");
        }
        if (traceparent[0] != '\0')
        {
            rdk_otlp_finish_child_span();
        }
        data_buf *sbuf = (data_buf *)malloc(sizeof(data_buf));
        if (sbuf)
        {
            RRD_data_buff_init(sbuf, EVENT_MSG, RRD_DEEPSLEEP_INVALID_DEFAULT);
            sbuf->mdata = dataMsg;
            strncpy(sbuf->traceparent, traceparent, sizeof(sbuf->traceparent) - 1);
            if (checkAppendRequest(sbuf->mdata))
            {
                sbuf->appendMode = true;
            }
            RRDMsgDeliver(msqid, sbuf);
        }
        else
        {
            free(dataMsg);
        }
    #else
        pushIssueTypesToMsgQueue(dataMsg, EVENT_MSG);
#endif
        /* coverity[leaked_storage] */
    }

    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: ...Exiting...\n", __FUNCTION__, __LINE__);
}

#ifndef DISABLE_WEBCONFIG
void _remoteDebuggerWebCfgDataEventHandler(rbusHandle_t handle, rbusEvent_t const* event, rbusEventSubscription_t* subscription)
{
    char *inString = NULL;

    (void)(handle);
    (void)(subscription);

    rbusValue_t value = rbusObject_GetValue(event->data, "value");

    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: ...Entering... \n", __FUNCTION__, __LINE__);
    RDK_LOG(RDK_LOG_INFO, LOG_REMDEBUG, "[%s:%d]: Received event for RRD_WEBCFG_ISSUE_EVENT %s \n", __FUNCTION__, __LINE__, RRD_WEBCFG_ISSUE_EVENT);
    if (value)
	{
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG,
            "[%s:%d]: Data from TR69 Parameter for REMOTE_DEBUGGER_WEBCFGDATA %s \n",
            __FUNCTION__, __LINE__,
            rbusValue_ToString(value, NULL, 0));

      const char *str = rbusValue_GetString(value, NULL);

        if (str)
        {
            size_t len = strlen(str) + 1;

             inString = (char *)calloc(1, len);

            if (inString)
            {
                strncpy(inString, str, len - 1);
                inString[len - 1] = '\0';

                pushIssueTypesToMsgQueue(inString, EVENT_WEBCFG_MSG);
            }
         }
      }
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: ...Exit... \n", __FUNCTION__, __LINE__);
}
#endif
#endif
void pushIssueTypesToMsgQueue(char *issueTypeList, message_type_et sndtype)
{
    data_buf *sbuf = NULL;
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Copying Message Received to the queue.. \n", __FUNCTION__, __LINE__);
    sbuf = (data_buf *)malloc(sizeof(data_buf));
    if (!sbuf)
    {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Memory Allocation Failed\n", __FUNCTION__, __LINE__);
    }
    else
    {
        RRD_data_buff_init(sbuf, sndtype, RRD_DEEPSLEEP_INVALID_DEFAULT);
        sbuf->mdata = issueTypeList;
        if (checkAppendRequest(sbuf->mdata))
        {
            RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]:Received command apppend request for the issue \n", __FUNCTION__, __LINE__);
            sbuf->appendMode = true;
        }
        RRDMsgDeliver(msqid, sbuf);
        RDK_LOG(RDK_LOG_INFO, LOG_REMDEBUG, "[%s:%d]: SUCCESS: Message sending Done, ID=%d MSG=%s Size=%d Type=%u AppendMode=%d! \n", __FUNCTION__, __LINE__, msqid, sbuf->mdata, strlen(sbuf->mdata), sbuf->mtype, sbuf->appendMode);
    }
}

/*Function: RRD_unsubscribe

 *Details: This helps to perform Bus disconnect/terminate and unregister event handler.
 *Input: NULL
 *Output: 0 for success and non-zero for failure
 */

int RRD_unsubscribe()
{
    int ret = 0;

    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: ...Entering... \n", __FUNCTION__, __LINE__);
#if defined(IARMBUS_SUPPORT) || defined(GTEST_ENABLE)
    ret = RRD_IARM_unsubscribe();
    if (ret != 0)
    {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: IARM Unsubscribe failed!!! \n ", __FUNCTION__, __LINE__);
        return ret;
    }
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: SUCCESS: IARM_Bus Unsubscribe done!\n", __FUNCTION__, __LINE__);
#endif
#if !defined(GTEST_ENABLE)
#ifdef IARMBUS_SUPPORT
#ifdef USE_L2_SUPPORT
#ifndef DISABLE_WEBCONFIG
    ret = rbusEvent_UnsubscribeEx(rrdRbusHandle, subscriptions, 3);
#else
    ret = rbusEvent_UnsubscribeEx(rrdRbusHandle, subscriptions, 2);
#endif
#else
#ifndef DISABLE_WEBCONFIG
    ret = rbusEvent_UnsubscribeEx(rrdRbusHandle, subscriptions, 2);
#else
    ret = rbusEvent_UnsubscribeEx(rrdRbusHandle, subscriptions, 1);
#endif
#endif
#else
#ifndef DISABLE_WEBCONFIG
    ret = rbusEvent_UnsubscribeEx(rrdRbusHandle, subscriptions, 3);
#else
    ret = rbusEvent_UnsubscribeEx(rrdRbusHandle, subscriptions, 2);
#endif
#endif

    if (ret != 0)
    {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG,"[%s:%d]: RBUS Unsubscribe EventHandler for RRD failed!!! \n",__FUNCTION__, __LINE__);
        return ret;
    }

    // Unregister RBUS data elements for profile data provider
    ret = rbus_unregDataElements(rrdRbusHandle, 2, profileDataElements);
    if (ret != RBUS_ERROR_SUCCESS) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: RBUS unregDataElements failed with error: %d\n", __FUNCTION__, __LINE__, ret);
    } else {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: SUCCESS: RBUS profile data elements unregistered\n", __FUNCTION__, __LINE__);
    }

    ret = rbus_close(rrdRbusHandle);
    if (ret != 0)
    {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: RBUS Termination failed!!! \n ", __FUNCTION__, __LINE__);
	return ret;
    }
    else
    {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: SUCCESS: RBUS Termination done!\n", __FUNCTION__, __LINE__);
    }

    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: ...Exiting...\n", __FUNCTION__, __LINE__);
#endif
    return ret;
}
/**
 * @brief Set handler for RDK Remote Debugger profile category selection
 */
rbusError_t rrd_SetHandler(rbusHandle_t handle, rbusProperty_t prop, rbusSetHandlerOptions_t* opts)
{
    rbusValue_t value;
    rbusValueType_t type;
    char const* propertyName;

    (void)handle;
    (void)opts;

    if(prop == NULL) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: NULL property passed to set handler\n", __FUNCTION__, __LINE__);
        return RBUS_ERROR_INVALID_INPUT;
    }

    propertyName = rbusProperty_GetName(prop);
    if(propertyName == NULL) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: NULL property name in set handler\n", __FUNCTION__, __LINE__);
        return RBUS_ERROR_INVALID_INPUT;
    }

    value = rbusProperty_GetValue(prop);
    if(value == NULL) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: NULL property value for [%s]\n", __FUNCTION__, __LINE__, propertyName);
        return RBUS_ERROR_INVALID_INPUT;
    }

    type = rbusValue_GetType(value);

    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Set handler called for [%s]\n", __FUNCTION__, __LINE__, propertyName);

    if(strcmp(propertyName, RRD_SET_PROFILE_EVENT) == 0) {
        if (type == RBUS_STRING) {
            const char* str = rbusValue_GetString(value, NULL);
            if(str == NULL) {
                RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: NULL string for setProfileData\n", __FUNCTION__, __LINE__);
                return RBUS_ERROR_INVALID_INPUT;
            }
            if(strlen(str) > BUF_LEN_256 - 1) {
                RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: String too long for setProfileData\n", __FUNCTION__, __LINE__);
                return RBUS_ERROR_INVALID_INPUT;
            }

            strncpy(RRDProfileCategory, str, sizeof(RRDProfileCategory)-1);
            RRDProfileCategory[sizeof(RRDProfileCategory)-1] = '\0';
            RDK_LOG(RDK_LOG_INFO, LOG_REMDEBUG, "[%s:%d]: setProfileData value: %s\n", __FUNCTION__, __LINE__, RRDProfileCategory);

            // Store the category selection to file
            if(save_profile_category() != 0) {
                RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Failed to store profile category\n", __FUNCTION__, __LINE__);
                return RBUS_ERROR_BUS_ERROR;
            }
            
            RDK_LOG(RDK_LOG_INFO, LOG_REMDEBUG, "[%s:%d]: Successfully set profile category to: %s\n", __FUNCTION__, __LINE__, RRDProfileCategory);
            return RBUS_ERROR_SUCCESS;
        } else {
            RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Invalid type for setProfileData\n", __FUNCTION__, __LINE__);
            return RBUS_ERROR_INVALID_INPUT;
        }
    }
    
    return RBUS_ERROR_INVALID_INPUT;
}

/**
 * @brief Check if a category has direct commands (not nested structure)
 */
bool has_direct_commands(cJSON *category)
{
    cJSON *item = NULL;
    if (!category) {
        return false;
    }
    cJSON_ArrayForEach(item, category) {
        if (cJSON_IsObject(item)) {
            cJSON *commands = cJSON_GetObjectItem(item, "Commands");
            if (commands && cJSON_IsString(commands)) {
                return true;
            }
        }
    }
    return false;
}

/**
 * @brief Read and validate JSON profile file
 */
char* read_profile_json_file(const char* filename, long* file_size)
{
    if (filename == NULL || file_size == NULL) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: filename or file_size is NULL\n", __FUNCTION__, __LINE__);
        return NULL;
    }

    *file_size = 0;
    FILE *fp = rrd_open_profile_file(filename);
    if (!fp) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Unable to read profile file from %s\n", __FUNCTION__, __LINE__, filename);
        return NULL;
    }
    
    fseek(fp, 0L, SEEK_END);

    long fileSz = ftell(fp);
    if (fileSz < 0) {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Failed to determine file size for %s\n", __FUNCTION__, __LINE__, filename);
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    
    if (fileSz <= 0 || fileSz >= MAX_PROFILE_JSON_SIZE) {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Invalid file size: %ld\n", __FUNCTION__, __LINE__, fileSz);
        fclose(fp);
        return NULL;
    }
    
    char *jsonBuffer = malloc(fileSz + 1);
    if (!jsonBuffer) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Memory allocation failed for JSON buffer\n", __FUNCTION__, __LINE__);
        fclose(fp);
        return NULL;
    }
    
    size_t bytesRead = fread(jsonBuffer, 1U, (size_t)fileSz, fp);
    if (bytesRead != (size_t)fileSz) {
        jsonBuffer[bytesRead] = '\0';
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Failed to read complete profile file from %s (expected %ld bytes, read %zu bytes)\n", __FUNCTION__, __LINE__, filename, fileSz, bytesRead);
        fclose(fp);
        free(jsonBuffer);
        return NULL;
    }
    jsonBuffer[bytesRead] = '\0';
    fclose(fp);
    
    *file_size = (long)bytesRead;
    return jsonBuffer;
}

/**
 * @brief Generate JSON for all categories
 */
char* get_all_categories_json(cJSON* json)
{
    cJSON *response = cJSON_CreateObject();

    if (!json) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: json is NULL\n", __FUNCTION__, __LINE__);
        char *result_str = cJSON_Print(response);
        cJSON_Delete(response);
        return result_str;
    }

    cJSON *category = NULL;
    cJSON_ArrayForEach(category, json) {
        if (cJSON_IsObject(category) && category->string) {
            if (has_direct_commands(category)) {
                // Create array for this category's issue types
                cJSON *issueTypesArray = cJSON_CreateArray();
                cJSON *issueType = NULL;
                cJSON_ArrayForEach(issueType, category) {
                    if (cJSON_IsObject(issueType) && issueType->string) {
                        cJSON_AddItemToArray(issueTypesArray, cJSON_CreateString(issueType->string));
                    }
                }
                
                // Add this category and its issue types to response
                if (cJSON_GetArraySize(issueTypesArray) > 0) {
                    cJSON_AddItemToObject(response, category->string, issueTypesArray);
                } else {
                    cJSON_Delete(issueTypesArray);
                }
            }
        }
    }
    
    char *result_str = cJSON_Print(response);
    cJSON_Delete(response);
    return result_str;
}

/**
 * @brief Generate JSON for specific category
 */
char* get_specific_category_json(cJSON* json, const char* category_name)
{
    cJSON *category = cJSON_GetObjectItem(json, category_name);
    if (!category || !cJSON_IsObject(category)) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Category %s not found \n", __FUNCTION__, __LINE__, category_name);
        return get_all_categories_json(json);
    }
    
    if (!has_direct_commands(category)) {
        cJSON *empty_array = NULL;
        char *result_str = NULL;

        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Category %s has nested structure, returning empty\n", 
            __FUNCTION__, __LINE__, category_name);

        empty_array = cJSON_CreateArray();
        result_str = cJSON_Print(empty_array);
        cJSON_Delete(empty_array);
        return result_str;
    }
    
    cJSON *issueTypes = cJSON_CreateArray();
    cJSON *issueType = NULL;
    cJSON_ArrayForEach(issueType, category) {
        if (cJSON_IsObject(issueType) && issueType->string) {
            cJSON_AddItemToArray(issueTypes, cJSON_CreateString(issueType->string));
        }
    }
    
    char *result_str = cJSON_Print(issueTypes);
    cJSON_Delete(issueTypes);
    return result_str;
}

/**
 * @brief Set RBUS property response with JSON string
 */
rbusError_t set_rbus_response(rbusProperty_t prop, const char* json_str)
{
    rbusValue_t rbusValue = NULL;

    if (!prop || !json_str) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Invalid input: prop=%p json_str=%p\n",
                __FUNCTION__, __LINE__, (void*)prop, (void*)json_str);
        return RBUS_ERROR_BUS_ERROR;
    }

    rbusValue_Init(&rbusValue);
    if (!rbusValue) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: rbusValue_Init failed\n", __FUNCTION__, __LINE__);
        return RBUS_ERROR_BUS_ERROR;
    }

    rbusValue_SetString(rbusValue, json_str);
    rbusProperty_SetValue(prop, rbusValue);
    rbusValue_Release(rbusValue);
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Successfully returned profile data\n", __FUNCTION__, __LINE__);
    return RBUS_ERROR_SUCCESS;
}

/**
 * @brief Get handler for RDK Remote Debugger profile data retrieval
 */
rbusError_t rrd_GetHandler(rbusHandle_t handle, rbusProperty_t prop, rbusGetHandlerOptions_t* opts)
{
    (void)handle;
    (void)opts;

    char const* propertyName = rbusProperty_GetName(prop);
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Get handler called for [%s]\n", __FUNCTION__, __LINE__, propertyName);

    if(strcmp(propertyName, RRD_GET_PROFILE_EVENT) != 0) {
        return RBUS_ERROR_INVALID_INPUT;
    }
    
    const char *filename = RRD_JSON_FILE;
    long file_size;
    
    // Read JSON file
    char *jsonBuffer = read_profile_json_file(filename, &file_size);
    if (!jsonBuffer) {
        return RBUS_ERROR_BUS_ERROR;
    }
    
    // Parse JSON
    cJSON *json = cJSON_Parse(jsonBuffer);
    if (!json) {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Failed to parse JSON from %s\n", __FUNCTION__, __LINE__, filename);
        free(jsonBuffer);
        return RBUS_ERROR_BUS_ERROR;
    }
    
    RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: JSON parsed successfully, processing categories\n", __FUNCTION__, __LINE__);
    
    // Generate appropriate JSON response
    char *result_str = NULL;
    if (strlen(RRDProfileCategory) == 0 || strcmp(RRDProfileCategory, "all") == 0) {
        result_str = get_all_categories_json(json);
    } else {
        result_str = get_specific_category_json(json, RRDProfileCategory);
    }
    
    // Set RBUS response
    rbusError_t error = set_rbus_response(prop, result_str);
    
    // Log success if getHandler completed successfully
    if (error == RBUS_ERROR_SUCCESS) {
        RDK_LOG(RDK_LOG_INFO, LOG_REMDEBUG, "[%s:%d]: getHandler completed successfully for property [%s] with category [%s]\n", 
                __FUNCTION__, __LINE__, propertyName, RRDProfileCategory);
    }
    
    // Cleanup
    cJSON_Delete(json);
    free(jsonBuffer);
    cJSON_free(result_str);
    
    return error;
}
