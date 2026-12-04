CC := gcc
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror
LDLIBS := -lrt

.PHONY: all clean

all: producer consumer

producer: producer.c sensor_data.h
	$(CC) $(CFLAGS) producer.c -o $@ $(LDLIBS)

consumer: consumer.c sensor_data.h
	$(CC) $(CFLAGS) consumer.c -o $@ $(LDLIBS)

clean:
	$(RM) producer consumer
