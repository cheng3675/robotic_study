#define _POSIX_C_SOURCE 200809L

#include <sys/mman.h>
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "sensor_data.h"

static int monotonic_time_ns(uint64_t *timestamp_ns)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        return -1;
    }

    *timestamp_ns = (uint64_t)now.tv_sec * UINT64_C(1000000000) +
                    (uint64_t)now.tv_nsec;
    return 0;
}

int main(void) {
    int fd = -1;
    struct shared_sensor_buffer *shared_buffer = MAP_FAILED;
    int exit_status = 1;
    bool producer_started = false;
    uint64_t session_id;
    uint64_t heartbeat_ns;

    fd = shm_open(SHARED_MEMORY_NAME, O_CREAT | O_EXCL | O_RDWR, 0666);
    if (fd == -1) {
        perror("shm_open");
        if (errno == EEXIST) {
            fprintf(stderr, "stale or active shared memory exists; run the "
                            "supervisor recovery script\n");
        }
        goto cleanup;
    }

    if (ftruncate(fd, sizeof(*shared_buffer)) == -1) {
        perror("ftruncate");
        goto cleanup;
    }

    shared_buffer = mmap(NULL, sizeof(*shared_buffer), PROT_READ | PROT_WRITE,
                         MAP_SHARED, fd, 0);
    if (shared_buffer == MAP_FAILED) {
        perror("mmap");
        goto cleanup;
    }

    if (monotonic_time_ns(&heartbeat_ns) == -1) {
        perror("clock_gettime");
        goto cleanup;
    }
    session_id = heartbeat_ns ^ (uint64_t)getpid();

    memset(shared_buffer, 0, sizeof(*shared_buffer));
    shared_sensor_buffer_init(shared_buffer, session_id, (uint32_t)getpid(),
                              heartbeat_ns);
    producer_started = true;

    for (uint32_t counter = 0; counter < DEMO_SAMPLE_TOTAL; ++counter) {
        struct timespec now;
        if (clock_gettime(CLOCK_REALTIME, &now) == -1) {
            perror("clock_gettime");
            goto cleanup;
        }

        struct sensor_data data = {
            .position = (float)counter * 0.5f,
            .velocity = 0.5f,
            .temperature = 20.0f + (float)(counter % 10) * 0.1f,
            .timestamp_ns = (uint64_t)now.tv_sec * UINT64_C(1000000000) +
                            (uint64_t)now.tv_nsec,
            .sequence = counter + 1,
        };

        shared_sensor_buffer_write(shared_buffer, &data);
        if (monotonic_time_ns(&heartbeat_ns) == -1) {
            perror("clock_gettime");
            goto cleanup;
        }
        atomic_store_explicit(&shared_buffer->producer_heartbeat_ns,
                              heartbeat_ns, memory_order_release);
        // printf("sample %u: position=%.1f velocity=%.1f temperature=%.1f\n",
        //        data.sequence, data.position, data.velocity, data.temperature);

        struct timespec delay = {.tv_sec = 0, .tv_nsec = 100000000};
        while (nanosleep(&delay, &delay) == -1) {
            if (errno != EINTR) {
                perror("nanosleep");
                goto cleanup;
            }
        }
    }

    atomic_store_explicit(&shared_buffer->producer_state, PRODUCER_STATE_COMPLETE,
                          memory_order_release);
    exit_status = 0;

cleanup:
    if (producer_started) {
        atomic_store_explicit(&shared_buffer->producer_pid, 0,
                              memory_order_release);
    }
    if (shared_buffer != MAP_FAILED &&
        munmap(shared_buffer, sizeof(*shared_buffer)) == -1) {
        perror("munmap");
        exit_status = 1;
    }
    if (fd != -1 && close(fd) == -1) {
        perror("close");
        exit_status = 1;
    }
    if (fd != -1 && shm_unlink(SHARED_MEMORY_NAME) == -1) {
        perror("shm_unlink");
        exit_status = 1;
    }

    return exit_status;
}
