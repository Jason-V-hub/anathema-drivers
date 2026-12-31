"""air.py DIR: the air side of a simulated USB Bluetooth adapter (QEMU's usb-btfw,air=...). TEST TOOL, never shipped.
Runs in a network of its own (air.sh): rootcanal (Apache-2.0) is the controller and the radio, Bumble (Apache-2.0) plays the devices around.
DIR/hci.sock   QEMU connects here, H4; every packet goes to DIR/hci.btsnoop and, by name, to DIR/hci.log
DIR/ctl.sock   one command a line, one JSON answer: stat | type WHO TEXT | move WHO X Y | click WHO | wire (names and counts on the wire) | drop WHO | off WHO
The controller is STRICT by default, like a real one: a scan under a random address nobody set since the last reset is refused (0x12). Files in DIR change that at once and stand in every result:
lenient = LENIENT, against the specification, hides the fault; like-ub500 = as the real RTL8761BU (measured 2026-12-29, lescan.py): takes such a scan; extra, extra-after, extra-scan, extra-first, extra-first-after = the bench sets the address at that moment, the PC sees the answer. strictcheck.py proves which one it is.
no-stored-keys = refuses Read and Write_Stored_Link_Key (0c0d, 0c11), as rootcanal does by itself; without it they are answered as the real RTL8761BU answers.
WHO: lekbd lemouse kbd phones. What the headphones hear: DIR/phones.sbc
"""
import shutil, asyncio, collections, json, logging, os, subprocess, sys, time
from bumble import core, a2dp, avdtp, gatt, hci, hid, sdp
from bumble.core import AdvertisingData, UUID, DeviceClass
from bumble.device import Device, DeviceConfiguration, AdvertisingType
from bumble.pairing import PairingConfig, PairingDelegate
from bumble.snoop import BtSnooper, Snooper
from bumble.transport import open_transport
D = sys.argv[1]; T0 = time.time(); PORT = 6402
logging.basicConfig(filename=D + "/bumble.log", level=os.environ.get("LEVEL", "WARNING"), format="%(relativeCreated)d %(name)s %(message)s")
LOG = open(D + "/air.log", "a", buffering=1)
BENCH = os.path.dirname(os.path.abspath(__file__))
def on(f): return os.path.exists(D + '/' + f)
STORED = {b"\1\x0d\x0c": b"\0\7\0\0\0", b"\1\x11\x0c": b"\0\0"}   # status, then: room and keys read; keys written
EXTRA = {"extra": b"\1\x0b\x20", "extra-scan": b"\1\x0c\x20"}      # before this command of the PC; extra-after: behind 200b; extra-first: before the first command after a reset; extra-first-after: behind that
def extra(): return next((x for x in (*EXTRA, "extra-after", "extra-first", "extra-first-after") if on(x)), None)
def mode(): return ("LENIENT" if on("lenient") else "takes a scan without an address, like the real RTL8761BU" if on("like-ub500") else "strict+AS-PUBLIC" if on("as-public") else "strict+" + extra().upper() if extra() else "strict") + ("+NO-STORED-KEYS" if on("no-stored-keys") else "")
ADDR = b"\1\x05\x20\6\x11\x22\x33\x44\x55\xc6"
def say(*a): print("%.2f" % (time.time() - T0), *a, file=LOG)
KEYMAP = hid.DEFAULT_REPORT_MAP[:hid.DEFAULT_REPORT_MAP.index(b"\xc0") + 1]
MOUSEMAP = bytes.fromhex("05010902a1010901a10085020509190129031500250195037501810295017505810105010930093109381581257f750895038106c0c0")     # report 2: 3 buttons, x, y (8 bits each)
KEYS = {c: (0, 4 + n) for n, c in enumerate("abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\b\t ")}
KEYS |= {c.upper(): (2, k) for c, (_, k) in list(KEYS.items()) if c.isalpha()} | {"-": (0, 0x2d), ".": (0, 0x37), ",": (0, 0x36), "/": (0, 0x38)}

class Delegate(PairingDelegate):
    def __init__(self, who, io): super().__init__(io); self.who = who
    async def accept(self): say(self.who, "pairing asked for: yes"); return True
    async def get_number(self):
        say(self.who, "asks for the code to be typed"); self.code = asyncio.get_running_loop().create_future(); n = await asyncio.wait_for(self.code, 60); say(self.who, "code typed", "%06d" % n); return n
    async def confirm(self, auto=False): say(self.who, "confirm: yes"); return True
    async def compare_numbers(self, number, digits): say(self.who, f"same number? {number:0{digits}} yes"); return True
    async def display_number(self, number, digits): say(self.who, f"shows {number:0{digits}}"); self.shown = f"{number:0{digits}}"

class Peer:
    name = cod = None; le = False
    def __init__(self, who): self.who, self.con, self.paired, self.encrypted, self.sent = who, None, 0, False, 0
    async def start(self, n):
        self.t = await open_transport(f"tcp-client:127.0.0.1:{PORT}")
        c = DeviceConfiguration(name=self.name, class_of_device=self.cod or 0, classic_enabled=not self.le, le_enabled=self.le, address=hci.Address(f"C{n}:22:33:44:55:66", hci.Address.RANDOM_DEVICE_ADDRESS))
        c.irk = bytes([n] * 16)
        kf = D + f'/keys-{self.who}.json'; self.old = os.path.exists(BENCH + f'/keys-{self.who}.json')
        if self.old: shutil.copy(BENCH + f'/keys-{self.who}.json', kf)
        c.keystore = 'JsonKeyStore:' + kf
        self.d = Device.from_config_with_hci(c, self.t.source, self.t.sink)
        self.g = Delegate(self.who, PairingDelegate.IoCapability.NO_OUTPUT_NO_INPUT)
        self.d.pairing_config_factory = lambda con: PairingConfig(sc=True, mitm=False, bonding=True, delegate=self.g, identity_address_type=hci.Address.RANDOM_DEVICE_ADDRESS if self.le else None)
        self.d.on("connection", self.connected); self.setup(); await self.d.power_on(); await self.visible()
        say(self.who, "on air as", self.name, self.d.random_address if self.le else self.d.public_address)
    async def visible(self):
        if self.le: await self.d.start_advertising(advertising_type=AdvertisingType.UNDIRECTED_CONNECTABLE_SCANNABLE, auto_restart=True)
        else: await self.d.set_discoverable(True); await self.d.set_connectable(True)
    def connected(self, con):
        self.con = con; self.host = con.peer_address; say(self.who, "connected by", con.peer_address)
        if not self.le: asyncio.ensure_future(self.d.send_command(hci.HCI_Write_Link_Supervision_Timeout_Command(handle=con.handle, link_supervision_timeout=48000)))
        def gone(r): self.con = None; self.encrypted = False; say(self.who, "disconnected, reason", r)
        def enc(*a): self.encrypted = bool(con.encryption); say(self.who, "encryption", con.encryption)
        def paired(*a): self.paired += 1; say(self.who, "PAIRED")
        con.on("disconnection", gone); con.on("connection_encryption_change", enc); con.on("pairing", paired); con.on("classic_pairing", paired)
        con.on("pairing_failure", lambda *a: say(self.who, "pairing failed", a)); con.on("classic_pairing_failure", lambda *a: say(self.who, "pairing failed", a))
    def stat(self): return {"connected": bool(self.con), "paired": self.paired, "encrypted": self.encrypted, "reports": self.sent}

class LeHid(Peer):
    le = True
    def setup(self):
        C, P = gatt.Characteristic, gatt.Characteristic.Properties; RE = C.READABLE | C.READ_REQUIRES_ENCRYPTION
        def rep(n, kind, size, props, perm): return C(gatt.GATT_REPORT_CHARACTERISTIC, props, perm, bytes(size), [gatt.Descriptor(gatt.GATT_REPORT_REFERENCE_DESCRIPTOR, gatt.Descriptor.READABLE, bytes([n, kind]))])
        self.inp = rep(self.rid, 1, self.size, P.READ | P.NOTIFY, RE)
        rs = [self.inp] + ([rep(1, 2, 1, P.READ | P.WRITE | P.WRITE_WITHOUT_RESPONSE, RE | C.WRITEABLE)] if self.rid == 1 else [])
        self.d.add_services([
            gatt.Service(gatt.GATT_DEVICE_INFORMATION_SERVICE, [C(gatt.GATT_MANUFACTURER_NAME_STRING_CHARACTERISTIC, P.READ, C.READABLE, b"Bench"), C(gatt.GATT_PNP_ID_CHARACTERISTIC, P.READ, C.READABLE, bytes.fromhex("01ffff01000100"))]),
            gatt.Service(gatt.GATT_HUMAN_INTERFACE_DEVICE_SERVICE, [
                C(gatt.GATT_PROTOCOL_MODE_CHARACTERISTIC, P.READ | P.WRITE_WITHOUT_RESPONSE, C.READABLE | C.WRITEABLE, b"\1"),
                C(gatt.GATT_HID_INFORMATION_CHARACTERISTIC, P.READ, C.READABLE, b"\x11\1\0\3"),
                C(gatt.GATT_HID_CONTROL_POINT_CHARACTERISTIC, P.WRITE_WITHOUT_RESPONSE, C.WRITEABLE, b"\0"),
                C(gatt.GATT_REPORT_MAP_CHARACTERISTIC, P.READ, RE, self.map), *rs]),
            gatt.Service(gatt.GATT_BATTERY_SERVICE, [C(gatt.GATT_BATTERY_LEVEL_CHARACTERISTIC, P.READ | P.NOTIFY, C.READABLE, b"\x5a")])])
        self.d.advertising_data = bytes(AdvertisingData([(AdvertisingData.FLAGS, b"\5"), (AdvertisingData.INCOMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS, b"\x12\x18"),
            (AdvertisingData.APPEARANCE, bytes([self.look, 3])), (AdvertisingData.COMPLETE_LOCAL_NAME, self.name.encode())]))
    async def report(self, b):
        self.sent += 1; await self.d.notify_subscribers(self.inp, b, force=bool(self.old or self.paired))   # a real bonded device remembers the subscription
class LeKeyboard(LeHid): name, map, rid, size, look = "Bench LE Keyboard", KEYMAP, 1, 8, 0xc1
class LeMouse(LeHid): name, map, rid, size, look = "Bench LE Mouse", MOUSEMAP, 2, 4, 0xc2

class Keyboard(Peer):
    name, cod = "Bench Keyboard", 0x002540
    def setup(self):
        class G(hid.Device.Delegate):
            def get_report(s, kind, rid): return bytes(8)
            def set_report(s, kind, data): pass
        self.h = hid.Device(self.d, delegate=G()); self.h.on("connection", lambda: say(self.who, "HID channels open"))
        self.d.sdp_service_records = {0x10002: hid.DeviceSdpRecord(service_record_handle=0x10002, report_map=KEYMAP, device_subclass=0x40, service_name=b"Bench Keyboard").to_service_attributes()}
        for a in self.d.sdp_service_records[0x10002]:      # Bumble 5020365 writes the descriptor's type with 16 bits; the HID profile and every host want 8
            if a.id == hid.AttributeId.DESCRIPTOR_LIST: a.value = sdp.DataElement.sequence([sdp.DataElement.sequence([sdp.DataElement.unsigned_integer_8(0x22), sdp.DataElement.text_string(KEYMAP)])])
    async def report(self, b): self.sent += 1; self.h.send_interrupt_data(b"\1" + b)

class Phones(Peer):
    name, cod = "Bench Headphones", 0x240418
    def setup(self):
        self.packets = self.bytes = self.frames = self.lost = 0; self.seq = None; self.state = "idle"; self.config = None; self.f = open(D + "/phones.sbc", "ab", buffering=0)
        self.d.sdp_service_records = {0x10001: a2dp.make_audio_sink_service_sdp_records(0x10001)}
        self.l = avdtp.Listener.for_device(self.d); self.l.on("connection", self.stream)
    def stream(self, p):
        S = a2dp.SbcMediaCodecInformation; F = S.SamplingFrequency
        k = p.add_sink(avdtp.MediaCodecCapabilities(media_type=avdtp.AVDTP_AUDIO_MEDIA_TYPE, media_codec_type=a2dp.A2DP_SBC_CODEC_TYPE, media_codec_information=S(sampling_frequency=F.SF_44100 | F.SF_48000,
            channel_mode=S.ChannelMode(15), block_length=S.BlockLength(15), subbands=S.Subbands(3), allocation_method=S.AllocationMethod(3), minimum_bitpool_value=2, maximum_bitpool_value=53)))
        def st(x):
            def f(*a): self.state = x; say(self.who, "sound", x)
            return f
        for e in ("start", "stop", "suspend", "close"): k.on(e, st(e))
        def conf(*a): self.config = [str(c) for c in k.configuration or []]; say(self.who, "configured", self.config)
        k.on("configuration", conf); k.on("rtp_packet", self.heard); say(self.who, "AVDTP open")
    def heard(self, p):
        if self.seq is not None: self.lost += (p.sequence_number - self.seq - 1) & 0xffff
        self.seq = p.sequence_number; self.packets += 1; self.bytes += len(p.payload) - 1; self.frames += p.payload[0] & 15; self.f.write(p.payload[1:])
    def stat(self): return super().stat() | {"state": self.state, "packets": self.packets, "bytes": self.bytes, "frames": self.frames, "lost": self.lost}

class Wire:
    """QEMU <-> controller, everything written down"""
    def __init__(self): self.n = collections.Counter(); self.log = open(D + "/hci.log", "a", buffering=1); self.snoop = BtSnooper(open(D + "/hci.btsnoop", "wb", buffering=0)); self.last = None; self.rep = 0; self.own = 0; self.addr = False; self.first = False; self.upd = False; self.held = []
    def note(self, b, up):
        self.snoop.snoop(b, Snooper.Direction.CONTROLLER_TO_HOST if up else Snooper.Direction.HOST_TO_CONTROLLER)
        if b[0] == 2: n = "ACL from " + ("air" if up else "PC")
        elif b[0] == 1: op = int.from_bytes(b[1:3], "little"); n = hci.HCI_Command.command_name(op) if op in hci.HCI_Command.command_names else f"command {op:04x}"
        else:
            n = hci.HCI_LE_Meta_Event.subevent_name(b[3]) if b[1] == 0x3e else hci.HCI_Event.event_name(b[1])
            if b[1] == 0x0e: n += " " + f"{b[4] | b[5] << 8:04x} status {b[6]:02x}" if len(b) > 6 else ""
            if b[1] == 0x0f: n += f" {b[5] | b[6] << 8:04x} status {b[3]:02x}"
        self.n[n] += 1; line = ("< " if up else "> ") + n
        if n.startswith("ACL") or "ADVERTISING_REPORT" in n or "NUMBER_OF_COMPLETED" in n:
            if self.n[n] > 40: return
        self.log.write(f"{time.time() - T0:.3f} {line} {b[1:44].hex()}\n")
    async def serve(self, r, w):
        say("pc: adapter plugged in"); ar, aw = await asyncio.open_connection("127.0.0.1", PORT)
        inj = 0
        wait = 0     # rootcanal gives a link up after 3 s of silence; on a busy PC it doesn't get a turn that long. Every new link gets 30 s behind the PC's back
        r_to_pc = w
        async def pump(r, w, up):
            nonlocal wait, inj
            try:
                while True:
                    k = await r.readexactly(1); aw.get_extra_info('socket').setsockopt(6, 12, 1); h = await r.readexactly({1: 3, 2: 4, 3: 3, 4: 2, 5: 4}[k[0]])
                    n = {1: h[-1], 3: h[-1], 4: h[-1]}.get(k[0]); n = n if n is not None else int.from_bytes(h[2:4], "little") & (0x3fff if k[0] == 5 else 0xffff)
                    aw.get_extra_info('socket').setsockopt(6, 12, 1); b = k + h + await r.readexactly(n)
                    if up and wait and b[:2] == b"\4\x0e" and b[4:6] == b"\x37\x0c": wait -= 1; continue
                    behind = False
                    # The PC's own commands and answers decide; what the bench adds is counted in inj
                    # as-public: the scan asks for the public address instead of the random one nobody set; no command more, no answer more
                    if not up and on("as-public") and b[:3] == b"\1\x0b\x20" and b[9] == 1: b = b[:9] + b"\0" + b[10:]; say("AS-PUBLIC: " + ("active" if b[4] else "passive") + " scan, own address type 1 changed to 0")
                    if not up and b[:3] == b"\1\x0b\x20": self.own = b[9]
                    if up and b[:2] == b"\4\x0e" and b[4:7] == b"\x03\x0c\0": self.addr = False
                    if up and b[:2] == b"\4\x0e" and b[4:7] == b"\x05\x20\0": self.addr = True
                    # LENIENT, against the specification, only while the file DIR/lenient exists: a random address behind the PC's back after every reset, its answer hidden.
                    if on('lenient') or on('like-ub500'):
                        if up and b[:2] == b"\4\x0e" and b[4:7] == b"\x03\x0c\0": inj += 1; aw.write(ADDR); say(("LENIENT" if on("lenient") else "LIKE-UB500") + ": random address given, answer hidden")
                        if up and b[:2] == b"\4\x0e" and b[4:6] == b"\x05\x20" and inj: inj -= 1; continue
                    # EXTRA, only while DIR/extra exists: what a driver could do that sets the address itself: once after a reset, before the first scan that asks for one. The PC sees the answer it never asked for
                    elif not up and extra() and not self.addr:
                        x = extra(); rst = b[:3] == b"\1\x03\x0c"
                        if rst: self.first = True
                        hit = b[:3] == EXTRA[x] if x in EXTRA else b[:3] == b"\1\x0b\x20" if x == "extra-after" else self.first and not rst
                        if not rst: self.first = False
                        if hit and (self.own & 1 or "first" in x):
                            self.addr = True; say(x.upper() + ": random address given, answer SHOWN")
                            if x.endswith("after"): behind = True
                            else: w.write(ADDR)
                    # Neither file = STRICT: rootcanal alone refuses such a scan with 0x12 and forgets the address at a reset, as the real AX201 does (strictcheck.py, t/lescan.py)
                    # rootcanal lacks flow control towards the PC; every real controller has it: it says yes (and doesn't limit), and never answers the PC's counts
                    if up and b[:2] == b"\4\x0e" and b[4:7] == b"\x31\x0c\1" and not on('no-fc'): b = b[:6] + b"\0" + b[7:]
                    if not on('no-fc') and up and (b[:2] == b"\4\x0e" and b[4:6] == b"\x35\x0c" or b[:2] == b"\4\x0f" and b[5:7] == b"\x35\x0c"): continue
                    # rootcanal has only the third stored link key command (0c12) and answers 01 to read and write (0c0d, 0c11). The real RTL8761BU (asked 2026-12-31) has all three: mask octet 6, bits 5 to 7; read answers 00, room for 7, none stored.
                    # The 01 sent macOS's first service process to "dongle failed" and Bluetooth stayed off until a restart, which the real adapter's 00 doesn't. no-stored-keys = the old refusal
                    if not on('no-stored-keys'):
                        if up and b[:7] == b"\4\x0e\x44\1\2\x10\0": b = b[:13] + bytes([b[13] | 0x60]) + b[14:]
                        k3 = STORED.get(b[:3]) if not up else None
                        if k3: self.note(b, up); e = b"\4\x0e" + bytes([3 + len(k3), 1]) + b[1:3] + k3; self.note(e, True); r_to_pc.write(e); say("bench answered", b[1:3].hex()); continue
                    # rootcanal leaves User_Passkey_Request_Negative_Reply (0x042f) unanswered; a controller answers every command. bluetoothd sends it on the side that SHOWS the code
                    if not up and b[:3] == b"\1\x2f\x04" and not on('no-042f'): self.note(b, up); e = b"\4\x0e\x0a\x01\x2f\x04\0" + b[4:10]; self.note(e, True); r_to_pc.write(e); say("bench answered 042f"); continue
                    # rootcanal reports a finished connection update BEFORE it accepts the command; by the specification (Vol 4 Part E 7.7.65.3, 7.8.18) the status comes first. bluetoothd then waits 45 s for the event and restarts. File no-order: as rootcanal does it
                    if up and self.upd and b[:3] == b"\4\x3e\x0a" and b[3] == 3 and not on("no-order"): self.held.append(b); self.upd = False; say("bench: update complete held until the status"); continue
                    if not up and b[:3] == b"\1\x13\x20": self.upd = True
                    self.note(b, up); w.write(b + ADDR if behind else b); await w.drain()
                    if up and b[:2] == b"\4\x0f" and b[5:7] == b"\x13\x20":
                        self.upd = False
                        for e in self.held: self.note(e, True); w.write(e)
                        self.held.clear(); await w.drain()
                    # HELPED ALONG (air.py beside file "phy"): a real controller with 2M and long packets updates a new link by itself (PHY Update Complete, Data Length Change); rootcanal doesn't
                    if up and b[:5] == b"\4\x3e\x0c\4\0" and on('phy'):
                        for e in (b"\4\x3e\x06\x0c\0" + b[5:7] + b"\2\2", b"\4\x3e\x0b\x07" + b[5:7] + b"\xfb\0\x48\x08\xfb\0\x48\x08"): self.note(e, True); w.write(e)
                        await w.drain(); say("bench: PHY and data length updated")
                    if up and b[:2] == b"\4\3" and b[3] == 0 and b[12] == 1: wait += 1; aw.write(b"\1\x37\x0c\4" + b[4:6] + (48000).to_bytes(2, "little"))
            except (asyncio.IncompleteReadError, ConnectionError) as e: say("pc: line ends", "air" if up else "pc", type(e).__name__)
            finally: w.close()
        await asyncio.gather(pump(r, aw, False), pump(ar, w, True)); say("pc: adapter gone")

async def main():
    # not strict: a command that it lists but lacks is answered with an error; strict it would abort
    rc = subprocess.Popen([os.environ["ROOTCANAL"], "--configuration=tcp_server { tcp_port: %d configuration { strict: false } }" % PORT], stdout=open(D + "/rootcanal.log", "w"), stderr=subprocess.STDOUT)
    for _ in range(100):
        try: (await asyncio.open_connection("127.0.0.1", PORT))[1].close(); break
        except OSError: await asyncio.sleep(.1)
    peers = {}; wire = Wire()
    for n, (who, k) in enumerate({"lekbd": LeKeyboard, "lemouse": LeMouse, "kbd": Keyboard, "phones": Phones}.items(), 1):
        if who in os.environ.get("PEERS", "lekbd lemouse kbd phones").split(): peers[who] = p = k(who); await p.start(n)
    async def ctl(r, w):
        while l := await r.readline():
            a = l.decode().rstrip("\n").split(" ", 2); ans = {"ok": True}
            try:
                p = peers.get(a[1]) if len(a) > 1 else None
                if a[0] == "stat": ans = {"bench": mode()} | {k: p.stat() for k, p in peers.items()}
                elif a[0] == "mode": ans = {"bench": mode()}
                elif a[0] == "cap":      # cap kbd keyboard|none : what the device says it can do when pairing is next started
                    K = a[2] == "keyboard"; p.g = Delegate(p.who, PairingDelegate.IoCapability.KEYBOARD_INPUT_ONLY if K else PairingDelegate.IoCapability.NO_OUTPUT_NO_INPUT)
                    p.d.pairing_config_factory = lambda con, p=p, K=K: PairingConfig(sc=True, mitm=K, bonding=True, delegate=p.g)
                elif a[0] == "code": p.g.code.set_result(int(a[2]))
                elif a[0] == "callback":     # the device connects to the PC by itself, as a real keyboard does when a key is pressed
                    c = await asyncio.wait_for(p.d.connect(p.host, transport=core.PhysicalTransport.BR_EDR), 20); await asyncio.wait_for(c.authenticate(), 20); await asyncio.wait_for(c.encrypt(), 20)
                    p.connected(c); p.encrypted = True; await asyncio.wait_for(p.h.connect(c), 20); say(p.who, "called back, channels open")
                elif a[0] == "wire": ans = dict(wire.n.most_common())
                elif a[0] == "type":
                    for c in a[2].encode().decode("unicode_escape"):
                        m, k = KEYS[c]; await p.report(bytes([m, 0, k, 0, 0, 0, 0, 0])); await asyncio.sleep(.03); await p.report(bytes(8)); await asyncio.sleep(.03)
                elif a[0] == "move": x, y = map(int, a[2].split()); await p.report(bytes([0, x & 255, y & 255, 0]))
                elif a[0] == "click": await p.report(b"\1\0\0\0"); await asyncio.sleep(.08); await p.report(bytes(4))
                elif a[0] == "rclick": await p.report(b"\2\0\0\0"); await asyncio.sleep(.08); await p.report(bytes(4))
                elif a[0] == "scroll":      # wheel notches, negative = towards the user
                    n = int(a[2])
                    for i in range(abs(n)): await p.report(bytes([0, 0, 0, 1 if n > 0 else 255])); await asyncio.sleep(.05)
                elif a[0] == "drop": await p.con.disconnect()
                elif a[0] == "away":     # really gone: no advertising (off only forgets it here, its controller stays on the air), link dropped
                    if p.le: await p.d.stop_advertising()
                    else: await p.d.set_discoverable(False); await p.d.set_connectable(False)
                    for c in list(p.d.connections.values()): await c.disconnect()
                elif a[0] == "here":
                    if p.le: await p.d.start_advertising(advertising_type=AdvertisingType.UNDIRECTED_CONNECTABLE_SCANNABLE, auto_restart=True)
                    else: await p.d.set_connectable(True)
                elif a[0] == "off": await p.d.power_off(); peers.pop(a[1])
                else: ans = {"error": "what?"}
            except Exception as e: ans = {"error": repr(e)}
            w.write((json.dumps(ans) + "\n").encode()); await w.drain()
        w.close()
    await asyncio.start_unix_server(ctl, D + "/ctl.sock"); await asyncio.start_unix_server(wire.serve, D + "/hci.sock"); say("READY", mode())
    while rc.poll() is None: await asyncio.sleep(.5)
    say("rootcanal ended", rc.returncode)
asyncio.run(main())
