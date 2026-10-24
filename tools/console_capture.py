#!/usr/bin/env python3
"""Capture the HALTER USB console to a file, following re-enumeration across resets.

Opens the newest /dev/ttyACM*, asserts DTR (the firmware waits for it before
printing its boot banner), and stops at a marker string or after a timeout.
Usage: python3 tools/console_capture.py OUTFILE SECONDS [STOP_MARKER]
"""
import glob
import sys
import time

import serial

path, seconds = sys.argv[1], float(sys.argv[2])
stop = sys.argv[3].encode() if len(sys.argv) > 3 else None
end = time.time() + seconds
seen = b""
with open(path, "wb") as log:
    while time.time() < end:
        try:
            ports = sorted(glob.glob("/dev/ttyACM*"))
            if not ports:
                raise OSError("no port")
            with serial.Serial(ports[-1], 115200, timeout=0.5) as s:
                s.dtr = True
                while time.time() < end:
                    chunk = s.read(4096)
                    log.write(chunk)
                    log.flush()
                    seen = (seen + chunk)[-8192:]
                    if stop and stop in seen:
                        log.write(s.read(512))
                        end = 0
        except (serial.SerialException, OSError):
            time.sleep(0.3)
