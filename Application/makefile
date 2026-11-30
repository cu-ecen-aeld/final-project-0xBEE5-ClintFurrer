CC = $(CROSS_COMPILE)gcc
CFLAGS ?= -Wall -Wextra -O2 
override CFLAGS += -I. -Iinclude
LDLIBS += -lcjson

TARGET = user_int
SRCS = user_interface.c QR_reader/qr_reader_app.c Alarms/alarm_handlers.c SHT_sensor/sht3x.c gps/gps6mv2.c
HDRS = user_interface.h QR_reader/qr_reader_app.h Alarms/alarm_handlers.h SHT_sensor/sht3x.h gps/gps6mv2.h
OBJS = $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $(TARGET) $(LDFLAGS) $(LDLIBS)

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)
