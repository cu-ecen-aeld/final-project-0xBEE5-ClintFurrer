/*
 * gps6mv2.h
 *
 * Simple header file for GY-GPS6MV2 (u-blox NEO-6M) NMEA parser over Linux UART.
 *
 * Created on: November 28, 2026 
 * Author: Ruben Reyes Moreno
 */

#ifndef GPS6MV2_H
#define GPS6MV2_H

#include <stdint.h>
#include <stdbool.h>

/** GPS fix quality indicators (from NMEA GGA) */
enum gps_fix_quality {
    GPS_FIX_INVALID = 0,
    GPS_FIX_GPS = 1,
    GPS_FIX_DGPS = 2
};

/** Structure holding parsed GPS navigation data, taken from NMEA Sentences 
 * $GPGGA and $GPRMC */
struct gps_data {
    bool fix_valid;                   /** True if receiver has a valid satellite fix */
    enum gps_fix_quality fix_quality; /** Fix type (0 = invalid, 1 = GPS, 2 = DGPS) */
    uint8_t satellites_used;          /** Number of satellites used in solution */

    double latitude;                  /** Decimal degrees (+ = North, - = South) */
    double longitude;                 /** Decimal degrees (+ = East, - = West) */
    double altitude_m;                /** Altitude above mean sea level in meters */
    double speed_knots;               /** Ground speed in knots */
    double speed_kmh;                 /** Ground speed in km/h */
    double course_deg;                /** Course over ground in degrees */

    char utc_time[12];                /** UTC time string "hhmmss.ss" */
    char utc_date[8];                 /** UTC date string "ddmmyy" */
};

/** Function prototypes */
int gps6mv2_init(void);
int gps6mv2_deinit(void);
int gps6mv2_get_fd(void);
int gps6mv2_read_data(struct gps_data *out_data);

#endif /* GPS6MV2_H */
