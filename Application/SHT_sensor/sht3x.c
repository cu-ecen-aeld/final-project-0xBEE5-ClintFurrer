/*
 * sht3x.c
 *
 * Source file for SHT3x sensor interface.
 * 
 * Created on: November 25, 2026
 * Author: Ruben Reyes Moreno
 */

 /*Libraries and header files*/
#include "sht3x.h"
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>

/*base paths and file names for SHT3x sensor sysfs interface*/
#define BASE_PATH "/sys/class/hwmon/hwmon0/"

/*Defines*/
#define ERR (-1)
#define MAX_PATH_LEN 256
#define DATA_BUF_SIZE 32

/** File descriptors for SHT3x sensor sysfs interface */
enum file_index {
    SHT3X_FD_HEATER_ENABLE = 0,
    SHT3X_FD_HUMIDITY1_ALARM,
    SHT3X_FD_HUMIDITY1_INPUT,
    SHT3X_FD_HUMIDITY1_MAX,
    SHT3X_FD_HUMIDITY1_MIN,
    SHT3X_FD_NAME,
    SHT3X_FD_REPEATABILITY,
    SHT3X_FD_TEMP1_ALARM,
    SHT3X_FD_TEMP1_INPUT,
    SHT3X_FD_TEMP1_MAX,
    SHT3X_FD_TEMP1_MIN,
    SHT3X_FD_UPDATE_INTERVAL,
    SHT3X_FD_COUNT /* Total number of file descriptors (12) */
};

/** File names corresponding to the SHT3x sensor sysfs interface file descriptors */
static const char * const sht3x_file_names[SHT3X_FD_COUNT] = {
    [SHT3X_FD_HEATER_ENABLE]   = "heater_enable",
    [SHT3X_FD_HUMIDITY1_ALARM] = "humidity1_alarm",
    [SHT3X_FD_HUMIDITY1_INPUT] = "humidity1_input",
    [SHT3X_FD_HUMIDITY1_MAX]   = "humidity1_max",
    [SHT3X_FD_HUMIDITY1_MIN]   = "humidity1_min",
    [SHT3X_FD_NAME]            = "name",
    [SHT3X_FD_REPEATABILITY]   = "repeatability",
    [SHT3X_FD_TEMP1_ALARM]     = "temp1_alarm",
    [SHT3X_FD_TEMP1_INPUT]     = "temp1_input",
    [SHT3X_FD_TEMP1_MAX]       = "temp1_max",
    [SHT3X_FD_TEMP1_MIN]       = "temp1_min",
    [SHT3X_FD_UPDATE_INTERVAL] = "update_interval"
};

/*Global structure to store SHT3x sensor data*/
static struct sht3x_data data = {0};
static bool sht3x_initialized = false;

/**
 * @brief Initializes the SHT3x sensor. This function reads the sensor name from the sysfs 
 *        interface and prints it.
 * @param void
 * @return 0 on success, negative value on error
 */
int sht3x_init(void){
    int name_fd;
    ssize_t nr;
    char name_path[MAX_PATH_LEN];

    if(sht3x_initialized){
        printf("SHT3x sensor already initialized\n");
        return 0;
    }

    /*zero the global data structure*/
    memset(&data, 0, sizeof(data));
    
    /* Try to open the sensor name file to read the sensor name */
    snprintf(name_path, sizeof(name_path), "%s%s", BASE_PATH, sht3x_file_names[SHT3X_FD_NAME]);
    if ((name_fd = open(name_path, O_RDONLY)) < 0)
    {
        perror("Error opening SHT3x sensor sysfs interface");
        return ERR;
    }

    /* Read the sensor name from the file */
    nr = read(name_fd, data.name, NAME_MAX_LEN-1);
    if (nr < 0)
    {
        perror("Error reading SHT3x sensor name");
        close(name_fd);
        return ERR;
    }

    /* Find the index of the newline character in the sensor name */
    /* Remove the trailing newline character if present */
    /* Read up to NAME_MAX_LEN-1 characters to leave space for null terminator */
    size_t newline_index = strcspn(data.name, "\n");
    data.name[newline_index] = '\0';

    printf("%s sensor initialized successfully\n", data.name);

    /* Close the sensor name file */
    if(close(name_fd) < 0)
    {
        perror("Error closing SHT3x sensor name file");
        return ERR;
    }   

    sht3x_initialized = true;
    return 0; /** Returns 0 on successful initialization */
}    

/**
 * @brief Deinitializes the SHT3x sensor. Frees the allocated memory for sensor data.
 * @param void
 * @return 0 on success, negative value on error
 */
int sht3x_deinit(void){
    /**If sht3x sensor is initialized, clear the data and mark it as uninitialized */
    if (sht3x_initialized){
        memset(&data, 0, sizeof(data));
        sht3x_initialized = false;
        printf("SHT3x sensor deinitialized successfully\n");
    }
    else{
        fprintf(stderr, "SHT3x sensor was not initialized\n");
        return ERR; /** Returns ERR if the sensor was not initialized */
    }
    return 0;
} 

/**
 * @brief Reads an ASCII integer from the sysfs interface of the SHT3x sensor.
 * @param fd File descriptor of the sysfs interface file.
 * @param value Pointer to the integer where the read value will be stored.
 * @return 0 on success, negative value on error
 */
static int read_helper(enum file_index idx, int32_t *value){
    char path[MAX_PATH_LEN];
    char buf[DATA_BUF_SIZE]; /** Buffer to store the read ASCII integer */

    /*input validation*/
    if (!value) {
        fprintf(stderr, "Invalid value pointer\n");
        return ERR;
    }

    /* Construct the full path to the sysfs interface file */
    snprintf(path, sizeof(path), "%s%s", BASE_PATH, sht3x_file_names[idx]);
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        perror("Error opening SHT3x sensor sysfs interface");
        return ERR;
    }

    ssize_t bytes_read = read(fd, buf, sizeof(buf) - 1);
    if (bytes_read <= 0) {
        perror("Error reading SHT3x sensor sysfs interface");
        close(fd);
        return ERR;
    }
    buf[bytes_read] = '\0';

    *value = atoi(buf);
    close(fd);
    return 0; /** Returns 0 on successful read */
}

/**
 * @brief Reads all sensor data from the SHT3x sensor.
 * @param data Pointer to the structure where sensor data will be stored.
 * @return 0 on success, negative value on error
 */
int sht3x_read_data(struct sht3x_data *out_data){
    int32_t tempVar; /** Temporary variable to store read values */

    /*Input validation: Check that the sensor is initialized */
    if (!sht3x_initialized) {
        fprintf(stderr, "SHT3x sensor was not initialized\n");
        return ERR;
    }
    if (!out_data) {
        fprintf(stderr, "Invalid output data pointer\n");
        return ERR;
    }

    /** Read each sensor interface file and populate the corresponding field in the data structure */
    if(read_helper(SHT3X_FD_HEATER_ENABLE, &tempVar) < 0){
        return ERR;
    }
    /*Ensure only valid heater enable values are accepted */
    switch (tempVar) {
        case 0:
            data.heater_enable = false;
            break;
        case 1:
            data.heater_enable = true;
            break;
        default:
            fprintf(stderr, "Invalid heater enable value\n");
            return ERR;
    }

    if(read_helper(SHT3X_FD_HUMIDITY1_ALARM, &tempVar) < 0){
        return ERR;
    }
    /*Ensure only valid humidity1 alarm values are accepted */
    switch (tempVar) {
        case 0:
            data.humidity1_alarm = false;
            break;
        case 1:
            data.humidity1_alarm = true;
            break;
        default:
            fprintf(stderr, "Invalid humidity1 alarm value\n");
            return ERR;
    }

    /** Read the humidity1 input value */
    if(read_helper(SHT3X_FD_HUMIDITY1_INPUT, &data.humidity1_input) < 0){
        return ERR;
    }
    /** Read the humidity1 max value */
    if(read_helper(SHT3X_FD_HUMIDITY1_MAX, &data.humidity1_max) < 0){
        return ERR;
    }

    /** Read the humidity1 min value */
    if(read_helper(SHT3X_FD_HUMIDITY1_MIN, &data.humidity1_min) < 0){
        return ERR;
    }

    if(read_helper(SHT3X_FD_REPEATABILITY, &tempVar) < 0){
        return ERR;
    }
    /*Ensure only valid repeatability values are accepted */
    switch (tempVar) {
        case SHT3X_REPEATABILITY_LOW:
        case SHT3X_REPEATABILITY_MEDIUM:
        case SHT3X_REPEATABILITY_HIGH:
            data.repeatability = tempVar;
            break;
        default:
            fprintf(stderr, "Invalid repeatability value\n");
            return ERR;
    }

    if(read_helper(SHT3X_FD_TEMP1_ALARM, &tempVar) < 0){
        return ERR;
    }
    /*Ensure only valid temp1 alarm values are accepted */
    switch (tempVar) {
        case 0:
            data.temp1_alarm = false;
            break;
        case 1:
            data.temp1_alarm = true;
            break;
        default:
            fprintf(stderr, "Invalid temp1 alarm value\n");
            return ERR;
    }

    /** Read the temp1 input value */
    if(read_helper(SHT3X_FD_TEMP1_INPUT, &data.temp1_input) < 0){
        return ERR;
    }

    /** Read the temp1 max value */
    if(read_helper(SHT3X_FD_TEMP1_MAX, &data.temp1_max) < 0){
        return ERR;
    }

    /** Read the temp1 min value */
    if(read_helper(SHT3X_FD_TEMP1_MIN, &data.temp1_min) < 0){
        return ERR;
    }

    if(read_helper(SHT3X_FD_UPDATE_INTERVAL, &tempVar) < 0){
        return ERR;
    }
    /*Ensure only valid update interval values are accepted */
    switch (tempVar) {
        case SHT3X_MEASUREMENT_SINGLE_SHOT:
        case SHT3X_MEASUREMENT_PERIODIC_10HZ:
        case SHT3X_MEASUREMENT_PERIODIC_4HZ:
        case SHT3X_MEASUREMENT_PERIODIC_2HZ:
        case SHT3X_MEASUREMENT_PERIODIC_1HZ:
        case SHT3X_MEASUREMENT_PERIODIC_05HZ:
            data.update_interval = tempVar;
            break;
        default:
            fprintf(stderr, "Invalid update interval value\n");
            return ERR;
    }
    
    *out_data = data;
    return 0; /** Success */
} /** Reads all sensor data */

/* -------------------------Sensor Control Functions---------------------------*/

/**
 * @brief Writes an ASCII integer to the sysfs interface of the SHT3x sensor.
 * @param fd File descriptor of the sysfs interface file.
 * @param integer value to be written to the sysfs interface.
 * @return 0 on success, negative value on error
 */
static int write_helper(enum file_index idx, int32_t value){
    char path[MAX_PATH_LEN];
    char buf[DATA_BUF_SIZE]; /** Buffer to store the ASCII integer */

    /* Check if the sensor has been initialized */
    if(!sht3x_initialized) {
        fprintf(stderr, "SHT3x sensor not initialized\n");
        return ERR;
    }
    
    /* Construct the full path to the sysfs interface file */
    snprintf(path, sizeof(path), "%s%s", BASE_PATH, sht3x_file_names[idx]);
    int fd = open(path, O_WRONLY);
    if (fd < 0) {
        perror("Error opening SHT3x sensor sysfs interface");
        return ERR;
    }

    snprintf(buf, sizeof(buf), "%d", value);
    ssize_t bytes_written = write(fd, buf, strlen(buf));
    if (bytes_written <= 0) {
        perror("Error writing SHT3x sensor sysfs interface");
        close(fd);
        return ERR;
    }

    /** Close the sensor interface file descriptor */
    if(close(fd) < 0) {
        perror("Error closing SHT3x sensor sysfs interface");
        return ERR;
    }
    return 0; /** Returns 0 on successful write */
}

/**
 * @brief Controls the heater of the SHT3x sensor, enabling or disabling it based on the input parameter.
 * @param enable Boolean value indicating whether to enable (true) or disable (false) the heater.
 * @return 0 on success, ERR on failure.
 */ 
int sht3x_heater_control(bool enable){
    return write_helper(SHT3X_FD_HEATER_ENABLE, enable);
}

/**
 * @brief Sets the repeatability for SHT3x sensor measurements.
 * @param repeatability The desired repeatability setting.
 * @return 0 on success, ERR on failure.
 */
int sht3x_set_repeatability(enum sht3x_repeatability repeatability){
    return write_helper(SHT3X_FD_REPEATABILITY, repeatability);
} 

/**
 * @brief Sets the measurement mode for SHT3x sensor.
 * @param measurement The desired measurement mode.
 * @return 0 on success, ERR on failure.
 */
int sht3x_set_measurement(enum sht3x_measurement measurement){
    return write_helper(SHT3X_FD_UPDATE_INTERVAL, measurement);
}

/**
 * @brief Sets the minimum temperature threshold for SHT3x sensor.
 * @param temperature The desired minimum temperature.
 * @return 0 on success, ERR on failure.
 */
int sht3x_set_min_temperature(float temperature){
    return write_helper(SHT3X_FD_TEMP1_MIN, (int32_t)(temperature * 1000));
}

/**
 * @brief Sets the maximum temperature threshold for SHT3x sensor.
 * @param temperature The desired maximum temperature.
 * @return 0 on success, ERR on failure.
 */
int sht3x_set_max_temperature(float temperature){
    return write_helper(SHT3X_FD_TEMP1_MAX, (int32_t)(temperature * 1000));
} /** Sets the maximum temperature threshold for SHT3x sensor */

/**
 * @brief Sets the minimum humidity threshold for SHT3x sensor.
 * @param humidity The desired minimum humidity.
 * @return 0 on success, ERR on failure.
 */
int sht3x_set_min_humidity(float humidity){
    return write_helper(SHT3X_FD_HUMIDITY1_MIN, (int32_t)(humidity * 1000));
}       /** Sets the minimum humidity threshold for SHT3x sensor */

/**
 * @brief Sets the maximum humidity threshold for SHT3x sensor.
 * @param humidity The desired maximum humidity.
 * @return 0 on success, ERR on failure.
 */
int sht3x_set_max_humidity(float humidity){
    return write_helper(SHT3X_FD_HUMIDITY1_MAX, (int32_t)(humidity * 1000));
}       /** Sets the maximum humidity threshold for SHT3x sensor */

