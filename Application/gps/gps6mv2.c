/*
 * gps6mv2.c
 *
 * Simple source file for GY-GPS6MV2 (u-blox NEO-6M) NMEA reading over Linux UART.
 *
 * Created on: November 28, 2026
 * Author: Ruben Reyes Moreno
 */

#include "gps6mv2.h"
#include <termios.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ERR (-1)
#define NMEA_MAX_LEN 128
#define NMEA_MAX_FIELDS 20
#define KNOTS_TO_KMH 1.852
#define CHECKSUM_LEN 3
#define BASE_16 16
#define MIN_GPRMC_FIELDS 10
#define MIN_GPGGA_FIELDS 10

/** File descriptor and state for GPS device */
static int gps_fd = -1;
static bool gps_initialized = false;
static struct gps_data current_data = {0};
static char line_buf[NMEA_MAX_LEN] = {0};
static size_t line_pos = 0;

/*base paths and device names for GPS UART interface*/
#define BASE_PATH "/dev/ttyS4"

/**
 * @brief Initializes the GPS device over the default UART.
 * @return 0 on success, ERR on failure.
 */
int gps6mv2_init(void){

    /*use rc for return codes from termios functions*/
    int rc = 0;

    /*check if the initialization has already been done*/
    if (gps_initialized) {
        return 0;
    }

    /* Open the GPS UART device, the flags do the following:
     * O_RDWR       : Open for reading and writing
     * O_NOCTTY    : Do not make this device the controlling terminal
     * O_NONBLOCK  : Open in non-blocking mode
     * O_CLOEXEC   : Close the file descriptor on exec()
     */
    int fd = open(BASE_PATH, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        perror("Failed to open GPS UART device");
        return ERR;
    }

    /* Configure the UART settings for the GPS device, the termios structure will 
    be used to set baud rate, character size, parity, and other options */
    struct termios tty;
    /*Clear the allocated termios structure*/
    memset(&tty, 0, sizeof(tty));

    /* Get the current UART attributes */
    if(tcgetattr(fd, &tty) != 0) {
        fprintf(stderr, "Failed to get UART attributes\n");
        close(fd);
        return ERR;
    }

    /*Set the UART attributes for 9600 baud, 8N1, no flow control*/
    rc = cfsetospeed(&tty, B9600);
    if(rc == ERR){
        fprintf(stderr, "Failed to set output baud rate\n");
        close(fd);
        return ERR;
    }

    rc = cfsetispeed(&tty, B9600);
    if(rc == ERR){
        fprintf(stderr, "Failed to set input baud rate\n");
        close(fd);
        return ERR;
    }

    /*Use helper function to set the terminal to raw mode*/
    cfmakeraw(&tty);

    /*Now apply the desired settings to the UART, 8bits no parity, no flow control */
    /*no parity, 1 stop bit, 8 data bits, no flow control*/
    tty.c_cflag &= ~(PARENB | CSTOPB | CSIZE | CRTSCTS);
    
    /* Set 8 data bits, enable receiver, and ignore modem control lines */
    tty.c_cflag |= CS8 | CREAD | CLOCAL;     /* 8 bits */
   
    /* Specify no timeout and minimum number of characters for non-canonical read */
    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;

    /* Apply the settings */
    rc = tcsetattr(fd, TCSANOW, &tty);
    if(rc == ERR){
        fprintf(stderr, "Failed to set UART attributes\n");
        close(fd);
        return ERR;
    }

    /*Flush any data received but not read*/
    tcflush(fd, TCIOFLUSH);

    /* Clear current GPS data and line buffer */
    memset(&current_data, 0, sizeof(current_data));
    memset(line_buf, 0, sizeof(line_buf));
    line_pos = 0;
    gps_fd = fd;
    gps_initialized = true;

    /* Return success */
    return 0;
}

/**
 * @brief Deinitializes the GPS device over the default UART.
 * @return 0 on success, ERR on failure.
 */
int gps6mv2_deinit(void){

    /*use rc for return codes from termios functions*/
    int rc = 0;

    /*check if the driver has already been initialized*/
    if (!gps_initialized) {
        fprintf(stderr, "GPS driver not initialized\n");
        return ERR;
    }

    /* Close the GPS UART device if it is open */
    if (gps_fd >= 0) {
        rc = close(gps_fd);
        if(rc == ERR){
            fprintf(stderr, "Failed to close GPS UART device\n");
        }
        gps_fd = -1;
    }
    gps_initialized = false;

    /*Clear the line buffer and current GPS data*/
    memset(&current_data, 0, sizeof(current_data));
    memset(line_buf, 0, sizeof(line_buf));
    line_pos = 0;

    /* Return success */
    return 0;
}

/**
 * @brief Returns the file descriptor of the GPS UART device.
 * @return File descriptor if initialized, ERR otherwise.
 */
int gps6mv2_get_fd(void)
{
    return gps_initialized ? gps_fd : ERR;
}

/**
 * @brief Verifies the NMEA *XX XOR checksum of a complete sentence.
 */
static bool verify_nmea_checksum(const char *sentence) {

    /* Input validation and check for starting '$' */
    if (!sentence || sentence[0] != '$') {
        return false;
    }

    /** Find the asterisk indicating start of checksum 
     * The strchr returns a ptr to the first occurrence of '*' in the sentence.
     * Once found strlen calculates the length of the remaining string including 
     * the checksum. Should be at least 3 characters long (e.g., "*hh").
    */
    const char *asterisk = strchr(sentence, '*');
    if (!asterisk || strlen(asterisk) < CHECKSUM_LEN) {
        return false;
    }

    /* Calculate the bitwise XOR between every byte between '$' and '*' */
    uint8_t calc_csum = 0;
    for (const char *p = sentence + 1; p < asterisk; p++) {
        calc_csum ^= (uint8_t)(*p);
    }

    /*Extract the checksum from the sentence and compare with calculated checksum 
    strtol is used to convert the checksum string to an integer value.
    */
    uint8_t msg_csum = (uint8_t)strtol(asterisk + 1, NULL, BASE_16);
    return (calc_csum == msg_csum);
}

/**
 * @brief Splits a NMEA sentence into individual fields.
 * @param str Mutable NMEA string (truncated at '*' before calling).
 * @param fields Array to store pointers to the fields.
 * @return Number of fields extracted.
 */
static size_t split_nmea_fields(char *str, char *fields[]) {
    
    /* Split the input string into fields using ',' as the delimiter */
    size_t count = 0;
    char *curr = str;

    /* Iterate through the string, splitting at each ',' and storing pointers
    to each field */
    while (curr && count < NMEA_MAX_FIELDS) {
        fields[count++] = curr;
        /* Find the next comma in the string and set curr to it as a substring start */
        curr = strpbrk(curr, ",");
        if (curr) {
            *curr = '\0';
            curr++;
        }
    }
    return count;
}

/**
 * @brief Converts NMEA ddmm.mmmm latitude (or dddmm.mmmm longitude) + N/S/E/W 
 * hemisphere to signed decimal degrees.
 */
static double nmea_to_decimal_degrees(const char *raw_coord, const char *hemi) {

    /*input validation */
    if (!raw_coord || !hemi || raw_coord[0] == '\0' || hemi[0] == '\0') {
        return 0.0;
    }

    /**Decimal minutes work by representing geographic coordinates as degrees and minutes.
     * Using whole degrees, paired with minutes expressed as a decimal number 
     * instead of splitting them further into seconds. 
     * example, 4807.038
     * val / 100 gives the degrees, and the remainder gives the minutes.
     * 4807.038 / 100 = 48.07038, degrees = 48, minutes = 7.038
     * Decimal minutes: 48° 07.038′  represents 48 degrees and 7.038 minutes.
     * minutes = val - (degrees * 100) = 4807.038 - (48 * 100) = 7.038
     * decimal degrees = degrees + (minutes / 60) = 48 + (7.038 / 60) = 48.1173
     */
    double val = strtod(raw_coord, NULL);
    int degrees = (int)(val / 100.0);
    double minutes = val - (degrees * 100.0);
    double dec = (double)degrees + (minutes / 60.0);

    if (hemi[0] == 'S' || hemi[0] == 'W') {
        dec = -dec;
    }
    return dec;
}

/**
 * @brief Parses a $GPRMC sentence into current_data.
 * @note Navigation & Tracking useful for determining current position and movement
 * (Where are you going, and how fast?)
 * Format: $GPRMC,hhmmss.ss,A,llll.ll,a,yyyyy.yy,a,x.x,x.x,ddmmyy,x.x,a*hh
 * ex: $GPRMC,164813.00,A,3152.79772,N,11057.58752,W,0.589,,291126,,,D*63
 * Time: 164813.00 (hhmmss.ss),
 * Status: A = Active/Valid, V = Void
 * Latitude: 3152.79772,N
 * Longitude: 11057.58752,W
 * Speed over ground: 0.589 knots
 * Date: 291126 (ddmmyy)
 * D preceding *63 is the mode indicator (D = Differential GPS)
 */
static void parse_gprmc(char *fields[], size_t count) {

    /* Input validation */
    if(!fields){
        fprintf(stderr, "Error: fields array is NULL\n");
        return;
    }

    /* Check if there are enough fields to parse , 10 is the minimum required for GPRMC */
    if(count < MIN_GPRMC_FIELDS){
        fprintf(stderr, "Error: insufficient fields\n");
        return;
    }

    /* Field 1: UTC Time */
    if (fields[1][0] != '\0') {
        strncpy(current_data.utc_time, fields[1], sizeof(current_data.utc_time) - 1);
        /* Ensure null-termination */
        current_data.utc_time[sizeof(current_data.utc_time) - 1] = '\0'; 
    }

    /* Field 2: Status ('A' = Active/Valid, 'V' = Void) */
    current_data.fix_valid = (fields[2][0] == 'A');

    /* Fields 3-6: Latitude, N/S, Longitude, E/W */
    if (current_data.fix_valid) {
        current_data.latitude  = nmea_to_decimal_degrees(fields[3], fields[4]);
        current_data.longitude = nmea_to_decimal_degrees(fields[5], fields[6]);

        /* Field 7: Speed over ground in knots */
        if (fields[7][0] != '\0') {
            current_data.speed_knots = strtod(fields[7], NULL);
            current_data.speed_kmh   = current_data.speed_knots * KNOTS_TO_KMH;
        }

        /* Field 8: Course over ground in degrees */
        if (fields[8][0] != '\0') {
            current_data.course_deg = strtod(fields[8], NULL);
        }
    }

    /* Field 9: UTC Date (ddmmyy) */
    if (fields[9][0] != '\0') {
        strncpy(current_data.utc_date, fields[9], sizeof(current_data.utc_date) - 1);
        /* Ensure null-termination */
        current_data.utc_date[sizeof(current_data.utc_date) - 1] = '\0';
    }
}

/**
 * @brief Parses a $GPGGA (or $GNGGA) sentence into current_data.
 * Format: $GPGGA,hhmmss.ss,llll.ll,a,yyyyy.yy,a,x,xx,x.x,x.x,M,x.x,M,x.x,xxxx*hh
 * @note Useful for 3D Position & Quality (How high are you, and how reliable is the fix?)
 */
static void parse_gpgga(char *fields[], size_t count) {

    /** Input validation for GPGGA fields */
    if(!fields){
        fprintf(stderr, "Error: fields array is NULL\n");
        return;
    }

    /** Input validation for minimum number of GPGGA fields */
    if(count < MIN_GPGGA_FIELDS){
        fprintf(stderr, "Error: insufficient fields\n");
        return;
    }

    /*Field 1: UTC Time (hhmmss.ss) */
    if (fields[1][0] != '\0') {
        strncpy(current_data.utc_time, fields[1], sizeof(current_data.utc_time) - 1);
        /* Ensure null-termination */
        current_data.utc_time[sizeof(current_data.utc_time) - 1] = '\0';
    }

    /* Field 6: Fix quality (0 = invalid, 1 = GPS, 2 = DGPS) */
    int qual = atoi(fields[6]);
    current_data.fix_quality = (enum gps_fix_quality)qual;
    current_data.fix_valid   = (qual > 0);

    /* Field 7: Number of satellites in use */
    if (fields[7][0] != '\0') {
        current_data.satellites_used = (uint8_t)atoi(fields[7]);
    }

    /*Fields 2-5: Latitude and Longitude */
    if (current_data.fix_valid) {
        current_data.latitude  = nmea_to_decimal_degrees(fields[2], fields[3]);
        current_data.longitude = nmea_to_decimal_degrees(fields[4], fields[5]);

        /* Field 9: Altitude in meters */
        if (fields[9][0] != '\0') {
            current_data.altitude_m = strtod(fields[9], NULL);
        }
    }
}

/**
 * @brief Reads a single '\n'-terminated NMEA line from the UART port.
 * @param line mutable buffer to store the NMEA line.
 */
static void read_nmea_line(char *buf) {

    /*Input validation for buffer */
    if (!buf) {
        fprintf(stderr, "Error: buffer is NULL\n");
        return;
    }

    /*Check to see if the line is valid based on the checksum*/
    if(!verify_nmea_checksum(buf)) {
        fprintf(stderr, "Error: invalid NMEA checksum\n");
        return;
    }

    /*Remove the checksum from the line */
    char *checksum_ptr = strchr(buf, '*');
    if (checksum_ptr) {
        *checksum_ptr = '\0';
    }

    /* use split_nmea_fields to tokenize the line */
    char *fields[NMEA_MAX_FIELDS] = {0};
    size_t field_count = split_nmea_fields(buf, fields);

    /*Ensure that we have at least one valid NMEA field*/
    if(field_count == 0 || !fields[0]) {
        fprintf(stderr, "Error: no NMEA fields found\n");
        return;
    }

    /* Parse the NMEA sentence based on its type */
    if (strncmp(fields[0], "$GPRMC", 6) == 0 || strncmp(fields[0], "$GNRMC", 6) == 0) {
        parse_gprmc(fields, field_count);
    } else if (strncmp(fields[0], "$GPGGA", 6) == 0 || strncmp(fields[0], "$GNGGA", 6) == 0) {
        parse_gpgga(fields, field_count);
    }
}

/**
 * @brief Reads incoming NMEA sentences and updates out_data with the latest fix.
 * @param out_data Pointer to struct gps_data to populate.
 * @return 0 on success, ERR on failure.
 */
int gps6mv2_read_data(struct gps_data *out_data) {

    /**buffer */

    /* Validate that the GPS is initialized and the output pointer is valid */
    if (!gps_initialized || !out_data) {
        fprintf(stderr, "GPS6MV2 not initialized or invalid output pointer\n");
        return ERR;
    }


    /*Read bytes of data from the uart into the rx_buf */
    char rx_buf[NMEA_MAX_LEN];
    while(1){
        ssize_t bytes_read = read(gps_fd, rx_buf, sizeof(rx_buf));
        if (bytes_read == ERR) {
            if(errno == EINTR) {
                continue; /* Interrupted, try again */
            } 
            else if(errno == EAGAIN) {
                break; /* All data has been read */
            } else {
                perror("Error reading from GPS");
                return ERR;
            }
        }
        if (bytes_read == 0) {
            break; /* No more data available */
        }

        for (ssize_t i = 0; i < bytes_read; i++) {
            char c = rx_buf[i];

            /* Ignore carriage return and handle new line separately */
            if(c == '\r'){
                continue;        
            }

            /* Handle new line character */
            if(c == '\n'){
                /** check the line_pos, if greater than 0, we have a complete line
                 *  to parse 
                 * */
                if(line_pos > 0) {
                    line_buf[line_pos] = '\0';
                    read_nmea_line(line_buf); /* Parse the complete NMEA line */
                    line_pos = 0; /* Reset line position for the next line */
                }
            }else {
                /**
                 * Store char if not a new line or carriage return and there is 
                 * space in the buffer
                 */
                if(line_pos < NMEA_MAX_LEN - 1) {
                    line_buf[line_pos++] = c;
                }
                else
                {
                    fprintf(stderr, "NMEA line too long, discarding character\n");
                    line_pos = 0; /* Reset line position to avoid buffer overflow */
                }
            }
        }
    }

    *out_data = current_data;
    return 0;
}
