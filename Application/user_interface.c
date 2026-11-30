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
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <linux/rtc.h>
#include <sys/timerfd.h>
#include <cjson/cJSON.h>
#include <syslog.h>

#include "user_interface.h"
#include "QR_reader/qr_reader_app.h"
#include "Alarms/alarm_handlers.h"
#include "SHT_sensor/sht3x.h"
#include "gps/gps6mv2.h"

void gps_show(funct_data_t *data);
void temperature_show(funct_data_t *data);
void alarms_show(funct_data_t *data);
void about_show(funct_data_t *data);

int display_time_handler(struct pollfd *pfds, int lcd_fd);
int keyboard_handler(struct pollfd *pfds, struct input_event *ev);
int RTC_handler(struct pollfd *pfds, unsigned long *rtc_data);
int QR_code_handler(struct pollfd *pfds, alarm_t *alarm_lst, tiny_code_reader_results_t *qr_data, int rtc_fd);

static int test_bit(int bit, const unsigned long *arr)
{
    int arr_element;
    int bit_pos;
    int ret_val;
    
    arr_element = arr[bit / BITS_PER_LONG]; //find the array index
    bit_pos = bit % BITS_PER_LONG; //find bit index in array

    ret_val = (arr_element >> bit_pos) & 1; //shift to LSB position and mask

    return ret_val;
}

/* Returns 1 if the fd can report the keys a menu needs. */
static int is_menu_device(int fd)
{
    unsigned long bits[KEY_MAX / BITS_PER_LONG + 1];
    memset(bits, 0, sizeof(bits));

    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0)
        return 0;

    return test_bit(KEY_UP, bits) &&
           test_bit(KEY_DOWN, bits) &&
           test_bit(KEY_LEFT, bits) &&
           test_bit(KEY_ENTER, bits);
}

/* Fills fds[] with every matching device, returns the count. */
static int scan_devices(int *fds, int max)
{
    int count = 0;
    char path[64], name[256];

    for (int i = 0; i < MAX_EVENT && count < max; i++) 
    {
        snprintf(path, sizeof(path), "/dev/input/event%d", i); //make the string to open /dev/input/event...
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0)
        {
            continue;               /* gaps are fine, keep scanning */
        }
        if (is_menu_device(fd)) 
        {
            //found a good fd that supports needs
            name[0] = '\0';
            ioctl(fd, EVIOCGNAME(sizeof(name)), name); //query specific keys of input dev
            syslog(LOG_DEBUG, "Using %s (%s)\n", path, name);
            fds[count++] = fd;
        } 
        else 
        {
            close(fd); //device does not support needs...
        }
    }
    return count;
}



int main (void)
{
    int cmd_idx = 0;
    char lcd_buff[48];
    int lcd_len;
    struct gps_data   gps = {0};
    //int current_cmds = 0;
    tiny_code_reader_results_t qr_sensor;
    
    alarm_status_bits.id_cnt = 0;
    alarm_status_bits.num_alarms = 0;
    alarm_status_bits.RTC_ARMED_FLG = 0;


    cmd_member_t gps_dis;
    gps_dis.name = "SHOW GPS INFO";
    gps_dis.handler = gps_show;

    cmd_member_t temper_dis;
    temper_dis.name = "SHOW TEMP";
    temper_dis.handler = temperature_show;

    cmd_member_t alarm_dis;
    alarm_dis.name = "SHOW ALARMS";
    alarm_dis.handler = alarms_show;

    cmd_member_t about_dis;
    about_dis.name = "ABOUT INFO";
    about_dis.handler = about_show;


    cmd_member_t supported_cmds[MAX_NUM_CMDS] = {gps_dis, temper_dis, alarm_dis, about_dis};

    //current_cmds = sizeof(supported_cmds) / sizeof(supported_cmds[0]);
   

    static alarm_t alarms[MAX_ALARMS];   /* zero-initialized: all slots free */

    json_alarms_to_alarm_lst(alarms); //load from JSON file
    funct_data_t dataforfunction;
    dataforfunction.alarm_data = alarms;
    dataforfunction.gps_ptr = &gps;

    int lcd_fd = open("/dev/lcd", O_WRONLY);
    if (lcd_fd == -1)
    {
        syslog(LOG_ERR,"LCD not found %d\n", errno);
        return -1;
    }
    dataforfunction.lcd_fd = lcd_fd;
    int rtc_fd = open("/dev/rtc1", O_NONBLOCK | O_RDONLY);
    if (rtc_fd == -1)
    {
        close(lcd_fd);
        syslog(LOG_ERR,"RTC_1 was not found :( %d\n", errno);
        return -1;
    }
    dataforfunction.rtc_fd = rtc_fd;

    if (sht3x_init() < 0) 
    {
        syslog(LOG_ERR, "Failed to init SHT3x\n");
        return -1;
    }
    sht3x_set_measurement(SHT3X_MEASUREMENT_PERIODIC_1HZ);

    if (gps6mv2_init() < 0) 
    {
        syslog(LOG_ERR, "Failed to init GPS\n");
        sht3x_deinit();
    return -1;
    }

    //scan for input devices
    int fds[MAX_DEVS];
    int num_dev = scan_devices(fds, MAX_DEVS);
    if (num_dev == 0)
    {
        syslog(LOG_ERR, "num dev val is %d\n", num_dev);
        syslog(LOG_ERR,"keyboard was not found :( %d\n", errno);
        close(lcd_fd);
        close(rtc_fd);
        return -1;
    }

    int qr_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
    if (qr_fd == -1)
    {
        close(lcd_fd);
        close(rtc_fd);
        //TODO close fds
        return -1;
    }

    int timeD_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
    if (timeD_fd == -1)
    {
        close(lcd_fd);
        close(rtc_fd);
        //TODO close fds
        close(qr_fd);
        return -1;
    }

    struct itimerspec ts_qr = {
    .it_value = { .tv_sec = 0, .tv_nsec = 250000000 },    // Initial expiration: 
    .it_interval = { .tv_sec = 0, .tv_nsec = 250000000 }  // Repeat interval: 
    };

    struct itimerspec ts_timeD = {
    .it_value = { .tv_sec = 0, .tv_nsec = 500000000 },    // Initial expiration: 
    .it_interval = { .tv_sec = 0, .tv_nsec = 500000000 }  // Repeat interval: 
    };

    if (timerfd_settime(qr_fd, 0, &ts_qr, NULL) == -1) 
    {
        syslog(LOG_ERR, "QR timerfd_settime error %d\n", errno);
        close(qr_fd);
        return -1;
    }
    
    if (timerfd_settime(timeD_fd, 0, &ts_timeD, NULL) == -1) 
    {
        syslog(LOG_ERR, "QR timerfd_settime error %d\n", errno);
        close(timeD_fd);
        return -1;
    }

    qr_code_init(&qr_sensor);

    //setup the poll struct
    struct pollfd pfds[MAX_DEVS];

    if (num_dev < 2)
    {
        pfds[keyboard_dev].fd = fds[0];
        pfds[keyboard_dev].events = POLLIN;
    }

    pfds[rtc_dev].fd = rtc_fd;
    pfds[rtc_dev].events = POLLIN;

    pfds[qr_timer].fd = qr_fd;
    pfds[qr_timer].events = POLLIN;

    pfds[timeD_timer].fd = timeD_fd;
    pfds[timeD_timer].events = POLLIN;

    pfds[gps_dev].fd = gps6mv2_get_fd();
    pfds[gps_dev].events = POLLIN;

    //TODO move some where else
    //save list 
    int save_stat = save_alarm_list(alarms);
    if (save_stat < 0)
    {
        syslog(LOG_ERR, "save alarm failed %d\n", save_stat);
    }

    //alarm_stat is the index to armed alarm will be -1 if no alarms found to arm
    int alarm_stat = arm_alarm(alarms, rtc_fd); //arm alarm list
    alarm_status_bits.armed_alarm_idx = alarm_stat;
    printf("Starting main loop!\n");
    for (;;)
    {
        if (poll(pfds, num_devices, -1) < 0) //sleep until event
        {
            if (errno == EINTR)
            {
                continue; //back to top IRQ happent
            }
            syslog(LOG_ERR,"poll error! %d\n", errno);
            return -1;
        }
        struct input_event ev;
        unsigned long rtc_data;
        ssize_t ret_lcd;
        
        if (pfds[gps_dev].revents & POLLIN)
        {
            gps6mv2_read_data(&gps);
        }

        int timeDis_stat = display_time_handler(pfds, lcd_fd);
        if (timeDis_stat != 0)
        {

        }

        int QR_stat = QR_code_handler(pfds, alarms, &qr_sensor, rtc_fd);
        if (QR_stat != 0)
        {

        }
        else if (QR_stat == 77)
        {
            lcd_len = snprintf(lcd_buff, sizeof(lcd_buff) - 1, "\033[Lx0y0;\033[Lk%s", "alarm list full!");
            ret_lcd = write(lcd_fd, lcd_buff, lcd_len);  
        }
        
        int rtc_stat = RTC_handler(pfds, &rtc_data);
        if (rtc_stat == 0)
        {
            syslog(LOG_DEBUG,"RTC alarm fired!\n");
            alarm_stat = alarm_status_bits.armed_alarm_idx;
            syslog(LOG_DEBUG,"alarm stat %d\n", alarm_stat);
            if (alarm_stat >= 0)
            {
                syslog(LOG_DEBUG,"%s\n", alarms[alarm_stat].name);
                
                if (alarms[alarm_stat].kind == ALARM_ONCE)
                {
                    alarms[alarm_stat].in_use_FLG = 0; //disable alarm 
                    time_t local = alarms[alarm_stat].at - 7 * 3600;
                    struct tm t;
                    gmtime_r(&local, &t);
                    char line[48];
                    int len = snprintf(line, sizeof(line), "\033[Lx0y0;\033[Lk%.10s %02d:%02d", alarms[alarm_stat].name, t.tm_hour, t.tm_min);
                    write(lcd_fd, line, len);
                }
                else if (alarms[alarm_stat].kind == ALARM_DAILY || ALARM_WEEKLY)
                {
                    int local_tod = (alarms[alarm_stat].time_of_day - 7 * 3600 + 86400) % 86400;
                    int hh = local_tod / 3600;
                    int mm = (local_tod % 3600) / 60;
                    char line[48];
                    int len = snprintf(line, sizeof(line), "\033[Lx0y0;\033[Lk%.10s %02d:%02d", alarms[alarm_stat].name, hh, mm);
                    write(lcd_fd, line, len);
                }
            }
            //function also calls find next alarm
            alarm_stat = arm_alarm(alarms, rtc_fd); //arm any new alarms
            alarm_status_bits.armed_alarm_idx = alarm_stat;
            if (alarm_stat == -1)
            {
                alarm_status_bits.RTC_ARMED_FLG = 0;
            }
            int save_stat = save_alarm_list(alarms); //save new alarm states
            if (save_stat < 0)
            {
                syslog(LOG_DEBUG,"save alarm failed %d\n", save_stat);
            }
        }

        int key_stat = keyboard_handler(pfds, &ev);
        if (key_stat != 0)
        {
            continue; //skip no data
        }
        else
        {
            switch(ev.code)
            {
                case KEY_UP: {
                    cmd_idx = (cmd_idx + 4 - 1) % 4;
                    syslog(LOG_DEBUG,"UP key pressed\n");
                    syslog(LOG_DEBUG,"cmd_idx up:%d\n", cmd_idx);
                    lcd_len = snprintf(lcd_buff, sizeof(lcd_buff) - 1, "\033[Lx0y0;\033[Lk%s", supported_cmds[cmd_idx].name);
                    ret_lcd = write(lcd_fd, lcd_buff, lcd_len);                        
                    
                    break;
                }
                case KEY_DOWN: {
                    cmd_idx = (cmd_idx + 4 + 1) % 4;
                    syslog(LOG_DEBUG,"key down pressed\n");
                    syslog(LOG_DEBUG,"cmd_idx dwn:%d\n", cmd_idx);
                    lcd_len = snprintf(lcd_buff, sizeof(lcd_buff) - 1, "\033[Lx0y0;\033[Lk%s", supported_cmds[cmd_idx].name);
                    ret_lcd = write(lcd_fd, lcd_buff, lcd_len);
                    
                    if (ret_lcd == -1)
                    {

                    }
                    break;
                }
                case KEY_LEFT: {
                    syslog(LOG_DEBUG,"key left pressed\n");
                    break;
                }
                case KEY_ENTER: {
                    syslog(LOG_DEBUG,"enter pressed\n");
                    syslog(LOG_DEBUG,"enter cmd idx is %d\n", cmd_idx);
                    supported_cmds[cmd_idx].handler(&dataforfunction);
                    break;
                }
            }
        }
    }//for ever loop
}

/**
 * 
 */
int keyboard_handler(struct pollfd *pfds, struct input_event *ev)
{
    ssize_t ret;

    if (pfds[keyboard_dev].revents & (POLLERR | POLLHUP | POLLNVAL)) 
    {
        //Unplugged: stop polling this fd (negative fd is ignored)
        close(pfds[keyboard_dev].fd);
        pfds[keyboard_dev].fd = -1; //mark as invalid
        return 2;
        //continue;
    }
    if (!(pfds[keyboard_dev].revents & POLLIN)) //check id fd has data to report
    {
        return 1; //no data skip device
    }

    while(1) //loop until all data read or error
    {
        ret = read(pfds[keyboard_dev].fd, ev, sizeof(*ev)); //read all the data out into ev
        if (ret == -1)
        {
            if (errno == EAGAIN)
            {
                return 1; //empty data
            }
            if (errno == ENODEV) //dev unplugged
            {
                close(pfds[keyboard_dev].fd);
                pfds[0].fd = -1;
                return 2;
            }
            fprintf(stderr, "kbd error: revents=0x%x fd=%d\n", pfds[keyboard_dev].revents, pfds[keyboard_dev].fd);
            fprintf(stderr, "kbd read error: %s\n", strerror(errno));
            return 1;
        }
        if (ret != (ssize_t)sizeof(*ev))
        {
            return 1; //did not get full event
        }

        if (ev->type != EV_KEY || ev->value == 0)
        {
            continue; //skip if release or non-key event
        }
        else
        {   //real key presses 
            return 0; //got all the key event data returning data
        }
    }
}

/**
 * 
 */
int QR_code_handler(struct pollfd *pfds, alarm_t *alarm_lst, tiny_code_reader_results_t *qr_data, int rtc_fd)
{
    ssize_t ret;

    if (pfds[qr_timer].revents & (POLLERR | POLLHUP | POLLNVAL)) 
    {
        //Unplugged: stop polling this fd (negative fd is ignored)
        close(pfds[qr_timer].fd);
        pfds[qr_timer].fd = -1; //mark as invalid
        return 2;
    }
    if (!(pfds[qr_timer].revents & POLLIN)) //check id fd has data to report
    {
        return 3; //no data skip device
    }

    uint64_t timerData;
    ret = read(pfds[qr_timer].fd, &timerData, sizeof(timerData)); //read all the data out into rtc_data
    if (ret == -1)
    {
        if (errno != EAGAIN)
        {
            fprintf(stderr, "QR timer read error: %s\n", strerror(errno)); //TODO don't like this
        }
        return 4;
    }   

    if (ret == sizeof(timerData)) //read QR code and handle new alarm data
    {
        int stat = QR_to_alarm_lst(alarm_lst, qr_data);
        if (stat == 1)
        {
            save_alarm_list(alarm_lst);
            alarm_status_bits.armed_alarm_idx = arm_alarm(alarm_lst, rtc_fd);
        }
    }
    
    return 0;
}

/**
 *  Displays the current time on the lower row of the LCD
 */
int display_time_handler(struct pollfd *pfds, int lcd_fd)
{
    ssize_t ret;

    if (pfds[timeD_timer].revents & (POLLERR | POLLHUP | POLLNVAL)) 
    {
        //Unplugged: stop polling this fd (negative fd is ignored)
        close(pfds[timeD_timer].fd);
        pfds[timeD_timer].fd = -1; //mark as invalid
        return 2;
    }
    if (!(pfds[timeD_timer].revents & POLLIN)) //check id fd has data to report
    {
        return 3; //no data skip device
    }

    uint64_t timerData;
    ret = read(pfds[timeD_timer].fd, &timerData, sizeof(timerData)); //read all the data out into rtc_data
    if (ret == -1)
    {
        if (errno != EAGAIN)
        {
            syslog(LOG_ERR, "QR timer read error: %d\n", errno); 
        }
        return 4;
    }   

    if (ret == sizeof(timerData))
    {
        time_t now = time(NULL); 
        time_t local = now - 7 * 3600; //gives AZ time UTC-7 with no DST
        struct tm tmv;
        gmtime_r(&local, &tmv); /* gmtime_r on the shifted value gives MST fields */

        char line[48];
        int len = snprintf(line, sizeof(line), "\033[Lx0y1;\033[Lk%02d:%02d:%02d MST",
                        tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
        if (len > 0)
        {
            int ret_lcd = write(lcd_fd, line, len);
            if (ret_lcd == -1)
            {
                return -1;
            }
        }
    }

    return 0;
}

/**
 * 
 */
int RTC_handler(struct pollfd *pfds, unsigned long *rtc_data)
{
    ssize_t ret;

    if (pfds[rtc_dev].revents & (POLLERR | POLLHUP | POLLNVAL)) 
    {
        //Unplugged: stop polling this fd (negative fd is ignored)
        close(pfds[rtc_dev].fd);
        pfds[rtc_dev].fd = -1; //mark as invalid
        return 2;
        //continue;
    }
    if (!(pfds[rtc_dev].revents & POLLIN)) //check id fd has data to report
    {
        return 3; //no data skip device
    }

    ret = read(pfds[rtc_dev].fd, rtc_data, sizeof(*rtc_data)); //read all the data out into rtc_data
    if (ret == -1)
    {
        if (errno != EAGAIN)
        {
            syslog(LOG_ERR, "rtc read error: %d\n", errno);
        }
        return 4;
    }
    if (ret != (ssize_t)sizeof(*rtc_data))
    {
        return 5; //did not get full event
    }
    return (*rtc_data & RTC_AF) ? 0 : 1; //RTC_AF (0x20) Alarm_flag masked with data
}

/**
 * 
 */
void gps_show(funct_data_t *data)
{
    char line[48];
    syslog(LOG_DEBUG,"gps menu\n");
    if (data->gps_ptr->fix_valid) 
    {
        syslog(LOG_DEBUG,"GPS: Lat=%.6f, Lon=%.6f, Alt=%.1fm, Sats=%u, UTC=%s\n\n",
                data->gps_ptr->latitude, data->gps_ptr->longitude, data->gps_ptr->altitude_m,
                data->gps_ptr->satellites_used, data->gps_ptr->utc_time);

        int len = snprintf(line, sizeof(line), "\033[Lx0y0;\033[LkGPS:L%.3f, Lon%.3f", data->gps_ptr->latitude, data->gps_ptr->longitude);
        write(data->lcd_fd, line, len);
    } 
    else 
    {
        syslog(LOG_DEBUG,"GPS: No fix yet (Sats=%u, UTC=%s)\n\n",
                data->gps_ptr->satellites_used, data->gps_ptr->utc_time[0] ? data->gps_ptr->utc_time : "--");

        int len = snprintf(line, sizeof(line), "\033[Lx0y0;\033[LkSats=%u", data->gps_ptr->satellites_used);
        write(data->lcd_fd, line, len);
    }

}

/**
 * Display temp and humidity to LCD
 */
void temperature_show(funct_data_t *data)
{
    struct sht3x_data env = {0};
    char line[48];
    syslog(LOG_DEBUG,"temperature menu\n");

    if (sht3x_read_data(&env) == 0) 
    {
        syslog(LOG_DEBUG,"Temp: %.2f C | Humidity: %.2f %%RH\n",
                env.temp1_input / 1000.0,
                env.humidity1_input / 1000.0);
    }

    int len = snprintf(line, sizeof(line), "\033[Lx0y0;\033[Lk%.2fC %.2f%%RH", env.temp1_input / 1000.0, env.humidity1_input / 1000.0);
    write(data->lcd_fd, line, len);

}

/**
 * Display one alarm to lcd
 */
void alarms_show(funct_data_t *data)
{
    char line[48];
    int FLG = 0;
    syslog(LOG_DEBUG, "show alarms\n");

    for(int idx = 0; idx < MAX_ALARMS; idx++)
    {
        if (data->alarm_data[idx].in_use_FLG != 1)
        {
            FLG = 1;
            continue;
        }
        syslog(LOG_DEBUG, "Name %s\n", data->alarm_data[idx].name);
        syslog(LOG_DEBUG, "ID %d\n", data->alarm_data[idx].id);
        int len = snprintf(line, sizeof(line), "\033[Lx0y0;\033[Lk%s",data->alarm_data[idx].name);
        write(data->lcd_fd, line, len);
        FLG = 0;
    }
    if (FLG == 1)
    {
        int len = snprintf(line, sizeof(line), "\033[Lx0y0;\033[Lk%s", "No Alarms set");
        write(data->lcd_fd, line, len);
    }
}

/**
 * 
 */
void about_show(funct_data_t *data)
{
    char line[48];
    int len = snprintf(line, sizeof(line), "\033[Lx0y0;\033[Lk%s", "Dev By Clint & Ruben!");
    write(data->lcd_fd, line, len);
}