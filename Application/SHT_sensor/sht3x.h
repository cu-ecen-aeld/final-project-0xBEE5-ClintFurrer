/*
 * sht3x.h
 *
 * Header file for SHT3x sensor interface.
 * 
 * Created on: November 25, 2026
 * Author: Ruben Reyes Moreno
 */

#ifndef SHT3X_H
#define SHT3X_H

/*Libraries and header files*/
#include <stdint.h>
#include <stdbool.h>

#define NAME_MAX_LEN 32

/** Repeatability settings for SHT3x sensor measurements */
enum sht3x_repeatability {
    SHT3X_REPEATABILITY_LOW,
    SHT3X_REPEATABILITY_MEDIUM,
    SHT3X_REPEATABILITY_HIGH
};

/**
 * @brief Measurement settings for SHT3x sensor.
 * @note The measurement mode determines how frequently the sensor takes readings.
 * @note Single-shot mode takes a measurement only when requested.
 *       Periodic modes take measurements at the specified frequency. The alarm
 *       mode only works in periodic mode.
 */
enum sht3x_measurement {
    SHT3X_MEASUREMENT_SINGLE_SHOT = 0,
    SHT3X_MEASUREMENT_PERIODIC_10HZ = 100,
    SHT3X_MEASUREMENT_PERIODIC_4HZ = 250,
    SHT3X_MEASUREMENT_PERIODIC_2HZ = 500,
    SHT3X_MEASUREMENT_PERIODIC_1HZ = 1000,
    SHT3X_MEASUREMENT_PERIODIC_05HZ = 2000
};  

/*Structures and type definitions*/
struct sht3x_data {
    bool heater_enable;   /** Heater enable status */
    bool humidity1_alarm; /** Humidity alarm status */
    int32_t humidity1_input; /** Humidity input value */
    int32_t humidity1_max;   /** Maximum humidity input value */
    int32_t humidity1_min;   /** Minimum humidity input value */
    char name[NAME_MAX_LEN]; /** Sensor name */

    enum sht3x_repeatability repeatability; /** Repeatability setting for the sensor */
    bool temp1_alarm; /** Temperature alarm status */

    int32_t temp1_input; /** Temperature input value */
    int32_t temp1_max;   /** Maximum temperature input value */
    int32_t temp1_min;   /** Minimum temperature input value */
    enum sht3x_measurement update_interval; /** Update interval for sensor readings */
};

/** ------Function prototypes and definitions for SHT3x sensor interface-------*/
int sht3x_init(void);                      /** Initializes the SHT3x sensor */
int sht3x_deinit(void);                    /** Deinitializes the SHT3x sensor */

/* ---Sensor Data Reading Functions --- */
int sht3x_read_data(struct sht3x_data *data); /** Reads all sensor data */

/* ---Sensor Control Functions --- */
int sht3x_heater_control(bool enable);  /** Enables or disables the SHT3x sensor heater */
int sht3x_set_repeatability(enum sht3x_repeatability repeatability); /** Sets the 
                                                                    repeatability for SHT3x sensor measurements */
int sht3x_set_measurement(enum sht3x_measurement measurement); /** Sets the measurement mode for SHT3x sensor */
int sht3x_set_min_temperature(float temperature); /** Sets the minimum temperature threshold for SHT3x sensor */
int sht3x_set_max_temperature(float temperature); /** Sets the maximum temperature threshold for SHT3x sensor */
int sht3x_set_min_humidity(float humidity);       /** Sets the minimum humidity threshold for SHT3x sensor */
int sht3x_set_max_humidity(float humidity);       /** Sets the maximum humidity threshold for SHT3x sensor */

#endif /* SHT3X_H */