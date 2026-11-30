

#ifndef USER_INTERFACE_H
#define USER_INTERFACE_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "Alarms/alarm_handlers.h"
#include "gps/gps6mv2.h"

extern alarm_status_t alarm_status_bits;

#define MAX_NUM_CMDS 8

#define MAX_DEVS   8
#define MAX_EVENT  32
#define BITS_PER_LONG (sizeof(unsigned long) * 8)

enum
{
    keyboard_dev,
    rtc_dev,
    qr_timer,
    timeD_timer,
    gps_dev,
    num_devices
};



typedef struct 
{
    int lcd_fd;
    int rtc_fd;
    
    alarm_t *alarm_data;
    struct gps_data *gps_ptr;
} funct_data_t;

typedef void (*cmd_handler_t) (funct_data_t *data);
typedef struct
{
    const char *name;
    cmd_handler_t handler;
} cmd_member_t;

#endif /* USER_INTERFACE_H */