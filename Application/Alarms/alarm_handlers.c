/**
 * Developed by: Clint Furrer
 */
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h> 
#include <errno.h>
#include <linux/input.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <linux/rtc.h>
#include <cjson/cJSON.h>
#include <syslog.h>

#include "alarm_handlers.h"
#include "QR_reader/qr_reader_app.h"

alarm_status_t alarm_status_bits;

 static void alarm_type_lookup(alarm_kind_t kind, char *data)
{
    switch(kind)
    {
        case ALARM_ONCE:
        strcpy(data, "once");
        break;

        case ALARM_DAILY:
        strcpy(data, "daily");
        break;
        
        case ALARM_WEEKLY:
        strcpy(data, "weekly");
        break;

        default:
        strcpy(data, "error");
        break;
    }
}

alarm_kind_t type_alarm_type_lookup(char *data)
{
    const char *types[] = {"once", "daily", "weekly"};
    alarm_kind_t temp = ERROR;

    for(int idx = 0; idx < 3; idx++)
    {
        if (strcmp(data, types[idx]) == 0)
        {
            temp = idx;
            break;
        }
    }
    return temp;
}

/**
 * 
 */
alarm_cmds_t alarm_cmd_lookup(char *data)
{
    const char *cmd_types[] = {"CMD_ALARM", "CMD_ALARM_DEL", "CMD_SETTIME"};
    alarm_cmds_t temp = CMD_ALARM;

    for(int idx = 0; idx < 3; idx++)
    {
        if (strcmp(data, cmd_types[idx]) == 0)
        {
            temp = idx;
            break;
        }
    }
    return temp;
}

/**
 *  Save off the alarm array list to a JSON file 
 *  for power cycle and reboot alarm list retention.
 */
int save_alarm_list(alarm_t *alarm_lst)
{
    ssize_t ret = 1;
    cJSON *root = cJSON_CreateObject(); //make base json object
    if (root == NULL)
    {
        syslog(LOG_ERR, "root failed in json %d\n", errno);
        cJSON_Delete(root);
        return -1;
    }
    
    cJSON *myarr = cJSON_CreateArray(); //make an array for alarms
    if (myarr == NULL)
    {
        syslog(LOG_ERR, "array create failed in json %d\n", errno);
        cJSON_Delete(root);
        cJSON_Delete(myarr);
        return -1;
    }

    cJSON_AddNumberToObject(root, "version", 1); //add version number
    cJSON_AddItemToObject(root, "alarms", myarr);   /* root owns arr now */
    //walk through the alarm array and add active alarms into json array as objects
    char kind_data[10];
    for(int idx = 0; idx < MAX_ALARMS; idx++)
    {
        if (alarm_lst[idx].in_use_FLG == 1)
        {
            cJSON *obj = cJSON_CreateObject(); //make object
            if (!obj)
            {
                syslog(LOG_ERR,"object create failed in json %d\n", errno);
                cJSON_Delete(root);
                return -1;
            }
            cJSON_AddNumberToObject(obj, "id", alarm_lst[idx].id);
            cJSON_AddStringToObject(obj, "name", alarm_lst[idx].name);
            alarm_type_lookup(alarm_lst[idx].kind, kind_data);
            cJSON_AddStringToObject(obj, "repeat", kind_data);
            if (alarm_lst[idx].kind == ALARM_ONCE)
            {
                cJSON_AddNumberToObject(obj, "at", alarm_lst[idx].at);
            }
            else
            {
                cJSON_AddNumberToObject(obj, "time", alarm_lst[idx].time_of_day);
                cJSON *days = cJSON_AddArrayToObject(obj, "days");
                for (int w = 0; w < 7; w++)
                {
                    if (alarm_lst[idx].day_mask & (1u << w))
                    {
                        cJSON_AddItemToArray(days, cJSON_CreateNumber(w));
                    }
                }
            }
            cJSON_AddItemToArray(myarr, obj); //add object to the array
        }
    }

    char *json_str = cJSON_Print(root); //make json object into string to write to file
    const char *json_str_ptr = json_str;
    cJSON_Delete(root);
    size_t datalen = strlen(json_str);
    int fd = open(ALARM_FILE ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0664); //make tmp file in case it fails OG file is safe
    if (fd < 0)
    {
        syslog(LOG_ERR,"file create failed %d\n", errno);
        cJSON_free(json_str);
        cJSON_Delete(root);
        return -1;
    }
    
    while ((datalen != 0) && (ret != 0))
    {
        syslog(LOG_DEBUG,"str_ptr=%p datalen=%zu\n", (const void *)json_str_ptr, datalen);
        ret = write(fd, json_str_ptr, datalen);
        if (ret == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }
            syslog(LOG_ERR,"write error %d\n", errno);
            break;
        }
        datalen -= ret;
        json_str_ptr += ret;
    }
    //clean up json object and push file and close
    syslog(LOG_DEBUG,"finishing save\n");
    fsync(fd);
    cJSON_free(json_str);
   
    close(fd);
    rename(ALARM_FILE ".tmp", ALARM_FILE); //make now OG file
    syslog(LOG_DEBUG,"alarms saved\n");
    return ret;
}

/**
 * 
 */
int json_alarms_to_alarm_lst(alarm_t *alarm_lst)
{
    int idx = 0;

    memset(alarm_lst, 0, sizeof(alarm_t) * MAX_ALARMS);

    int fd = open(ALARM_FILE, O_RDONLY ); 
    if (fd < 0)
    {
        syslog(LOG_ERR, "file open failed %d\n", errno);
        return -1;
    }

    char buffer[2048];
    char *buf_ptr = buffer;
    ssize_t ret = 1;
    size_t datalen = sizeof(buffer);
    //read the JSON out of the file
    while ((datalen != 0) && (ret != 0))
    {
        ret = read(fd, buf_ptr, datalen);
        if (ret < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            syslog(LOG_ERR, "read error %d\n", errno);
            close(fd);
            return -1;
        }
        datalen -= ret;
        buf_ptr += ret;
        if (datalen >= sizeof(buffer) - 1)
        {
            break; //file to big
        }
    }
    buf_ptr++;
    *buf_ptr = '\0';
    close(fd); //close file no longer needed

    // parse the JSON data
    cJSON *json = cJSON_Parse(buffer);
    if (json == NULL) {
        const char *error_ptr = cJSON_GetErrorPtr();
        if (error_ptr != NULL) {
            syslog(LOG_ERR, "Error: %s\n", error_ptr);
        }
        cJSON_Delete(json);
        return -1;
    }

    cJSON *version = cJSON_GetObjectItemCaseSensitive(json, "version");
    if (cJSON_IsNumber(version) && (version->valueint == 1))
    {
        cJSON *arr = cJSON_GetObjectItemCaseSensitive(json, "alarms");
        if (cJSON_IsArray(arr) == 1)
        {
            cJSON *alarm_member = NULL;
            cJSON_ArrayForEach(alarm_member, arr) //for loop
            {
                cJSON *id = cJSON_GetObjectItemCaseSensitive(alarm_member, "id");
                cJSON *name = cJSON_GetObjectItemCaseSensitive(alarm_member, "name");
                cJSON *repeat = cJSON_GetObjectItemCaseSensitive(alarm_member, "repeat");

                if (cJSON_IsString(repeat) && (repeat->valuestring != NULL))
                {
                    alarm_lst[idx].kind = type_alarm_type_lookup(repeat->valuestring);
                }
                else
                {
                    continue;
                }

                if (cJSON_IsNumber(id) == 1)
                {
                    alarm_lst[idx].id = id->valueint;
                    alarm_status_bits.id_cnt++;
                }
                else
                {
                    continue;
                }

                if (cJSON_IsString(name) && (name->valuestring != NULL))
                {
                    snprintf(alarm_lst[idx].name, sizeof(alarm_lst[idx].name), "%s", name->valuestring);
                }

                switch(alarm_lst[idx].kind)
                {
                    case ALARM_ONCE: {
                        cJSON *at = cJSON_GetObjectItemCaseSensitive(alarm_member, "at");
                        if (cJSON_IsNumber(at) == 1)
                        {
                            alarm_lst[idx].at = (time_t)at->valuedouble;
                        }
                        break;
                    }
                    case ALARM_DAILY: {
                        alarm_lst[idx].day_mask = 0x7F; //all days set
                        cJSON *tod = cJSON_GetObjectItemCaseSensitive(alarm_member, "time");
                        if (cJSON_IsNumber(tod) == 1)
                        {
                            if (tod->valueint < 0 || tod->valueint > 86399)
                            {
                                continue; //out of range skipping
                            }
                            alarm_lst[idx].time_of_day = tod->valueint;
                        }
                        break;
                    }
                    case ALARM_WEEKLY: {
                        cJSON *tod_wk = cJSON_GetObjectItemCaseSensitive(alarm_member, "time");
                        if (cJSON_IsNumber(tod_wk) == 1)
                        {
                            if (tod_wk->valueint < 0 || tod_wk->valueint > 86399)
                            {
                                continue; //out of range skipping
                            }
                            alarm_lst[idx].time_of_day = tod_wk->valueint;
                        }
                        cJSON *days = cJSON_GetObjectItemCaseSensitive(alarm_member, "days");
                        if (!cJSON_IsArray(days))
                        {
                            continue;
                        }
                        uint8_t mask = 0;
                        cJSON *d;
                        cJSON_ArrayForEach(d, days)
                        {
                            if (!cJSON_IsNumber(d))
                            {
                                continue;
                            }
                            int wday = d->valueint;
                            if (wday < 0 || wday > 6)
                            {
                                continue;
                            }
                            mask |= (uint8_t)(1u << wday);  /* set that weekday's bit */
                        }

                        if (mask == 0)
                        {
                            continue;                      /* empty list: alarm could never fire */
                        }
                        alarm_lst[idx].day_mask = mask;
                        break;
                    }
                    default: {
                     break;
                    }
                }
                alarm_lst[idx].in_use_FLG = 1;
                idx++;
                alarm_status_bits.num_alarms = idx;
                if(idx >= MAX_ALARMS)
                {
                    break;
                }
            }
        }
    }    
    //save off num alarms saved to array will be the idx of last alarm saved
    alarm_lst[0].num_alarms_in_lst = idx; 
    cJSON_Delete(json);
    return 0;
}

/**
 * 
 */
int arm_alarm(alarm_t *alarm_lst, int rtc_fd)
{
    int alarm_stat = -1;
    struct rtc_time rt;
    ioctl(rtc_fd, RTC_RD_TIME, &rt); //read current time
    struct tm tmv = {0};
    tmv.tm_sec = rt.tm_sec;   tmv.tm_min = rt.tm_min;   tmv.tm_hour = rt.tm_hour;
    tmv.tm_mday = rt.tm_mday; tmv.tm_mon = rt.tm_mon;   tmv.tm_year = rt.tm_year;
    time_t now = timegm(&tmv);
    time_t next_alarm;
    alarm_stat = find_next_alarm(now, &next_alarm, alarm_lst);
    if (alarm_stat >= 0)
    {
        struct tm tmv;
        struct rtc_wkalrm wk;
        gmtime_r(&next_alarm, &tmv);
        memset(&wk, 0, sizeof(wk));
        wk.enabled = 1;
        wk.pending = 0;
        wk.time.tm_sec = tmv.tm_sec;
        wk.time.tm_min = tmv.tm_min;
        wk.time.tm_hour = tmv.tm_hour;
        wk.time.tm_mday = tmv.tm_mday;
        wk.time.tm_mon  = tmv.tm_mon;
        wk.time.tm_year = tmv.tm_year;

        printf("alarm: %04d-%02d-%02d %02d:%02d:%02d UTC (enabled=%d)\n",
            wk.time.tm_year + 1900,
            wk.time.tm_mon + 1,
            wk.time.tm_mday,
            wk.time.tm_hour,
            wk.time.tm_min,
            wk.time.tm_sec,
            wk.enabled);

        char buf[32];
        strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmv);
        syslog(LOG_DEBUG,"alarm: %s UTC\n", buf);  
        ioctl(rtc_fd, RTC_WKALM_SET, &wk); //TODO error check
        ioctl(rtc_fd, RTC_AIE_ON, 0);
        syslog(LOG_DEBUG,"new alarm found and armed! alarm idx %d\n", alarm_stat);
        alarm_status_bits.RTC_ARMED_FLG = 1;
    }
    else
    {
        ioctl(rtc_fd, RTC_AIE_OFF, 0);   /* nothing pending: disarm */
        syslog(LOG_DEBUG,"no alarms are pending...\n");
    }
    syslog(LOG_DEBUG,"found alarm idx is the earlist %d\n", alarm_stat);

    return alarm_stat;
}



/**
 * The + 4 is because 1 Jan 1970 was a Thursday (wday 4).
 * Looping d from 0 to 7 covers today (if the time hasn’t passed) 
 * through the same weekday next week, so a weekly alarm whose only day is 
 * today but already passed still finds next week.
 * If day_mask is 0, nothing matches and it returns 0, so a bad entry is 
 * ignored instead of looping forever.
 */
static time_t next_recurring(const alarm_t *a, time_t now)
{
    time_t day0 = now - (now % 86400);          /* today's UTC midnight */
    for (int d = 0; d <= 7; d++)
    {
        time_t cand = day0 + (time_t)d * 86400 + a->time_of_day;
        int wday = (int)(((day0 / 86400) + d + 4) % 7);   /* 0 = Sunday */
        if (cand > now && (a->day_mask & (1 << wday)))
            return cand;
    }
    return 0;
}

/**
 * 
 */
int find_next_alarm(time_t now, time_t *new_alarm, alarm_t *alarm_lst)
{
    time_t best = 0;
    int best_idx = -1;
    for(int idx = 0; idx < MAX_ALARMS; idx++)
    {
        if(alarm_lst[idx].in_use_FLG == 1)
        {
            time_t cand = 0;
            switch (alarm_lst[idx].kind)
            {
                case ALARM_ONCE:
                    cand = alarm_lst[idx].at;
                break;
                case ALARM_DAILY:
                case ALARM_WEEKLY:
                    cand = next_recurring(&alarm_lst[idx], now);
                break;
                default:
                break;
            }
            if (cand <= now)
            {
                alarm_lst[idx].in_use_FLG = 0; //take out service
                continue; //the alarms is now or passed 
            }
            if ((best_idx == -1) || (cand < best))
            {
                best_idx = idx; //found an alarm in future
                best = cand;
            }
        }   
    }
    if (best_idx != -1)
    {
        *new_alarm = best; //value to set the RTC to
    }
    return best_idx; 
}

/**
 * 
 * 
 */
int QR_to_alarm_lst(alarm_t *alarm_lst, tiny_code_reader_results_t *qr_data)
{
    int alarm_idx = 0;
    int qr_stat = qr_code_rdy(qr_data); //read QR code if there is one
    if (qr_stat < 0)
    {
        return -1; //error
    }

    if (qr_stat == 0)
    {
        ++qr_data->empty_ticks;
        if (qr_data->empty_ticks >= 6) //cool down for not reading double QR codes
        {
            qr_data->RDY_FLG = 1;
        }
        return 0;
    }
    qr_data->empty_ticks = 0;

    if (qr_data->RDY_FLG == 1)
    {
        qr_data->RDY_FLG = 0;
        //printf("In QR code handler\n");
        qr_data->empty_ticks = 0;
        if (qr_stat != -1) //read QR code data
        {
            cJSON *json = cJSON_Parse(qr_data->content_bytes + 2);
            if (json == NULL) {
                const char *error_ptr = cJSON_GetErrorPtr();
                if (error_ptr != NULL) {
                    syslog(LOG_ERR, "Error: %s\n", error_ptr);
                }
                cJSON_Delete(json);
                return -1;
            }
            alarm_cmds_t current_cmd = 0;
            cJSON *version = cJSON_GetObjectItemCaseSensitive(json, "v"); //make sure data is v1
            if (cJSON_IsNumber(version) && (version->valueint == 1))
            {
                cJSON *cmd = cJSON_GetObjectItemCaseSensitive(json, "cmd"); //command
                if (cJSON_IsString(cmd) && (cmd->valuestring != NULL))
                {
                    current_cmd = alarm_cmd_lookup(cmd->valuestring);
                }
                //printf("current cmd val %d\n", current_cmd);
                switch(current_cmd)
                {
                    case CMD_ALARM:
                    {
                        alarm_idx = alarm_status_bits.num_alarms;//read idx 
                        //printf("Init idx val %d\n", alarm_idx);
                        alarm_idx++; //move to next spot
                        alarm_status_bits.num_alarms = alarm_idx; //save back
                        //printf("will write to alarm list idx %d\n", alarm_status_bits.num_alarms);
                        if (alarm_idx < MAX_ALARMS)
                        {
                            cJSON *name = cJSON_GetObjectItemCaseSensitive(json, "name");
                            cJSON *repeat = cJSON_GetObjectItemCaseSensitive(json, "repeat");

                            if (cJSON_IsString(repeat) && (repeat->valuestring != NULL)) //stored in JSON as string
                            {
                                alarm_lst[alarm_idx].kind = type_alarm_type_lookup(repeat->valuestring); //string to int value (enum)
                            }

                            if (cJSON_IsString(name) && (name->valuestring != NULL))
                            {
                                snprintf(alarm_lst[alarm_idx].name, sizeof(alarm_lst[alarm_idx].name), "%s", name->valuestring);
                            }   
                            switch(alarm_lst[alarm_idx].kind)
                            {
                                case ALARM_ONCE: {
                                    cJSON *at = cJSON_GetObjectItemCaseSensitive(json, "at");
                                    if (cJSON_IsNumber(at) == 1)
                                    {
                                        alarm_lst[alarm_idx].at = (time_t)at->valuedouble;
                                    }
                                    break;
                                }
                                case ALARM_DAILY: {
                                    printf("In daily case\n");
                                    alarm_lst[alarm_idx].day_mask = 0x7F; //all days set
                                    cJSON *tod = cJSON_GetObjectItemCaseSensitive(json, "time");
                                    if (cJSON_IsNumber(tod) == 1)
                                    {
                                        if (tod->valueint < 0 || tod->valueint > 86399)
                                        {
                                            cJSON_Delete(json);
                                            return -1; //out of range skipping
                                        }
                                        alarm_lst[alarm_idx].time_of_day = tod->valueint;
                                    }
                                    break;
                                }
                                case ALARM_WEEKLY: {
                                    cJSON *tod_wk = cJSON_GetObjectItemCaseSensitive(json, "time");
                                    if (cJSON_IsNumber(tod_wk) == 1)
                                    {
                                        if (tod_wk->valueint < 0 || tod_wk->valueint > 86399)
                                        {
                                            cJSON_Delete(json);
                                            return -1; //out of range skipping
                                        }
                                        alarm_lst[alarm_idx].time_of_day = tod_wk->valueint;
                                    }
                                    cJSON *days = cJSON_GetObjectItemCaseSensitive(json, "days");
                                    if (!cJSON_IsArray(days))
                                    {
                                        cJSON_Delete(json);
                                        return -1;
                                    }
                                    uint8_t mask = 0;
                                    cJSON *d;
                                    cJSON_ArrayForEach(d, days)
                                    {
                                        if (!cJSON_IsNumber(d))
                                        {
                                            continue;
                                        }
                                        int wday = d->valueint;
                                        if (wday < 0 || wday > 6)
                                        {
                                            continue;
                                        }
                                        mask |= (uint8_t)(1u << wday);  /* set that weekday's bit */
                                    }

                                    if (mask == 0)
                                    {
                                        cJSON_Delete(json);
                                        return -1;                      /* empty list: alarm could never fire */
                                    }
                                    alarm_lst[alarm_idx].day_mask = mask;
                                    break;
                                }
                                default: {
                                break;
                                }
                            } //switch case
                            alarm_lst[alarm_idx].id = alarm_status_bits.id_cnt + 1;//alarm_lst[alarm_idx - 1].id++;      
                            alarm_status_bits.id_cnt = alarm_lst[alarm_idx].id;   
                            alarm_lst[alarm_idx].in_use_FLG = 1;   //set in use
                        }
                        else
                        {
                            return 77; //alarm list full
                        }
                        break;
                    }
                    case CMD_ALARM_DEL:
                    {

                        break;
                    }
                    case CMD_SETTIME:
                    {

                        break;
                    }
                    default:
                    {
                        cJSON_Delete(json);
                        return -1;
                    }
                }
            }
            cJSON_Delete(json); 
        }
    }
    return 1;
}