#!/usr/bin/env bash

# Start the two processes and retain their PIDs for recovery_supervisor.sh.
set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
state_dir="$repo_root/runtime"
shm_path=/dev/shm/robot_sensor_shm

mkdir -p "$state_dir"

if [[ -e "$shm_path" ]]; then
    echo "Refusing to start: $shm_path already exists. Run recovery_supervisor.sh." >&2
    exit 1
fi

cd "$repo_root"
./consumer > "$state_dir/consumer.log" 2>&1 &
consumer_pid=$!
printf '%s\n' "$consumer_pid" > "$state_dir/consumer.pid"

./producer > "$state_dir/producer.log" 2>&1 &
producer_pid=$!
printf '%s\n' "$producer_pid" > "$state_dir/producer.pid"

printf 'Started consumer PID %s and producer PID %s.\n' "$consumer_pid" "$producer_pid"
