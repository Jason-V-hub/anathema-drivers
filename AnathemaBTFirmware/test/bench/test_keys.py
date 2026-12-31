#!/usr/bin/env python3
"""test_keys.py: the bench as QEMU sees it. By default Read and Write_Stored_Link_Key are answered as by the real RTL8761BU, with DIR/no-stored-keys refused as by rootcanal.
Needs bwrap, and rootcanal, py and site beside air.sh or in the folder BENCH names. AIR = another air.sh (proof that an old one fails)."""
import os, pathlib, signal, socket, subprocess, sys, tempfile, time
H = pathlib.Path(__file__).resolve().parent; AIR = os.environ.get("AIR", str(H / "air.sh"))
if not (pathlib.Path(os.environ.get("BENCH", H)) / "rootcanal").exists(): sys.exit("NOT RUN: no rootcanal beside air.sh and none in BENCH")
def ask(files):
    with tempfile.TemporaryDirectory() as d:
        for f in files: open(f"{d}/{f}", "w").close()
        p = subprocess.Popen(["bash", AIR, d], env=os.environ | {"PEERS": ""}, stdout=subprocess.DEVNULL, start_new_session=True)
        try:
            s = socket.socket(socket.AF_UNIX); s.settimeout(10); end = time.time() + 30
            while True:
                try: s.connect(d + "/hci.sock"); break
                except OSError:
                    if time.time() > end or p.poll() is not None: raise
                    time.sleep(.1)
            f = s.makefile("rb"); r = {}
            for name, op, par in (("reset", 0x0c03, b""), ("read, first thing after a reset", 0x0c0d, bytes(6) + b"\1"), ("mask", 0x1002, b""), ("write", 0x0c11, b"\1" + bytes(22)), ("delete", 0x0c12, bytes(6) + b"\1"), ("version", 0x1001, b"")):
                s.sendall(b"\1" + op.to_bytes(2, "little") + bytes([len(par)]) + par)
                while True:   # H4: only events come here, nothing is connected
                    k, code, n = f.read(3); assert k == 4; b = f.read(n)
                    if code == 0x0e and b[1:3] == op.to_bytes(2, "little"): r[name] = b[3:]; break
                    if code == 0x0f and b[2:4] == op.to_bytes(2, "little"): r[name] = b[:1]; break
            s.close(); return r
        finally: os.killpg(p.pid, signal.SIGTERM); p.wait()
bad = 0
def check(what, ok):
    global bad; bad += not ok; print("ok " if ok else "BAD", what)
n = ask([]); o = ask(["no-stored-keys"])
check("default: read answers 00, room for 7, none stored", n["read, first thing after a reset"] == b"\0\7\0\0\0")
check("default: write and delete answer 00", n["write"][0] == 0 and n["delete"][0] == 0)
check("default: mask octet 6 has all three", n["mask"][7] & 0xe0 == 0xe0)
check("switch: read and write refused with 01", all(o[k][0] == 1 for k in ("read, first thing after a reset", "write")))
check("switch: mask octet 6 has neither of them", o["mask"][7] & 0x60 == 0)
check("the rest of the mask is the same in both", n["mask"][:7] + n["mask"][8:] == o["mask"][:7] + o["mask"][8:] and (n["mask"][7] ^ o["mask"][7]) == 0x60)
check("other commands go through in both", n["version"][0] == o["version"][0] == n["reset"][0] == 0)
sys.exit(1 if bad else 0)
