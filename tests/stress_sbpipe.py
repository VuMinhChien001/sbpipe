import os
import re
import time
import threading
from collections import Counter

DEVICE = "/dev/sbpipe0"
NUM_WRITERS = 4
NUM_READERS = 4
DURATION = 65
RECORD_SIZE = 32

received = bytearray()
received_lock = threading.Lock()
error_lock = threading.Lock()

expected_counts = [0] * NUM_WRITERS
errors = []

def add_error(message):
    with error_lock:
        errors.append(message)

def make_record(writer_id, seq):
    header = f"W{writer_id:02d}S{seq:08d}"
    checksum = f"{(writer_id * 100000000 + seq) % (10**20):020d}"
    return (header + checksum).encode("ascii")

def writer(writer_id, fd, start_event):
    seq = 0
    start_event.wait()
    deadline = time.monotonic() + DURATION

    try:
        while time.monotonic() < deadline:
            data = make_record(writer_id, seq)
            n = os.write(fd, data)

            if n != RECORD_SIZE:
                add_error(f"Writer {writer_id}: ghi thiếu {n}/{RECORD_SIZE} byte")
                break

            seq += 1
            time.sleep(0.001)

    except Exception as e:
        add_error(f"Writer {writer_id}: {e}")

    finally:
        expected_counts[writer_id] = seq
        os.close(fd)
        print(f"Writer {writer_id} finished: {seq} records", flush=True)

def reader(reader_id, fd, start_event):
    start_event.wait()

    try:
        while True:
            data = os.read(fd, 256)

            if not data:
                break

            with received_lock:
                received.extend(data)

    except Exception as e:
        add_error(f"Reader {reader_id}: {e}")

    finally:
        os.close(fd)
        print(f"Reader {reader_id} finished", flush=True)

def main():
    print("Opening device:", DEVICE, flush=True)

    # Mở reader trước, sau đó mở writer.
    reader_fds = [
        os.open(DEVICE, os.O_RDONLY)
        for _ in range(NUM_READERS)
    ]

    writer_fds = [
        os.open(DEVICE, os.O_WRONLY)
        for _ in range(NUM_WRITERS)
    ]

    start_event = threading.Event()

    readers = [
        threading.Thread(
            target=reader,
            args=(i, reader_fds[i], start_event)
        )
        for i in range(NUM_READERS)
    ]

    writers = [
        threading.Thread(
            target=writer,
            args=(i, writer_fds[i], start_event)
        )
        for i in range(NUM_WRITERS)
    ]

    for t in readers + writers:
        t.start()

    print("Started 4 writers + 4 readers.", flush=True)
    print(f"Running for at least {DURATION} seconds...", flush=True)

    start_time = time.monotonic()
    start_event.set()

    for t in writers:
        t.join()

    for t in readers:
        t.join()

    elapsed = time.monotonic() - start_time
    data = bytes(received)

    print("\n========== STRESS TEST RESULTS ==========")
    print(f"Elapsed time: {elapsed:.2f} seconds")
    print(f"Total bytes received: {len(data)}")

    valid = True

    if elapsed < 60:
        print("FAIL: Runtime was shorter than 60 seconds")
        valid = False

    if len(data) % RECORD_SIZE != 0:
        print("FAIL: Received data is not record-aligned")
        valid = False

    pattern = re.compile(rb"W(\d{2})S(\d{8})(\d{20})")
    counts = Counter()
    seen = set()

    for offset in range(0, len(data) - RECORD_SIZE + 1, RECORD_SIZE):
        record = data[offset:offset + RECORD_SIZE]
        match = pattern.fullmatch(record)

        if not match:
            print(f"FAIL: Invalid record at byte offset {offset}")
            valid = False
            continue

        wid = int(match.group(1))
        seq = int(match.group(2))
        checksum = int(match.group(3))

        if wid >= NUM_WRITERS:
            print(f"FAIL: Invalid writer ID {wid}")
            valid = False
            continue

        expected_checksum = (
            wid * 100000000 + seq
        ) % (10**20)

        if checksum != expected_checksum:
            print(f"FAIL: Invalid checksum, writer={wid}, seq={seq}")
            valid = False

        key = (wid, seq)

        if key in seen:
            print(f"FAIL: Duplicate record writer={wid}, seq={seq}")
            valid = False

        seen.add(key)
        counts[wid] += 1

    for wid in range(NUM_WRITERS):
        expected = expected_counts[wid]
        actual = counts[wid]

        print(
            f"Writer {wid}: expected={expected}, "
            f"received={actual}"
        )

        if expected != actual:
            print(f"FAIL: Missing or extra records from writer {wid}")
            valid = False

        for seq in range(expected):
            if (wid, seq) not in seen:
                print(f"FAIL: Missing record writer={wid}, seq={seq}")
                valid = False
                break

    if errors:
        print("\nThread errors:")
        for error in errors:
            print(error)
        valid = False

    print("\n=========================================")

    if valid:
        print("STRESS TEST: PASS")
        return 0
    else:
        print("STRESS TEST: FAIL")
        return 1

if __name__ == "__main__":
    raise SystemExit(main())
