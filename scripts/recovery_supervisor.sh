#!/usr/bin/env bash

# Simulate a supervisor: remove a stale object only after its recorded
# producer PID is gone, then start a fresh producer/consumer session.
set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
state_dir="$repo_root/runtime"
shm_path=/dev/shm/robot_sensor_shm
producer_pid_file="$state_dir/producer.pid"
consumer_pid_file="$state_dir/consumer.pid"

if [[ -e "$shm_path" ]]; then
    if [[ ! -r "$producer_pid_file" ]]; then
        echo "Refusing to remove $shm_path without a recorded producer PID." >&2
        exit 1
    fi

    producer_pid=$(<"$producer_pid_file")
    if ! [[ "$producer_pid" =~ ^[1-9][0-9]*$ ]]; then
        echo "Invalid recorded producer PID: $producer_pid" >&2
        exit 1
    fi
    if kill -0 "$producer_pid" 2>/dev/null; then
        echo "Producer PID $producer_pid is still running; recovery aborted." >&2
        exit 1
    fi

    if [[ -r "$consumer_pid_file" ]]; then
        consumer_pid=$(<"$consumer_pid_file")
        if [[ "$consumer_pid" =~ ^[1-9][0-9]*$ ]] &&
           kill -0 "$consumer_pid" 2>/dev/null; then
            kill -TERM "$consumer_pid"
        fi
    fi

    rm -f "$shm_path"
    echo "Removed stale $shm_path from dead producer PID $producer_pid."
fi

rm -f "$producer_pid_file" "$consumer_pid_file"
exec "$repo_root/scripts/start_supervisor.sh"
