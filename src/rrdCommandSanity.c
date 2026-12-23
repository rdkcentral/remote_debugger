/*
 * If not stated otherwise in this file or this component's LICENSE file the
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

#include "rrdCommandSanity.h"
#include <ctype.h>
#include <stdint.h>

/*
 * @function updateBackgroundCmd
 * @brief Modifies the given command string by replacing instances of "&;" with "& "
 *              to handle commands specified for background execution properly.
 * @param char *str - The command string to be processed.
 * @return int - Returns 0 on success, or 1 if the input string is NULL.
 */
int updateBackgroundCmd(char * str)
{
    int i = 0;

    if(str == NULL)
    {
        return 1;
    }
    else
    {
        while(str[i]!='\0')
        {
            if(str[i]=='&' && str[i+1]==';') // replace '&;' in commands by '& '
            {
                str[i+1]=' ';
            }
            i++;
        }
    }

    return 0;
}

/*
 * @function replaceRRDLocation
 * @brief Replaces occurrences of the DEFAULT_DIR macro in the command string with the given
 *              directory location.
 * @param char* commandStr - The command string containing the macro to be replaced.
 * @param char* dirLocation - The directory location to replace the macro with.
 * @return char* - Returns the updated command string on success, or NULL on failure.
 */
char *replaceRRDLocation(char* commandStr, char* dirLocation)
{
    char *data = NULL;
    char *matchptr = NULL;
    char *iterptr = NULL;
    char *tempptr = NULL;
    size_t deflen = 0, dirlen = 0, cmdlen = 0;
    size_t datalen = 0,skiplen = 0;
    size_t cnt = 0;

    if (commandStr == NULL)
    {
        return NULL; 
    }
    if (dirLocation == NULL)
    {
        free(commandStr);
        return NULL;
    }
    cmdlen = strlen(commandStr);
    deflen = strlen(DEFAULT_DIR);
    dirlen = strlen(dirLocation);

    if (deflen == 0 || cmdlen == SIZE_MAX)
    {
        free(commandStr);
        return NULL;
    }
    
    RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: Command to be replaced: %s \n",__FUNCTION__,__LINE__,commandStr);
    iterptr = commandStr;
    while (NULL != (matchptr = strstr(iterptr, DEFAULT_DIR)))
    {
        cnt++;
        iterptr = matchptr + deflen;
    }

    if (dirlen >= deflen)
    {
       size_t diff = dirlen - deflen;

       if (cnt > 0 && diff > (SIZE_MAX - cmdlen - 1) / cnt)
       {
           free(commandStr);
           return NULL;
       }

       datalen = cmdlen + cnt * diff;
     } 
     else
     {
       datalen = cmdlen - (size_t)cnt * (deflen - dirlen);
     }
 
     data = malloc(datalen + 1); // allocate memory for updating directory location for MACRO commands

    if (data == NULL)
    {
        free(commandStr);
        return NULL;
    }
        tempptr = data;
        iterptr = commandStr;

        while ((matchptr = strstr(iterptr, DEFAULT_DIR)) != NULL)
        {
             skiplen = (size_t)(matchptr - iterptr);

           if (skiplen > (size_t)(data + datalen - tempptr) ||
               dirlen > (size_t)(data + datalen - tempptr) - skiplen)
           {
               free(data);
               free(commandStr);
               return NULL;
           }

    memcpy(tempptr, iterptr, skiplen);
    tempptr += skiplen;

    memcpy(tempptr, dirLocation, dirlen);
    tempptr += dirlen;

    iterptr = matchptr + deflen;
}

size_t remaining = strlen(iterptr);
size_t available = (size_t)(data + datalen + 1 - tempptr);

if (remaining >= available)
{
    free(data);
    free(commandStr);
    return NULL;
}

    memcpy(tempptr, iterptr, remaining + 1);
    RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: Command to be executed: %s \n",__FUNCTION__,__LINE__,data);
    free(commandStr); // free old command received with MACRO
    commandStr = (char *) data; // Update new command to the argument
    RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: Copying updated command to argument: %s \n",__FUNCTION__,__LINE__,commandStr);

    return commandStr;
}

/*
 * @function isCommandsValid
 * @brief Checks for harmful commands in the input command string against a list of
 *              sanctioned commands to prevent damage to platforms.
 * @param char *issuecmd - The command string to be validated.
 * @param cJSON *sanitylist - JSON object containing the list of sanctioned commands.
 * @return int - Returns 0 if the command is valid, or 1 if the command is harmful or invalid.
 */


static const char *g_blockedCommands[] =
{
    "rm",
    "kill",
    "pkill",
    "iptables",
    "ip6tables",
    NULL
};

static bool isBlockedCommand(const char *cmd)
{
    char buf[512];
    char *token;
    int i;

    if (!cmd)
    {
        return true;
    }

    if (strlen(cmd) >= sizeof(buf))
    {
       return true;
    }
    RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: Reading Sanity Commands List: \n",__FUNCTION__,__LINE__);
    
    strncpy(buf, cmd, sizeof(buf)-1);
    buf[sizeof(buf)-1] = '\0';

    token = strtok(buf, " \t;&|");

    while (token)
    {
            const char *compareToken = token;
            const char *base = strrchr(token, '/');

            if (base)
            {
                compareToken = base + 1;
            }
    for (i = 0; g_blockedCommands[i] != NULL; i++)
        {
            if (strcmp(compareToken, g_blockedCommands[i]) == 0)
            {
                RDK_LOG(RDK_LOG_ERROR,LOG_REMDEBUG,"[%s:%d]: Found harmful commands: %s, Exiting!!! \n",__FUNCTION__,__LINE__,compareToken);
                return true;
            }
        }

        token = strtok(NULL, " \t;&|");
    }

    return false;
}

int isCommandsValid(char *issuecmd)
{
    int result = 0;

    if (issuecmd == NULL)
    {
       return 1;
    }

    if (isBlockedCommand(issuecmd))
    {
        RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Blocked command detected\n", __FUNCTION__, __LINE__);
        return 1;
    }

    if (strchr(issuecmd, '&'))
    {
        RDK_LOG(RDK_LOG_DEBUG, LOG_REMDEBUG, "[%s:%d]: Received Commands to execute in background...\n", __FUNCTION__, __LINE__);
        result = updateBackgroundCmd(issuecmd);

        if (result != 0)
        {
            RDK_LOG(RDK_LOG_ERROR, LOG_REMDEBUG, "[%s:%d]: Removing special character failed!!!\n", __FUNCTION__, __LINE__);
            return 1;
        }
    }

    RDK_LOG(RDK_LOG_DEBUG,LOG_REMDEBUG,"[%s:%d]: Found valid Commands, Execute... \n",__FUNCTION__,__LINE__);
    return 0;
}
