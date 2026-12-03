#!/usr/bin/env python3
"""
PC side sender for swc1 flashwr (flash writer on scratch RAM).

  python3 flashwr_send.py PORT IMAGE [--baud 115200] [--load flashwr.hex]

IMAGE : .hex  -> od -An -tx4 -w4 -v format (one 32bit word per line, as made by cmpl.sh)
        other -> raw binary (.bin), padded with 0xff to a multiple of 4 bytes
--load: before writing, load flashwr.hex into scratch RAM (0x03000000) with the
        UART monitor 'w' command and start it with 'g'.
        Without --load, flashwr must already be running (prints FLASHWR READY).

Requires pyserial (pip install pyserial).
"""
import argparse
import sys
import time

CHUNK_WORDS = 64            # must match flashwr.c
SCRATCH_ADR = 0x03000000
MASK = 0xffffffff


def load_image(path):
    """returns (length_in_bytes, list_of_words)"""
    if path.lower().endswith(".hex"):
        words = []
        with open(path) as f:
            for tok in f.read().split():
                if len(tok) != 8:
                    raise ValueError(f"{path}: bad word '{tok}'")
                words.append(int(tok, 16))
        return len(words) * 4, words
    with open(path, "rb") as f:
        data = f.read()
    length = len(data)
    data += b"\xff" * (-len(data) % 4)
    words = [int.from_bytes(data[i:i + 4], "little") for i in range(0, len(data), 4)]
    return length, words


def record(words):
    """'<w0> <w1> ... <sum>;' (sum = w0 + ... mod 2^32)"""
    s = sum(words) & MASK
    return (" ".join(f"{w:08x}" for w in words) + f" {s:08x};").encode("ascii")


def length_record(length):
    return record([length])


def chunks(words):
    for i in range(0, len(words), CHUNK_WORDS):
        yield i, words[i:i + CHUNK_WORDS]


class Link:
    def __init__(self, port, baud):
        import serial
        self.ser = serial.Serial(port, baud, timeout=0.1)

    def write(self, b):
        self.ser.write(b)
        self.ser.flush()

    def read_char(self, timeout):
        end = time.time() + timeout
        while time.time() < end:
            c = self.ser.read(1)
            if c:
                return c.decode("latin-1")
        raise TimeoutError("no response from swc1")

    def read_resp(self, timeout):
        """next response char, skipping CR / LF / spaces left from text lines"""
        while True:
            c = self.read_char(timeout)
            if c not in "\r\n ":
                return c

    def wait_for(self, text, timeout):
        buf = ""
        end = time.time() + timeout
        while time.time() < end:
            c = self.ser.read(1)
            if c:
                buf += c.decode("latin-1")
                if text in buf:
                    return buf
        raise TimeoutError(f"'{text}' not received (got {buf[-80:]!r})")

    def write_paced(self, b, pace_ms, piece=9):
        """send b; with pace_ms > 0, sleep pace_ms after every piece bytes"""
        if pace_ms <= 0:
            self.write(b)
            return
        for i in range(0, len(b), piece):
            self.write(b[i:i + piece])
            time.sleep(pace_ms / 1000.0)

    def read_line(self, timeout):
        return self.wait_for("\n", timeout).strip()

    def drain(self, quiet=0.3):
        self.ser.reset_input_buffer()
        time.sleep(quiet)
        self.ser.reset_input_buffer()


def load_writer(link, hexfile):
    """load flashwr into scratch RAM with monitor 'w' and run it with 'g'."""
    _, words = load_image(hexfile)
    print(f"loading {hexfile} ({len(words) * 4} bytes) to {SCRATCH_ADR:08x} ...")
    link.write(b"\x03")                         # quit any monitor command
    time.sleep(0.2)
    link.drain()
    link.write(f"w{SCRATCH_ADR:08x} ".encode())
    for i in range(0, len(words), 8):           # monitor echoes: pace it a little
        link.write((" ".join(f"{w:08x}" for w in words[i:i + 8]) + " ").encode())
        time.sleep(0.01)
    time.sleep(0.2)
    link.write(b"\x03")
    time.sleep(0.2)
    link.drain()
    link.write(f"g{SCRATCH_ADR:08x}".encode())


REASON = {"o": "rx overrun", "w": "short word", "f": "too many words",
          "n": "word count mismatch", "s": "checksum mismatch", "a": "address mismatch"}


def diff_summary(sent, got, limit=6):
    """describe how the received text differs from what was sent"""
    import difflib
    ops = [op for op in difflib.SequenceMatcher(None, sent, got, autojunk=False).get_opcodes()
           if op[0] != "equal"]
    out = []
    for tag, i1, i2, j1, j2 in ops[:limit]:
        if tag == "delete":
            out.append(f"lost {sent[i1:i2]!r}@{i1}")
        elif tag == "insert":
            out.append(f"extra {got[j1:j2]!r}@{i1}")
        else:
            out.append(f"{sent[i1:i2]!r}->{got[j1:j2]!r}@{i1}")
    if len(ops) > limit:
        out.append(f"... {len(ops)} diffs")
    return ", ".join(out) if out else "same"


def read_reject(link):
    """read the rest of "R<reason> <a> <b>" and the "=<received>" line"""
    try:
        line = link.read_line(1.0)
        raw = link.read_line(1.0)
    except TimeoutError:
        return "?", 0, 0, ""
    parts = line.split()
    if len(parts) != 3:
        return line, 0, 0, raw
    return parts[0], int(parts[1], 16), int(parts[2], 16), raw[1:] if raw.startswith("=") else raw


def send(link, length, words, stop_on_verify=True, pace_ms=0, piece=9):
    banner = link.wait_for("FLASHWR READY", 5.0)
    for line in banner.splitlines():
        if line.startswith("BENCH"):
            print(line.strip())

    # length + erase
    for retry in range(5):
        rec = length_record(length)
        link.write_paced(rec, pace_ms, piece)
        c = link.read_resp(2.0)
        if c == "L":
            break
        if c == "X":
            raise RuntimeError(f"length {length:#x} rejected by swc1")
        if c == "R":
            reason, a, b, raw = read_reject(link)
            print(f"  length record resend : {REASON.get(reason, reason)} "
                  f"[{diff_summary(rec.decode(), raw)}]")
        else:
            raise RuntimeError(f"unexpected '{c}' (expected 'L')")
    else:
        raise RuntimeError("length record not accepted")
    link.wait_for("\n", 1.0)

    nsect = (length + 4095) // 4096
    print(f"length {length} bytes ({len(words)} words), erasing {nsect} sector(s)")
    for s in range(nsect):
        c = link.read_resp(3.0)                 # sector erase max ~400ms
        if c != "e":
            raise RuntimeError(f"unexpected '{c}' while erasing")
        print(f"\r  erase {s + 1}/{nsect}", end="", flush=True)
    print()
    c = link.read_resp(2.0)
    if c != "G":
        raise RuntimeError(f"unexpected '{c}' (expected 'G')")

    # data : "<adr> <w0> ... <sum>;"  (adr = byte address in flash)
    t0 = time.time()
    verify_err = []
    i = 0
    fails = 0
    resends = 0
    while i < len(words):
        ws = words[i:i + CHUNK_WORDS]
        rec = record([i * 4] + ws)
        link.write_paced(rec, pace_ms, piece)
        c = link.read_resp(5.0)
        if c == "R":
            reason, a, b, raw = read_reject(link)
            resends += 1
            if reason == "a":
                print(f"\n  resync : swc1 expects {a:#08x} (sent {b:#08x})")
                i = a // 4
                continue
            fails += 1
            print(f"\n  resend @ {i * 4:#08x} : {REASON.get(reason, reason)}, "
                  f"got {b} of {len(rec)} chars [{diff_summary(rec.decode(), raw)}]")
            if fails >= 10:
                raise RuntimeError(f"record @ {i * 4:#x} failed 10 times")
            continue
        fails = 0
        if c == "!":
            verify_err.append(i * 4)
            print(f"\n  VERIFY ERROR @ {i * 4:#08x}-{(i + len(ws)) * 4 - 1:#08x}")
            if stop_on_verify:
                raise RuntimeError("verify error (use --ignore-verify to continue)")
        elif c != ".":
            raise RuntimeError(f"unexpected '{c}'")
        i += len(ws)
        print(f"\r  write {i * 4:#08x}/{len(words) * 4:#08x}  sector {(i * 4 - 1) >> 12}",
              end="", flush=True)
    print()
    link.wait_for("DONE", 2.0)
    print(f"done : {length} bytes in {time.time() - t0:.1f} s, {resends} resend(s)"
          + (f", {len(verify_err)} verify error(s)" if verify_err else ""))
    return not verify_err


def main():
    ap = argparse.ArgumentParser(description="swc1 flash writer sender")
    ap.add_argument("port", help="serial port (COM3, /dev/ttyUSB1, ...)")
    ap.add_argument("image", help="image to write (.hex = od -tx4 format, else binary)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--load", metavar="FLASHWR_HEX",
                    help="load and start flashwr.hex via the monitor first")
    ap.add_argument("--ignore-verify", action="store_true",
                    help="continue on verify error")
    ap.add_argument("--pace", type=float, default=0, metavar="MS",
                    help="wait MS milliseconds after every PIECE chars sent (slow down for rx overrun)")
    ap.add_argument("--piece", type=int, default=9, metavar="N",
                    help="chars sent back-to-back between --pace waits (default 9 = one word)")
    args = ap.parse_args()

    length, words = load_image(args.image)
    if length == 0:
        sys.exit("empty image")

    link = Link(args.port, args.baud)
    if args.load:
        load_writer(link, args.load)
    ok = send(link, length, words, stop_on_verify=not args.ignore_verify,
              pace_ms=args.pace, piece=max(1, args.piece))
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
