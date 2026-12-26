#!/usr/bin/env python3
"""fm1t - Mac-side client for the FM-1 Transporter data channel.

    fm1t.py [--chip wl82|br35] [--loader <chip>loader.bin] status
    fm1t.py uboot          (stock V15 -> UBOOT via the USB-MIDI soft key)
    fm1t.py rekey          (reboot the transporter into USB_KEY mode)
    fm1t.py runapp         (leave UBOOT and boot the installed firmware)
    fm1t.py info
    fm1t.py dump out.bin [--addr 0] [--len 0x100000] [--compare ref.bin]
    fm1t.py write --package FM-1_vNN.fwsc --ref earlier-dump.bin [--write]
    fm1t.py selftest-write --ref earlier-dump.bin --sector 0x92000 [--write]
    fm1t.py ramrun IMAGE.bin [--addr 0x1C02000] [--clear A:N] [--poke A:V] [--read A:N]
    fm1t.py --chip br35 --loader br35loader.bin dump bg02.bin
    fm1t.py --chip br35 --loader br35loader.bin br35-write firmware-candidate.ufw [--write]
    fm1t.py --chip br35 --loader br35loader.bin br35-data BLOB --addr 0x126000 [--write]

`write` is a dry run unless --write is given:
  1. the package must be the stock V15 FM-1.fwsc (pinned SHA-256; get it from
     M-VAVE's download page);
  2. chip key 980F and flash 856014;
  3. a fresh full read must equal --ref over the package region;
  4. only differing 4 KiB sectors are written; none may lie below 0x4000;
     each is erased, written and read back by the firmware;
  5. a final full read must equal the expected image.
The firmware itself refuses any sector outside [0x4000, 0x93000).

info/dump/write enter UBOOT by themselves when stock V15 is running on the
transporter. A unit without working firmware needs the USB_KEY path: start
the transporter with the FM-1 off (or `rekey`), then switch the FM-1 on.
Requires pyserial.
"""

import argparse
import glob
import hashlib
import os
import sys
import time
import zlib

import serial

FLASH_SIZE = 0x100000
CHIP = "wl82"


def find_port(explicit=None):
    candidates = [explicit] if explicit else sorted(glob.glob("/dev/cu.usbmodem*"))
    for path in candidates:
        try:
            s = serial.Serial(path, 115200, timeout=0.3)
        except serial.SerialException:
            continue
        s.reset_input_buffer()
        s.write(b"ping\n")
        deadline = time.time() + 1.0
        buf = b""
        while time.time() < deadline:
            buf += s.read(64)
            if b"PONG" in buf:
                s.timeout = 5
                return s
        s.close()
    sys.exit("fm1t: no FM-1 Transporter data port found")


def request(s, line, timeout=30):
    s.reset_input_buffer()
    s.write(line.encode() + b"\n")
    s.timeout = timeout
    reply = s.readline().decode(errors="replace").strip()
    if not reply:
        sys.exit(f"fm1t: no reply to '{line}'")
    return reply


LOADER_SIZE = {"wl82": 24064, "br35": 27648}


def upload_loader(s, path, chip="wl82"):
    data = open(path, "rb").read()
    if len(data) != LOADER_SIZE[chip]:
        sys.exit(f"fm1t: {path} is {len(data)} bytes, expected {LOADER_SIZE[chip]} "
                 f"({chip}loader.bin)")
    for off in range(0, len(data), 4096):
        chunk = data[off:off + 4096]
        s.reset_input_buffer()
        s.write(f"ldr {off} {len(chunk)} {zlib.crc32(chunk) & 0xFFFFFFFF:08X}\n".encode() + chunk)
        s.timeout = 5
        reply = s.readline().decode(errors="replace").strip()
        if reply == "ERR loader-running" and off == 0:
            return      # already uploaded and running on the target
        if reply != "OK":
            sys.exit(f"fm1t: loader upload failed at {off}: {reply or 'no reply'}")


def status(s, timeout=30):
    reply = request(s, "status", timeout=timeout)
    if not reply.startswith("OK"):
        sys.exit(f"fm1t: {reply}")
    return dict(kv.split("=") for kv in reply.split()[1:])


def ensure_uboot(s, timeout=20):
    """Make sure the FM-1 sits in UBOOT, using the soft key on stock V15.
    BR35 badge: wait for it (button hold on the custom firmware, or power-on
    while the transporter keys)."""
    if CHIP == "br35":
        print("waiting for the badge in UBOOT (custom firmware: hold a button 8 s; "
              "otherwise power the badge on now) ...", flush=True)
        # While the transporter keys, `status` is answered only once the badge
        # attaches, so one long request does the waiting.
        st = status(s, timeout=180)
        deadline = time.time() + 30
        while st["uboot"] != "1" and time.time() < deadline:
            time.sleep(0.5)
            st = status(s)
        if st["uboot"] != "1":
            sys.exit("fm1t: no UBOOT; run `fm1t.py --chip br35 rekey`, then power-cycle the badge")
        return
    st = status(s)
    if st["uboot"] == "1":
        return
    if st["v15"] != "1":
        sys.exit("fm1t: no UBOOT and no stock V15 on the transporter. Power the FM-1 on; "
                 "if it has no working firmware, run `fm1t.py rekey` and power-cycle it.")
    reply = request(s, "uboot")
    print(reply)
    if not reply.startswith("OK"):
        sys.exit(f"fm1t: {reply}")
    deadline = time.time() + timeout
    while time.time() < deadline:
        time.sleep(0.5)
        if status(s)["uboot"] == "1":
            print("FM-1 is in UBOOT")
            return
    sys.exit("fm1t: soft key sent but no UBOOT appeared")


def cmd_status(s, _):
    print(request(s, "status"))


def cmd_uboot(s, _):
    ensure_uboot(s)


def cmd_runapp(s, _):
    print(request(s, "runapp"))


def cmd_rekey(s, _):
    print(request(s, "rekey"))
    print("transporter rebooting into USB_KEY mode; power-cycle the target now "
          "(chip and loader are kept)")


def cmd_info(s, _):
    ensure_uboot(s)
    reply = request(s, "info", timeout=30)
    print(reply)
    if reply.startswith("OK"):
        fields = dict(kv.split("=") for kv in reply.split()[1:])
        key, fid = {"wl82": ("980F", "856014"), "br35": ("B165", "856015")}[_.chip]
        ok = fields.get("key") == key and fields.get("id") == fid
        print(f"expected {_.chip.upper()} key {key} and flash {fid}:", "yes" if ok else "NO")


def read_flash(s, addr, length, progress=True):
    reply = request(s, f"read {addr:#x} {length}", timeout=30)
    if not reply.startswith("DATA "):
        sys.exit(f"fm1t: {reply}")
    n = int(reply.split()[1])

    data = bytearray()
    s.timeout = 10
    while len(data) < n:
        chunk = s.read(min(65536, n - len(data)))
        if not chunk:
            sys.exit(f"fm1t: stalled at {len(data):#x} of {n:#x}")
        data += chunk
        if progress:
            print(f"\r{len(data) * 100 // n:3d}%  {len(data):#08x}", end="", flush=True)
    if progress:
        print()

    end = s.readline().decode(errors="replace").strip()
    crc = zlib.crc32(data) & 0xFFFFFFFF
    if end != f"END {crc:08X}":
        sys.exit(f"fm1t: transfer check failed ({end}, local {crc:08X})")
    return bytes(data)


def cmd_dump(s, args):
    ensure_uboot(s)
    addr, length = args.addr, args.len
    t0 = time.time()
    data = read_flash(s, addr, length)
    with open(args.out, "wb") as f:
        f.write(data)
    dt = time.time() - t0
    n = len(data)
    print(f"saved {args.out}: {n} bytes from {addr:#x}, crc32 {zlib.crc32(data) & 0xFFFFFFFF:08X}, "
          f"{dt:.1f} s ({n / dt / 1024:.0f} KiB/s)")

    if args.compare:
        compare(args.compare, addr, data)


APP_END = 0x93000   # [0, APP_END) is the V15 package region; must match exactly
SECTOR = 0x1000


def compare(ref_path, addr, data):
    """Per-4 KiB comparison. Past APP_END, V15 rewrites device data (VM/BTIF/USR),
    so differences there are reported, not treated as failures."""
    ref = open(ref_path, "rb").read()
    bad_app, changed_data = [], []
    for off in range(0, len(data), SECTOR):
        a = addr + off
        mine = data[off:off + SECTOR]
        theirs = ref[a:a + len(mine)]
        if len(theirs) < len(mine):
            break
        if mine != theirs:
            (bad_app if a < APP_END else changed_data).append(a)
    covered = min(len(data), max(0, len(ref) - addr))
    print(f"compared {covered:#x} bytes against {ref_path}")
    if bad_app:
        print(f"MISMATCH in [0, {APP_END:#x}): sectors " + " ".join(f"{a:#07x}" for a in bad_app))
    elif addr < APP_END:
        print(f"[{addr:#x}, {min(addr + covered, APP_END):#x}) identical")
    if changed_data:
        print(f"device-data sectors differing (normal after V15 runs): "
              + " ".join(f"{a:#07x}" for a in changed_data))
    elif addr + covered > APP_END:
        print(f"[{max(addr, APP_END):#x}, {addr + covered:#x}) identical")
    if bad_app:
        sys.exit(1)


WRITE_MIN = 0x4000     # flash header, SPL, isd_config below this: never written


# SHA-256 of the stock V15 package (FM-1.fwsc from M-VAVE's download page).
# The package is not redistributed; obtain it from the official site.
STOCK_V15_SHA256 = "db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a"


def _crc16(data):
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else crc << 1
        crc &= 0xFFFF
    return crc


def _enc(buf, off, size, key=0xFFFF):
    for i in range(size):
        buf[off + i] ^= key & 0xFF
        key = ((key << 1) ^ (0x1021 if key & 0x8000 else 0)) & 0xFFFF


def package_image(path):
    """Accept only the stock V15 package (pinned SHA-256), then return its
    type-0 flash entry (raw flash image from address 0)."""
    raw = open(path, "rb").read()
    if hashlib.sha256(raw).hexdigest() != STOCK_V15_SHA256:
        sys.exit("fm1t: refusing: package is not the stock V15 FM-1.fwsc "
                 "(download it from M-VAVE's site)")
    blocks, blk, keep = 20, 0x30, 0x2F
    h = bytearray()
    for i in range(blocks):
        h += raw[i * blk:i * blk + keep]
    skew = blocks * blk - len(h)
    product = "".join(chr((raw[i * blk + keep] - i - 1) & 0xFF)
                      for i in range(blocks) if raw[i * blk + keep] != 0x7D)
    _enc(h, 0, 0x40)
    nent = int.from_bytes(h[12:14], "little")
    for off in range(0x40, 0x40 + nent * 0x50, 0x50):
        e = bytearray(h[off:off + 0x50])
        _enc(e, 0, 0x50)
        if int.from_bytes(e[0:2], "little") == 0:
            doff = int.from_bytes(e[8:12], "little")
            size = int.from_bytes(e[12:16], "little")
            return bytes(raw[doff + skew:doff + skew + size]), product
    sys.exit("fm1t: no flash entry in package")


def cmd_write(s, args):
    img, product = package_image(args.package)
    ref = open(args.ref, "rb").read()
    if len(ref) != FLASH_SIZE or len(img) % SECTOR or len(img) > APP_END:
        sys.exit("fm1t: unexpected sizes (ref must be 1 MiB; image whole sectors within 0x93000)")
    diff = [a for a in range(0, len(img), SECTOR) if img[a:a + SECTOR] != ref[a:a + SECTOR]]
    print(f"package {product}: {len(img):#x} bytes, sha256 {hashlib.sha256(img).hexdigest()[:16]}...; "
          f"{len(diff)} sectors differ from --ref" + (": " + " ".join(f"{a:#07x}" for a in diff) if diff else ""))
    low = [a for a in diff if a < WRITE_MIN]
    if low:
        sys.exit(f"fm1t: refusing: package changes protected sectors below {WRITE_MIN:#x}: "
                 + " ".join(f"{a:#07x}" for a in low))

    ensure_uboot(s)
    reply = request(s, "info")
    print(reply)
    if reply != "OK key=980F type=3 id=856014":
        sys.exit("fm1t: chip key / flash id mismatch; aborting")

    print("reading full flash ...")
    now = read_flash(s, 0, FLASH_SIZE)
    n = len(img)
    bad = [a for a in range(0, n, SECTOR) if now[a:a + SECTOR] != ref[a:a + SECTOR]]
    if bad:
        sys.exit("fm1t: flash differs from --ref in package-region sectors "
                 + " ".join(f"{a:#07x}" for a in bad) + "; not writing")
    extra = [a for a in range(n, FLASH_SIZE, SECTOR) if now[a:a + SECTOR] != ref[a:a + SECTOR]]
    print("package region equals --ref; device-data sectors changed since --ref: "
          + (" ".join(f"{a:#07x}" for a in extra) if extra else "none"))

    if not args.write:
        print("dry run: nothing written (add --write to write "
              f"{len(diff)} sector{'s' if len(diff) != 1 else ''})")
        return
    if not diff:
        print("nothing to write: flash already holds this package")
        return

    for a in diff:
        reply = write_sector(s, a, img[a:a + SECTOR])
        print(f"sector {a:#07x}: {reply or 'no reply'}")
        if reply != "OK":
            sys.exit("fm1t: sector write failed; the FM-1 stays in UBOOT, re-run to retry")

    expect = img + now[n:]
    print("final full read ...")
    final = read_flash(s, 0, FLASH_SIZE)
    if final == expect:
        print("final full read EQUALS the expected image")
    else:
        bad = [a for a in range(0, FLASH_SIZE, SECTOR) if final[a:a + SECTOR] != expect[a:a + SECTOR]]
        sys.exit("fm1t: final read DIFFERS in sectors " + " ".join(f"{a:#07x}" for a in bad))


BR35_SIZE = 0x200000
BR35_WMIN, BR35_WEND = 0x1000, 0xF7000
UFW_FLASH_OFF = 0x400      # firmware-candidate.ufw: flash image from 0 starts here


def br35_image(path):
    """Flash image of [0, 0xF7000) from a .ufw (ufw[0x400:0x400+0xF7000], already
    chip-key scrambled by the SDK) or from a raw 0xF7000-byte image."""
    raw = open(path, "rb").read()
    if len(raw) == BR35_WEND:
        return raw
    if path.lower().endswith(".ufw") and len(raw) >= UFW_FLASH_OFF + BR35_WEND:
        return raw[UFW_FLASH_OFF:UFW_FLASH_OFF + BR35_WEND]
    sys.exit(f"fm1t: {path}: expected a .ufw or a {BR35_WEND:#x}-byte image, got {len(raw)} bytes")


def br35_check(s):
    ensure_uboot(s)
    reply = request(s, "info")
    print(reply)
    f = dict(kv.split("=") for kv in reply.split()[1:]) if reply.startswith("OK") else {}
    if f.get("key") != "B165" or f.get("id") != "856015":
        sys.exit("fm1t: not the BR35 badge (key B165 / flash 856015); aborting")


def cmd_br35_write(s, args):
    """Write firmware [0x1000, 0xF7000) to a BR35 badge: a fresh full read is
    saved as a backup first, then only differing sectors are written (sector 0,
    the header, is never touched), then a full read-back."""
    img = br35_image(args.image)
    br35_check(s)
    print("reading full flash ...")
    now = read_flash(s, 0, BR35_SIZE)
    again = read_flash(s, 0, BR35_SIZE)
    if again != now:
        sys.exit("fm1t: two full reads differ; check the wiring and retry")
    bk = args.backup or time.strftime("bg02-backup-%Y%m%d-%H%M%S.bin")
    with open(bk, "wb") as f:
        f.write(now)
    print(f"backup saved: {bk} (crc32 {zlib.crc32(now) & 0xFFFFFFFF:08X})")
    if args.ref:
        ref = open(args.ref, "rb").read()
        bad = [a for a in range(0, min(len(ref), BR35_SIZE), SECTOR) if now[a:a + SECTOR] != ref[a:a + SECTOR]]
        if bad:
            print("note: live flash differs from --ref in " + " ".join(f"{a:#07x}" for a in bad[:20]))
            if any(a < BR35_WEND for a in bad) and not args.force:
                sys.exit("fm1t: app area differs from --ref; pass --force to write anyway")
    if img[:0x40] != now[:0x40]:
        print("note: the image's flash header differs from the badge's (2026-12 lot badges are laid "
              "out for 2 MiB); the badge keeps its own header sector")
        if not args.allow_header_diff:
            sys.exit("fm1t: add --allow-header-diff to write anyway")
    diff = [a for a in range(BR35_WMIN, BR35_WEND, SECTOR) if img[a:a + SECTOR] != now[a:a + SECTOR]]
    print(f"{len(diff)} sectors to write")
    if not args.write:
        print("dry run: nothing written (add --write)")
        return
    t0 = time.time()
    for i, a in enumerate(diff):
        reply = write_sector(s, a, img[a:a + SECTOR])
        print(f"\r  {i + 1}/{len(diff)} {a:#07x}: {reply}   ", end="", flush=True)
        if reply != "OK":
            print()
            sys.exit("fm1t: sector write failed; badge stays in UBOOT, re-run to retry")
    print(f"\nwritten in {time.time() - t0:.1f} s; final full read ...")
    final = read_flash(s, 0, BR35_SIZE)
    expect = now[:BR35_WMIN] + img[BR35_WMIN:] + now[BR35_WEND:]
    if final == expect:
        print("final read EQUALS the expected image")
    else:
        bad = [a for a in range(0, BR35_SIZE, SECTOR) if final[a:a + SECTOR] != expect[a:a + SECTOR]]
        sys.exit("fm1t: final read DIFFERS in " + " ".join(f"{a:#07x}" for a in bad))
    if args.run:
        print(request(s, "runapp"))


BR35_DMIN, BR35_DEND = 0x126000, 0x1F7000


def cmd_br35_data(s, args):
    """Write a data blob into the BR35 MODE area [0x126000, 0x1F7000): only the
    4 KiB sectors whose content changes, then read the range back."""
    blob = open(args.blob, "rb").read()
    a0 = args.addr
    n = (len(blob) + SECTOR - 1) // SECTOR * SECTOR
    if a0 % SECTOR or a0 < BR35_DMIN or a0 + n > BR35_DEND:
        sys.exit(f"fm1t: blob {len(blob)} B at {a0:#x} is outside MODE {BR35_DMIN:#x}-{BR35_DEND:#x}")
    br35_check(s)
    now = read_flash(s, a0, n, progress=False)
    img = blob + now[len(blob):n]          # keep the tail of the last sector
    diff = [o for o in range(0, n, SECTOR) if img[o:o + SECTOR] != now[o:o + SECTOR]]
    print(f"data {len(blob)} B at {a0:#x}: {len(diff)} of {n // SECTOR} sectors to write")
    if not args.write:
        print("dry run (add --write)")
        return
    t0 = time.time()
    for i, o in enumerate(diff):
        reply = write_sector(s, a0 + o, img[o:o + SECTOR])
        print(f"\r  {i + 1}/{len(diff)} {a0 + o:#07x}: {reply}   ", end="", flush=True)
        if reply != "OK":
            print()
            sys.exit("fm1t: sector write failed")
    back = read_flash(s, a0, n, progress=False)
    print(f"\nwritten in {time.time() - t0:.1f} s; read-back {'EQUALS' if back == img else 'DIFFERS'}")
    if back != img:
        sys.exit(1)


def write_sector(s, a, sec):
    s.reset_input_buffer()
    s.write(f"wsec {a:#x} {zlib.crc32(sec) & 0xFFFFFFFF:08X}\n".encode() + sec)
    s.timeout = 20
    return s.readline().decode(errors="replace").strip()


def cmd_selftest_write(s, args):
    """Rewrite one application sector with the bytes it already holds, to prove
    erase/write/verify end to end without changing the flash contents."""
    a = args.sector
    if a < WRITE_MIN or a >= APP_END or a % SECTOR:
        sys.exit(f"fm1t: sector must be 4 KiB aligned in [{WRITE_MIN:#x}, {APP_END:#x})")
    ref = open(args.ref, "rb").read()
    if len(ref) != FLASH_SIZE:
        sys.exit("fm1t: --ref must be a 1 MiB dump")

    ensure_uboot(s)
    reply = request(s, "info")
    print(reply)
    if reply != "OK key=980F type=3 id=856014":
        sys.exit("fm1t: chip key / flash id mismatch; aborting")

    print("reading full flash ...")
    before = read_flash(s, 0, FLASH_SIZE)
    if before[:APP_END] != ref[:APP_END]:
        sys.exit("fm1t: application area differs from --ref; not writing")
    sec = before[a:a + SECTOR]
    print(f"application area equals --ref; sector {a:#07x} sha256 {hashlib.sha256(sec).hexdigest()[:16]}...")

    if not args.write:
        print("dry run: nothing written (add --write to rewrite this sector with its own bytes)")
        return

    for attempt in range(1, 4):
        reply = write_sector(s, a, sec)
        print(f"sector {a:#07x} attempt {attempt}: {reply or 'no reply'}")
        if reply == "OK":
            break
    else:
        sys.exit("fm1t: sector rewrite failed; the FM-1 stays in UBOOT. Restore with "
                 "`fm1t.py write --package FM-1_v15.fwsc --ref <this dump> --write`")

    print("final full read ...")
    after = read_flash(s, 0, FLASH_SIZE)
    if after == before:
        print("final full read EQUALS the pre-write image: erase/write/verify works")
    else:
        bad = [x for x in range(0, FLASH_SIZE, SECTOR) if after[x:x + SECTOR] != before[x:x + SECTOR]]
        sys.exit("fm1t: final read DIFFERS in sectors " + " ".join(f"{x:#07x}" for x in bad))


def span(text):
    a, _, b = text.partition(":")
    return int(a, 0), int(b, 0)


def mem_write(s, addr, data):
    for off in range(0, len(data), 4096):
        chunk = data[off:off + 4096]
        s.reset_input_buffer()
        s.write(f"memw {addr + off:#x} {len(chunk)} {zlib.crc32(chunk) & 0xFFFFFFFF:08X}\n".encode()
                + chunk)
        s.timeout = 20
        reply = s.readline().decode(errors="replace").strip()
        if reply != "OK":
            sys.exit(f"fm1t: memw {addr + off:#x}: {reply or 'no reply'}")


def mem_read(s, addr, length):
    out = bytearray()
    for off in range(0, length, 4096):
        n = min(4096, length - off)
        reply = request(s, f"memr {addr + off:#x} {n}", timeout=20)
        if reply != f"DATA {n}":
            sys.exit(f"fm1t: memr {addr + off:#x}: {reply}")
        s.timeout = 10
        data = s.read(n)
        end = s.readline().decode(errors="replace").strip()
        if len(data) != n or end != f"END {zlib.crc32(data) & 0xFFFFFFFF:08X}":
            sys.exit(f"fm1t: memr {addr + off:#x}: transfer check failed ({end})")
        out += data
    return bytes(out)


def cmd_ramrun(s, args):
    """Load a RAM image through the ROM UBOOT1.00 and call it (no loader, no
    flash access)."""
    ensure_uboot(s)
    if status(s).get("loader_running") == "1":
        sys.exit("fm1t: the flash loader is running (it occupies 0x1C02000); RAM-run needs a "
                 "fresh ROM UBOOT session. Reset the FM-1 into UBOOT again first.")
    img = open(args.image, "rb").read()
    for a, n in args.clear:
        mem_write(s, a, bytes(n))
    for a, v in args.poke:
        mem_write(s, a, (v & 0xFFFFFFFF).to_bytes(4, "little"))
    mem_write(s, args.addr, img)
    back = mem_read(s, args.addr, len(img))
    print(f"loaded {len(img)} B at {args.addr:#x}; read-back {'OK' if back == img else 'MISMATCH'}")
    if back != img:
        sys.exit("fm1t: image read-back mismatch; not jumping")
    reply = request(s, f"jump {args.addr:#x} {args.arg:#x}", timeout=20)
    print(f"jump({args.addr:#x}, arg={args.arg:#06x}): {reply}")
    if not reply.startswith("OK"):
        sys.exit(1)
    for a, n in args.read:
        data = mem_read(s, a, n)
        for off in range(0, n, 16):
            print(f"  {a + off:08x}: {data[off:off + 16].hex(' ')}")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="data port (default: probe /dev/cu.usbmodem*)")
    ap.add_argument("--chip", choices=["wl82", "br35"], default="wl82",
                    help="target chip: wl82 = M-VAVE FM-1, br35 = BG02 badge (AC707N)")
    ap.add_argument("--loader", default=os.environ.get("FM1T_LOADER"),
                    help="wl82loader.bin / br35loader.bin from jl-uboot-tool, uploaded to the "
                         "transporter's RAM when missing (default: $FM1T_LOADER)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("status")
    sub.add_parser("uboot")
    sub.add_parser("rekey")
    sub.add_parser("runapp")
    sub.add_parser("info")
    d = sub.add_parser("dump")
    d.add_argument("out")
    d.add_argument("--addr", type=lambda x: int(x, 0), default=0)
    d.add_argument("--len", type=lambda x: int(x, 0), default=None,
                   help="bytes to read (default: whole flash of --chip)")
    d.add_argument("--compare", help="reference image to compare against")
    w = sub.add_parser("write")
    w.add_argument("--package", required=True, help=".fwsc whose flash image is written")
    w.add_argument("--ref", required=True, help="earlier full dump; a fresh read must equal it")
    w.add_argument("--write", action="store_true", help="actually write (default: dry run)")
    t = sub.add_parser("selftest-write")
    t.add_argument("--ref", required=True, help="earlier full dump; the app area must equal it")
    t.add_argument("--sector", type=lambda x: int(x, 0), required=True)
    t.add_argument("--write", action="store_true", help="actually rewrite (default: dry run)")
    b = sub.add_parser("br35-write")
    b.add_argument("image", help="firmware-candidate.ufw, or a raw image of flash [0, 0xF7000)")
    b.add_argument("--backup", help="where to save the pre-write full read "
                                    "(default bg02-backup-<time>.bin)")
    b.add_argument("--ref", help="optional earlier dump of this badge; the app area must equal it")
    b.add_argument("--write", action="store_true", help="actually write (default: dry run)")
    b.add_argument("--force", action="store_true", help="write even if the flash differs from --ref")
    b.add_argument("--allow-header-diff", action="store_true",
                   help="write even if the image's header differs from the badge's")
    b.add_argument("--run", action="store_true", help="RUN_APP after a verified write")
    bd = sub.add_parser("br35-data")
    bd.add_argument("blob")
    bd.add_argument("--addr", type=lambda x: int(x, 0), default=0x126000)
    bd.add_argument("--write", action="store_true")
    r = sub.add_parser("ramrun")
    r.add_argument("image")
    r.add_argument("--addr", type=lambda x: int(x, 0), default=0x1C02000)
    r.add_argument("--arg", type=lambda x: int(x, 0), default=0)
    r.add_argument("--clear", type=span, action="append", default=[])
    r.add_argument("--poke", type=span, action="append", default=[])
    r.add_argument("--read", type=span, action="append", default=[])
    args = ap.parse_args()

    if args.cmd == "dump" and args.len is None:
        args.len = BR35_SIZE if args.chip == "br35" else FLASH_SIZE
    s = find_port(args.port)
    have_loader = False
    if args.cmd not in ("rekey",):
        reply = request(s, f"chip {args.chip}")
        have_loader = "loader=1" in reply
        if not reply.startswith("OK"):
            sys.exit(f"fm1t: {reply} (the loader of the other chip is running; "
                     "`runapp` or power-cycle the target first)")
    global CHIP
    CHIP = args.chip
    if args.loader and args.cmd != "rekey" and not have_loader:
        # `ldr` is answered at once even while the transporter keys (`status`
        # is not), and the BR35 ROM needs the loader the moment it attaches.
        upload_loader(s, args.loader, args.chip)
    {"status": cmd_status, "uboot": cmd_uboot, "rekey": cmd_rekey, "runapp": cmd_runapp, "info": cmd_info, "dump": cmd_dump, "write": cmd_write,
     "selftest-write": cmd_selftest_write, "ramrun": cmd_ramrun, "br35-write": cmd_br35_write, "br35-data": cmd_br35_data}[args.cmd](s, args)


if __name__ == "__main__":
    main()
