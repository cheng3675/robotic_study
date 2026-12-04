#ifndef SENSOR_DATA_H
#define SENSOR_DATA_H

#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#define SHARED_MEMORY_NAME "/robot_sensor_shm"
#ifndef RING_CAPACITY
#define RING_CAPACITY 10u
#endif

#ifndef DEMO_SAMPLE_TOTAL
#define DEMO_SAMPLE_TOTAL 120u
#endif

#define HEARTBEAT_TIMEOUT_NS UINT64_C(1000000000)

enum producer_state {
    PRODUCER_STATE_STARTING = 0,
    PRODUCER_STATE_RUNNING = 1,
    PRODUCER_STATE_COMPLETE = 2,
};

struct sensor_data {
    float position;
    float velocity;
    float temperature;
    uint64_t timestamp_ns;
    uint32_t sequence;
};

/*
 * Each field is atomic so a reader and the single writer never access the
 * same object non-atomically at once.  version is a seqlock-style marker:
 * odd while the producer is writing, even when a complete snapshot is ready.
 */
struct sensor_slot {
    atomic_uint_least32_t version;
    atomic_uint_least32_t position_bits;
    atomic_uint_least32_t velocity_bits;
    atomic_uint_least32_t temperature_bits;
    atomic_uint_least64_t timestamp_ns;
    atomic_uint_least32_t sequence;
};

struct shared_sensor_buffer {
    atomic_uint_least64_t session_id;
    atomic_uint_least64_t producer_heartbeat_ns;
    atomic_uint_least64_t consumer_heartbeat_ns;
    atomic_uint_least32_t producer_pid;
    atomic_uint_least32_t consumer_pid;
    atomic_uint_least32_t producer_state;
    atomic_uint_least32_t produced_count;
    struct sensor_slot slots[RING_CAPACITY];
};

static inline uint32_t float_to_bits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static inline float bits_to_float(uint32_t bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

static inline void shared_sensor_buffer_init(struct shared_sensor_buffer *buffer,
                                             uint64_t session_id,
                                             uint32_t producer_pid,
                                             uint64_t heartbeat_ns)
{
    atomic_init(&buffer->session_id, session_id);
    atomic_init(&buffer->producer_heartbeat_ns, heartbeat_ns);
    atomic_init(&buffer->consumer_heartbeat_ns, 0);
    atomic_init(&buffer->producer_pid, producer_pid);
    atomic_init(&buffer->consumer_pid, 0);
    atomic_init(&buffer->producer_state, PRODUCER_STATE_STARTING);
    atomic_init(&buffer->produced_count, 0);
    for (uint32_t index = 0; index < RING_CAPACITY; ++index) {
        struct sensor_slot *slot = &buffer->slots[index];

        atomic_init(&slot->version, 0);
        atomic_init(&slot->position_bits, 0);
        atomic_init(&slot->velocity_bits, 0);
        atomic_init(&slot->temperature_bits, 0);
        atomic_init(&slot->timestamp_ns, 0);
        atomic_init(&slot->sequence, 0);
    }

    atomic_store_explicit(&buffer->producer_state, PRODUCER_STATE_RUNNING,
                          memory_order_release);
}

static inline void shared_sensor_buffer_write(struct shared_sensor_buffer *buffer,
                                              const struct sensor_data *data)
{
    struct sensor_slot *slot =
        &buffer->slots[(data->sequence - 1u) % RING_CAPACITY];

    atomic_fetch_add_explicit(&slot->version, 1, memory_order_relaxed);
    atomic_store_explicit(&slot->position_bits, float_to_bits(data->position),
                          memory_order_relaxed);
    atomic_store_explicit(&slot->velocity_bits, float_to_bits(data->velocity),
                          memory_order_relaxed);
    atomic_store_explicit(&slot->temperature_bits,
                          float_to_bits(data->temperature), memory_order_relaxed);
    atomic_store_explicit(&slot->timestamp_ns, data->timestamp_ns,
                          memory_order_relaxed);
    atomic_store_explicit(&slot->sequence, data->sequence, memory_order_relaxed);
    atomic_fetch_add_explicit(&slot->version, 1, memory_order_release);
    atomic_store_explicit(&buffer->produced_count, data->sequence,
                          memory_order_release);
}

static inline bool shared_sensor_buffer_read(const struct shared_sensor_buffer *buffer,
                                             uint32_t expected_sequence,
                                             struct sensor_data *data)
{
    const struct sensor_slot *slot =
        &buffer->slots[(expected_sequence - 1u) % RING_CAPACITY];
    uint32_t version_before =
        atomic_load_explicit(&slot->version, memory_order_acquire);

    if ((version_before & 1u) != 0u) {
        return false;
    }

    data->position = bits_to_float(
        atomic_load_explicit(&slot->position_bits, memory_order_relaxed));
    data->velocity = bits_to_float(
        atomic_load_explicit(&slot->velocity_bits, memory_order_relaxed));
    data->temperature = bits_to_float(
        atomic_load_explicit(&slot->temperature_bits, memory_order_relaxed));
    data->timestamp_ns =
        atomic_load_explicit(&slot->timestamp_ns, memory_order_relaxed);
    data->sequence = atomic_load_explicit(&slot->sequence, memory_order_relaxed);

    return version_before ==
               atomic_load_explicit(&slot->version, memory_order_acquire) &&
           data->sequence == expected_sequence;
}

#endif
