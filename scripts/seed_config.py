#!/usr/bin/python3
"""Write an initial JJY.INI volume into the Pico's flash, from wifi-details.txt.

usage: seed_config.py [--offset=-03:30] [--force]
Never prints the SSID or password. Refuses to replace a usable config without --force.
"""
import argparse
import os
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ADDR = 0x10000000 + 0x3D0000        # VOLUME_FLASH_OFFSET in src/fat.h
SIZE = 128 * 1024


def wifi_values():
    for name in ("wifi-credentials.txt", "wifi-details.txt"):
        path = os.path.join(ROOT, name)
        if os.path.exists(path):
            break
    else:
        sys.exit("seed_config: no wifi-details.txt with SSID= and PASS= lines")
    values = {}
    with open(path, "rb") as f:
        for line in f.read().removeprefix(b"\xef\xbb\xbf").splitlines():
            key, sep, value = line.partition(b"=")
            if sep:
                key = key.strip().upper()
                values[b"SSID" if key == b"WIFI" else key] = value
    if not values.get(b"SSID") or b"PASS" not in values:
        sys.exit("seed_config: need SSID= (or WIFI=) and PASS= lines")
    return values[b"SSID"], values[b"PASS"]


def ini_value(raw):
    # quotes keep outer spaces, and protect a value that is itself quoted
    if raw != raw.strip() or (len(raw) >= 2 and raw[:1] == raw[-1:] == b'"'):
        return b'"' + raw + b'"'
    return raw


def picotool(*args, check=True):
    r = subprocess.run(["picotool", *args], capture_output=True)
    if check and r.returncode:
        sys.exit("seed_config: picotool %s failed" % args[0])
    return r.returncode == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--offset", default="+00:00", help="transmitted time minus JST")
    ap.add_argument("--force", action="store_true", help="replace an existing config")
    args = ap.parse_args()
    ssid, password = wifi_values()

    with tempfile.TemporaryDirectory() as tmp:          # mode 0700, removed on exit
        os.umask(0o077)
        tool = os.path.join(tmp, "mkvolume")
        subprocess.run(["cc", "-std=c11", "-O1", "-o", tool, os.path.join(ROOT, "tools/mkvolume.c"),
                        os.path.join(ROOT, "src/config.c"), os.path.join(ROOT, "src/fat.c")], check=True)
        # take the built-in template and fill in the values
        src = open(os.path.join(ROOT, "jjy.ini.example"), "rb").read()
        fill = {b"ssid": ini_value(ssid), b"password": ini_value(password),
                b"offset": args.offset.encode()}
        lines = []
        for line in src.splitlines():
            key = line.partition(b"=")[0]
            lines.append(key + b"=" + fill[key] if key in fill else line)
        made = subprocess.run([tool, "make"], input=b"\r\n".join(lines) + b"\r\n", capture_output=True)
        if made.returncode:
            sys.exit("seed_config: values rejected\n" + made.stderr.decode())

        if not picotool("info", check=False):
            picotool("reboot", "-f", "-u")
        for _ in range(20):
            if picotool("info", check=False):
                break
            time.sleep(0.5)
        try:
            old = os.path.join(tmp, "old.bin")
            picotool("save", "-r", hex(ADDR), hex(ADDR + SIZE), old)
            with open(old, "rb") as f:
                usable = subprocess.run([tool, "check"], stdin=f, capture_output=True).returncode == 0
            if usable and not args.force:
                sys.exit("seed_config: the Pico already has a config; use --force to replace it")
            image = os.path.join(tmp, "volume.bin")
            with open(image, "wb") as f:
                f.write(made.stdout)
            picotool("load", "-v", image, "-t", "bin", "-o", hex(ADDR))
            print("seed_config: config written")
        finally:
            picotool("reboot", check=False)


if __name__ == "__main__":
    main()
