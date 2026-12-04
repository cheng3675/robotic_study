#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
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

static int wait_for_shared_memory(void)
{
    const struct timespec retry_delay = {.tv_sec = 0, .tv_nsec = 100000000};

    for (;;) {
        int fd = shm_open(SHARED_MEMORY_NAME, O_RDWR, 0);
        if (fd != -1) {
            struct stat status;

            if (fstat(fd, &status) == -1) {
                perror("fstat");
                close(fd);
                return -1;
            }
            if ((size_t)status.st_size >= sizeof(struct shared_sensor_buffer)) {
                return fd;
            }
            close(fd);
        } else if (errno != ENOENT) {
            perror("shm_open");
            return -1;
        }

        while (nanosleep(&retry_delay, NULL) == -1 && errno == EINTR) {
        }
    }
}

int main(void)
{
    const struct timespec retry_delay = {.tv_sec = 0, .tv_nsec = 10000000};
    int fd = -1;
    struct shared_sensor_buffer *shared_buffer = MAP_FAILED;
    int exit_status = 1;
    uint64_t session_id;

    printf("Waiting for producer to create %s...\n", SHARED_MEMORY_NAME);
    fd = wait_for_shared_memory();
    if (fd == -1) {
        goto cleanup;
    }

    shared_buffer = mmap(NULL, sizeof(*shared_buffer), PROT_READ | PROT_WRITE,
                         MAP_SHARED,
                         fd, 0);
    if (shared_buffer == MAP_FAILED) {
        perror("mmap");
        goto cleanup;
    }

    session_id = atomic_load_explicit(&shared_buffer->session_id,
                                      memory_order_acquire);
    printf("Connected to producer session %llu\n",
           (unsigned long long)session_id);

    for (uint32_t next_sequence = 1; next_sequence <= DEMO_SAMPLE_TOTAL;) {
        uint64_t now_ns;
        uint64_t producer_heartbeat_ns;
        uint32_t producer_state;

        if (monotonic_time_ns(&now_ns) == -1) {
            perror("clock_gettime");
            goto cleanup;
        }
        atomic_store_explicit(&shared_buffer->consumer_pid, (uint32_t)getpid(),
                              memory_order_release);
        atomic_store_explicit(&shared_buffer->consumer_heartbeat_ns, now_ns,
                              memory_order_release);

        if (atomic_load_explicit(&shared_buffer->session_id,
                                 memory_order_acquire) != session_id) {
            fprintf(stderr, "producer session changed; restarting consumption\n");
            session_id = atomic_load_explicit(&shared_buffer->session_id,
                                              memory_order_acquire);
            next_sequence = 1;
            continue;
        }

        producer_state = atomic_load_explicit(&shared_buffer->producer_state,
                                              memory_order_acquire);
        producer_heartbeat_ns = atomic_load_explicit(
            &shared_buffer->producer_heartbeat_ns, memory_order_acquire);
        if (producer_state == PRODUCER_STATE_RUNNING &&
            now_ns > producer_heartbeat_ns &&
            now_ns - producer_heartbeat_ns > HEARTBEAT_TIMEOUT_NS) {
            uint32_t producer_pid = atomic_load_explicit(
                &shared_buffer->producer_pid, memory_order_acquire);

            fprintf(stderr, "producer heartbeat expired (pid %u); exiting for "
                            "supervisor recovery\n", producer_pid);
            goto cleanup;
        }

        uint32_t produced = atomic_load_explicit(&shared_buffer->produced_count,
                                                 memory_order_acquire);

        if (produced < next_sequence) {
            nanosleep(&retry_delay, NULL);
            continue;
        }

        if (produced - next_sequence >= RING_CAPACITY) {
            uint32_t oldest_retained = produced - RING_CAPACITY + 1u;

            printf("lost samples %u through %u; resuming at %u\n", next_sequence,
                   oldest_retained - 1u, oldest_retained);
            next_sequence = oldest_retained;
            continue;
        }

        struct sensor_data data;
        if (!shared_sensor_buffer_read(shared_buffer, next_sequence, &data)) {
            continue;
        }

        printf("sample %u: position=%.1f velocity=%.1f temperature=%.1f "
               "timestamp_ns=%llu\n",
               data.sequence, data.position, data.velocity, data.temperature,
               (unsigned long long)data.timestamp_ns);
        ++next_sequence;
    }

    exit_status = 0;

cleanup:
    if (shared_buffer != MAP_FAILED &&
        munmap(shared_buffer, sizeof(*shared_buffer)) == -1) {
        perror("munmap");
        exit_status = 1;
    }
    if (fd != -1 && close(fd) == -1) {
        perror("close");
        exit_status = 1;
    }

    return exit_status;
}
