/**
 * Developed by: Clint Furrer
 */
#ifndef ALARM_HANDLERS_H
#define ALARM_HANDLERS_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define ALARM_FILE "/etc/alarms.json"
#define MAX_ALARMS   16
#define DAYS_ALL     0x7F

typedef struct 
{
    int id_cnt;
    int num_alarms;
    int RTC_ARMED_FLG;

} alarm_status_t;

typedef enum {
    ALARM_ONCE,  //uses at only
    ALARM_DAILY, //uses time_of_day with day_mask 0x7F
    ALARM_WEEKLY, //uses time_of_day and day_mask
    ERROR
} alarm_kind_t;

typedef enum {
    CMD_ALARM,
    CMD_ALARM_DEL,
    CMD_SETTIME
} alarm_cmds_t;

typedef struct
{
    bool in_use_FLG;
    int id;
    alarm_kind_t kind;
    int time_of_day; //seconds since midnight
    uint8_t day_mask;
    time_t at;
    char name[17];
    int num_alarms_in_lst;
} alarm_t;

int arm_alarm(alarm_t *alarm_lst, int rtc_fd);
int find_next_alarm(time_t now, time_t *new_alarm, alarm_t *alarm_lst);
//int find_next_alarm(time_t now, time_t *new_alarm, alarm_t *alarm_lst);
int save_alarm_list(alarm_t *alarm_lst);
int json_alarms_to_alarm_lst(alarm_t *alarm_lst);

alarm_cmds_t alarm_cmd_lookup(char *data);
alarm_kind_t type_alarm_type_lookup(char *data);
//int QR_code_handler(struct pollfd *pfds, alarm_t *alarm_lst, tiny_code_reader_results_t *qr_data);


#endif /* ALARM_HANDLERS_H */