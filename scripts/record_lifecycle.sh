#!/usr/bin/env bash

# Record one normal producer/consumer run and the POSIX shared-memory object
# lifecycle. Usage: scripts/record_lifecycle.sh [run-label]
set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
label=${1:-normal}
evidence_dir="$repo_root/evidence/$label"
shm_path=/dev/shm/robot_sensor_shm

mkdir -p "$evidence_dir"

consumer_pid=
producer_pid=

cleanup() {
    if [[ -n "$producer_pid" ]] && kill -0 "$producer_pid" 2>/dev/null; then
        kill "$producer_pid" 2>/dev/null || true
    fi
    if [[ -n "$consumer_pid" ]] && kill -0 "$consumer_pid" 2>/dev/null; then
        kill "$consumer_pid" 2>/dev/null || true
    fi
}
trap cleanup EXIT

cd "$repo_root"
./consumer > "$evidence_dir/consumer.log" 2>&1 &
consumer_pid=$!

strace -ff -tt -s 128 \
    -e trace=openat,ftruncate,mmap,munmap,unlink,unlinkat,close,nanosleep \
    -o "$evidence_dir/producer.strace" \
    ./producer > "$evidence_dir/producer.log" 2>&1 &
producer_pid=$!

for _ in $(seq 1 100); do
    if [[ -e "$shm_path" ]]; then
        {
            ls -l "$shm_path"
            stat "$shm_path"
        } | tee "$evidence_dir/shm.present.log"
        break
    fi
    sleep 0.01
done

wait "$producer_pid"
producer_pid=
wait "$consumer_pid"
consumer_pid=

if [[ -e "$shm_path" ]]; then
    echo "ERROR: shared-memory object remains after normal shutdown" \
        | tee "$evidence_dir/shm.after.log"
    exit 1
fi

echo "PASS: shared-memory object removed after normal shutdown" \
    | tee "$evidence_dir/shm.after.log"

echo "Evidence recorded in $evidence_dir"
