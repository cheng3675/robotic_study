# Robotics Embedded Systems Study Plan

This repository is the working artifact for the **linux_ipc_robotic** study
project. The goal is to build practical experience in the Linux/RTOS split
commonly used by robotics systems: Linux handles higher-level processing and
coordination, while real-time firmware handles deterministic control loops.

## Week 1: Linux Processes and IPC

**Estimated effort:** 5–7 hours

Build a mini robotics sensor monitor with two independent processes:

```text
Sensor Producer  -- POSIX shared memory (/robot_sensor_shm) -->  Controller Monitor
```

The producer simulates position, velocity, temperature, timestamps, and a
monotonically increasing sequence number. The consumer validates and displays
the samples.

### Learning objectives

- Explain process isolation and independent address spaces.
- Use `shm_open`, `ftruncate`, `mmap`, `munmap`, and `shm_unlink`.
- Compare POSIX shared memory with message queues.
- Identify why shared memory needs synchronization.
- Reproduce and analyze a race condition.

### Acceptance checklist

- [x] Create and map shared memory in the producer.
- [x] Generate bounded fake sensor data with timestamps and sequence numbers.
- [x] Use `/robot_sensor_shm` as the shared-memory name.
- [x] Produce 120 logical samples every 100 ms (about 12 seconds) through a
  10-slot ring buffer.
- [x] Implement the controller-monitor consumer.
- [x] Define one shared header so producer and consumer have an identical ABI.
- [x] Run both processes together and record the result.
- [x] Test a 1 ms update period and observe missed or stale data.
- [x] Demonstrate a race condition, then add the required synchronization.
- [x] Use `strace` and `/dev/shm` to inspect the object lifecycle.
- [x] Test abnormal producer termination and stale shared-memory recovery.

### Experiment notes

- **2026-12-04 — Normal lifecycle:** Verified that `/robot_sensor_shm`
  appeared as `/dev/shm/robot_sensor_shm`. `strace` recorded the open, size,
  map, unmap, and unlink operations; the object was absent after normal
  producer exit.
- **2026-12-04 — 1 ms update period:** The consumer lost samples 1 through 52
  after falling behind the 10-slot ring buffer, then reported the loss and
  continued consuming from sample 53.
- **2026-12-04 — Abnormal producer stop and recovery:** Sent `SIGKILL` to an
  active producer. `/dev/shm/robot_sensor_shm` remained after the producer
  died, confirming a stale named shared-memory object. The consumer's
  producer-heartbeat timeout caused it to exit rather than wait forever.
  `scripts/recovery_supervisor.sh` verified that the recorded producer PID no
  longer existed, unlinked the stale object, and started a fresh producer and
  consumer session; the recovered session processed all 120 samples and
  cleaned up normally.

### Recovery procedure

`scripts/start_supervisor.sh` starts the producer and consumer and records
their PIDs in the ignored `runtime/` directory. If the producer dies without
cleanup, run `scripts/recovery_supervisor.sh`. It refuses to remove the shared
memory while the recorded producer PID is alive; otherwise it stops the old
consumer, removes the stale `/dev/shm/robot_sensor_shm`, and starts a new
session. The shared header carries a session ID, producer/consumer PIDs,
heartbeats, and producer state so participants can identify the active session
and detect a stalled producer.

## Engineering direction

The producer and consumer now use a single-producer/single-consumer 10-slot
ring buffer. The producer never blocks: a consumer that falls behind reports
the overwritten sequence range and resumes from the oldest retained sample.
Slot version markers and C11 acquire/release atomics prevent the consumer from
printing a partially written sample.

The shared data contract should ultimately live in a common header, for example
`include/shared_memory.h`, rather than being duplicated in each process.

## Follow-on topics

1. Compare shared memory with POSIX message queues.
2. Explore Linux/RTOS communication patterns such as RPMsg/OpenAMP.
3. Build real-time foundations: scheduling, interrupt latency, and control-loop
   timing.
4. Apply the IPC work to sensor feedback, PID control, and fault recovery.
5. Continue toward ROS 2, system reliability, and robotics-system integration.

## Working agreement

Use this file as the continuing plan for Codex tasks in this repository. Update
the checklist and add concise experiment notes as each milestone is completed.
