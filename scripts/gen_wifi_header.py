#!/usr/bin/python3
"""Turn the WIFI= (or SSID=) / PASS= file into a C header. Never prints any of its content."""
import os
import sys


def c_string(raw):
    # every byte as an octal escape: nothing needs quoting
    return '"' + "".join("\\%03o" % b for b in raw) + '"'


def main(src, dst):
    values = {}
    with open(src, "rb") as f:
        for line in f.read().removeprefix(b"\xef\xbb\xbf").splitlines():
            key, sep, value = line.partition(b"=")
            if sep:
                key = key.strip().upper()
                values[b"WIFI" if key == b"SSID" else key] = value
    if not values.get(b"WIFI") or b"PASS" not in values:
        sys.exit("gen_wifi_header: need WIFI=<name> (or SSID=) and PASS=<password> lines")
    os.makedirs(os.path.dirname(dst), mode=0o700, exist_ok=True)
    fd = os.open(dst, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as out:
        out.write("#pragma once\n")
        out.write("#define WIFI_SSID %s\n" % c_string(values[b"WIFI"]))
        out.write("#define WIFI_PASSWORD %s\n" % c_string(values[b"PASS"]))


if __name__ == "__main__":
    main(*sys.argv[1:])
