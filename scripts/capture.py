#!/usr/bin/python3
"""usage: capture.py SECONDS LOGFILE  -- serial log, each line prefixed with host Unix time"""
import os
import select
import sys
import termios
import time
import tty

secs, log = float(sys.argv[1]), sys.argv[2]
end = time.time() + secs
fd, buf = None, b""
with open(log, "w") as out:
    while time.time() < end:
        try:
            if fd is None:
                fd = os.open("/dev/ttyACM0", os.O_RDONLY | os.O_NOCTTY | os.O_NONBLOCK)
                tty.setraw(fd)
                attr = termios.tcgetattr(fd)
                attr[4] = attr[5] = termios.B115200
                termios.tcsetattr(fd, termios.TCSANOW, attr)
            if not select.select([fd], [], [], 0.5)[0]:
                continue
            data = os.read(fd, 4096)
            if not data:
                raise OSError
        except (OSError, termios.error):    # not there yet, or re-enumerating
            if fd is not None:
                os.close(fd)
                fd = None
            time.sleep(0.2)
            continue
        now = time.time()
        buf += data
        *lines, buf = buf.split(b"\n")
        for line in lines:
            out.write("%.4f %s\n" % (now, line.decode(errors="replace").rstrip("\r")))
        out.flush()
