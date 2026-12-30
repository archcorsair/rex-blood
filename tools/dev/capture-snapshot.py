#!/usr/bin/env python3
"""Captures terminal snapshots from a private Rex server, for fixtures/snap and the snap tests.

Run it in a throwaway container without a network, never on a machine whose Rex server matters:

  docker run --rm --network none -v REXDIR:/in:ro -v OUT:/out -v $PWD/tools/dev:/dev-tools:ro \
    rexblood-dev:arm64 python3 -I /dev-tools/capture-snapshot.py /in/rex /out CHANNEL [SCENARIO...]

For each scenario it writes, under OUT:
  CHANNEL-SCENARIO.bin   the stream from the first byte: the snapshot, then the live bytes after it
  CHANNEL-SCENARIO.txt   the server's own plain text of the whole screen (scrollback included)
  CHANNEL-SCENARIO.vt    the same as escape sequences
  CHANNEL-SCENARIO.json  size and cursor facts
"""
import base64, json, os, shutil, socket, struct, subprocess, sys, tempfile, time

TERM = "com.superlogical.terminal."


class Socket:
    """A WebSocket client over a Unix socket. Only what Rex needs."""

    def __init__(self, path, target, protocol):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.settimeout(10)
        self.s.connect(path)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f"GET {target} HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\n"
                        f"Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n"
                        f"Sec-WebSocket-Protocol: {protocol}\r\n\r\n").encode())
        self.buf = b""
        while b"\r\n\r\n" not in self.buf:
            self.buf += self.s.recv(4096)
        head, self.buf = self.buf.split(b"\r\n\r\n", 1)
        assert b" 101 " in head.split(b"\r\n")[0], head

    def send(self, data, op):
        mask = os.urandom(4)
        n = len(data)
        head = bytes([0x80 | op])
        head += bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack(">H", n)
        self.s.sendall(head + mask + bytes(b ^ mask[i & 3] for i, b in enumerate(data)))

    def need(self, n):
        while len(self.buf) < n:
            got = self.s.recv(65536)
            if not got:
                raise EOFError
            self.buf += got
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def recv(self):
        """The next whole text or binary message."""
        out = b""
        while True:
            b0, b1 = self.need(2)
            n = b1 & 127
            if n == 126:
                n = struct.unpack(">H", self.need(2))[0]
            elif n == 127:
                n = struct.unpack(">Q", self.need(8))[0]
            data = self.need(n)
            op = b0 & 15
            if op == 9:
                self.send(data, 10)
            elif op == 8:
                raise EOFError(data)
            elif op in (0, 1, 2):
                out += data
                if b0 & 0x80:
                    return out


class Control:
    def __init__(self, path):
        self.path = path
        self.ws = Socket(path, "/api/control", "rex.control.v1")
        self.ws.send(json.dumps({"type": "hello", "api_revision": 0,
                                 "client": {"kind": "other", "name": "capture"}}).encode(), 1)
        assert json.loads(self.ws.recv())["type"] == "welcome"
        self.n = 0

    def call(self, method, payload=None):
        self.n += 1
        self.ws.send(json.dumps({"type": "request", "id": str(self.n), "method": method,
                                 "payload": payload or {}}).encode(), 1)
        while True:
            m = json.loads(self.ws.recv())
            if m["type"] == "response" and m["id"] == str(self.n):
                if m.get("error"):
                    raise RuntimeError(f"{method}: {m['error']}")
                return m.get("payload")


class Pane:
    def __init__(self, control, label):
        self.c = control
        r = control.call("session.create", {"label": label, "initial_windows": [
            {"layout": {"block": {"flavor": TERM + "shell"}}}]})
        self.session = r["session_id"]
        self.block = r["initial_windows"][0]["block_ids"][0]
        control.call("session.attach", {"session_id": self.session})
        control.call("session.own_block", {"session_id": self.session, "block_ids": [self.block]})
        time.sleep(0.6)

    def do(self, name, **args):
        return self.c.call(TERM + name, {"session_id": self.session, "block_id": self.block, "args": args})

    def resize(self, cols, rows, cw=8, ch=16):
        self.do("resize", columns=cols, rows=rows, cell_width_px=cw, cell_height_px=ch)
        time.sleep(0.5)

    def show(self, data, hold=True):
        """Prints data from a file, so the shell never echoes it, then holds the pane still."""
        path = tempfile.mktemp()
        with open(path, "wb") as f:
            f.write(data)
        self.do("write", data=f" clear; stty -echo; cat {path}{'; sleep 999' if hold else ''}\n")
        time.sleep(1.2)

    def stream(self):
        t = self.c.call("data.connect", {"session_id": self.session, "block_id": self.block,
                                         "data_ref_id": "terminal", "subprotocol": "rex.data.terminal.v1"})
        ws = Socket(self.c.path, "/api/data", "rex.data.terminal.v1")
        ws.send(b"\x01" + base64.urlsafe_b64decode(t["ticket"] + "=="), 2)
        hello = ws.recv()
        assert len(hello) == 32 and hello[0] == 0x81, hello
        out = b""
        ws.s.settimeout(1.5)
        try:
            while True:
                out += ws.recv()
        except (TimeoutError, socket.timeout):
            pass
        return out


def styled():
    o = b"\x1b]2;styled \xe2\x9c\x93\x07\x1b]7;file://localhost/tmp\x07"
    for i in range(120):
        o += b"\x1b[%dmline %d\x1b[0m \x1b[38;5;%dmindexed\x1b[0m \x1b[48;2;%d;40;90mrgb\x1b[0m\r\n" % (30 + i % 8, i, i, i)
    o += b"\x1b[1mbold\x1b[0m \x1b[2mfaint\x1b[0m \x1b[3mitalic\x1b[0m \x1b[7minverse\x1b[0m \x1b[9mstrike\x1b[0m \x1b[53mover\x1b[0m \x1b[5mblink\x1b[0m\r\n"
    o += b"\x1b[4mone\x1b[0m \x1b[4:2mtwo\x1b[0m \x1b[4:3;58;2;255;0;0mcurly\x1b[0m \x1b[4:4mdot\x1b[0m \x1b[4:5mdash\x1b[0m\r\n"
    o += "\u4f60\u597d\uff0cworld \ud55c\uae00 \u30ab\u30ca|\r\n".encode()
    o += "\U0001f600 \U0001f469\u200d\U0001f469\u200d\U0001f467 \U0001f1f5\U0001f1f0 e\u0301 n\u0303 \u2764\ufe0f|\r\n".encode()
    o += b"\x1b]8;id=a;https://example.com/a\x1b\\link a\x1b]8;;\x1b\\ \x1b]8;;https://example.com/b\x1b\\link b\x1b]8;;\x1b\\\r\n"
    o += b"\x1b[41mfilled to the end\x1b[K\x1b[0m\r\n"
    o += b"wrapped " + b"0123456789" * 15 + b"\r\n"
    o += "wide wrap ".encode() + "\u6f22\u5b57".encode() * 60 + b"\r\n"
    o += b"\x1b[1\"qprotected\x1b[0\"q open\r\n\x1b[1;35mpen"
    return o


def prompts():
    o = b""
    for i in range(30):
        o += b"\x1b]133;A\x07$ \x1b]133;B\x07cmd %d\r\n\x1b]133;C\x07" % i
        o += b"out %d\r\n" % i * 3 + b"\x1b]133;D;%d\x07" % (i % 2)
    return o + b"\x1b]133;A\x07$ \x1b]133;B\x07typed"


def alternate():
    return (b"primary one\r\nprimary two\x1b[1;32m\r\nsaved here\x1b7\x1b[?1049h\x1b[2J\x1b[H"
            b"\x1b[44mstatus bar\x1b[K\x1b[0m\r\n\x1b[5;10Hmiddle \x1b[3;4mtext\x1b[0m"
            b"\x1b[>5u\x1b[?1002h\x1b[?1006h\x1b[?2004h\x1b[?1004h\x1b[?1h\x1b=\x1b[5 q\x1b[3;12r"
            b"\x1b[3g\x1b[1;5H\x1bH\x1b[1;21H\x1bH\x1b]4;1;#123456\x07\x1b]10;#abcdef\x07\x1b(0\x1b[7;7Hqqq\x1b[8;3H")


def image():
    px = base64.b64encode(b"".join(bytes((x * 30, y * 30, 128)) for y in range(8) for x in range(8)))
    rgba = base64.b64encode(b"".join(bytes((x * 60, y * 60, 9, 255)) for y in range(4) for x in range(4)))
    return (b"\x1b_Ga=T,f=24,s=8,v=8,i=7,p=3,q=2;" + px + b"\x1b\\\r\nafter\r\n"
            + b"\x1b_Ga=T,f=32,s=4,v=4,i=8,q=2,c=4,r=2,z=-1;" + rgba + b"\x1b\\\r\nend")


def scenario(pane, name):
    pane.resize(80, 24)
    if name == "plain":
        pane.do("write", data="cd /; clear; echo hello\n")
        time.sleep(1)
    elif name == "styled":
        pane.show(styled())
    elif name == "prompts":
        pane.show(prompts())
    elif name == "alt":
        pane.show(alternate())
    elif name == "narrowed":
        pane.show(styled())
        pane.resize(47, 15)
    elif name == "widened":
        pane.show(styled())
        pane.resize(33, 12)
        pane.resize(120, 40)
    elif name == "altresized":
        pane.show(alternate())
        pane.resize(60, 30)
    elif name == "partial":
        pane.show(b"before \x1b[1;3")
    elif name == "partialutf8":
        pane.show(b"before \xe4\xbd")
    elif name == "partialosc":
        pane.show(b"before \x1b]2;unfinished tit")
    elif name == "image":
        pane.show(image())
    elif name == "scrollback":
        pane.show(b"".join(b"row %d \x1b[3%dmcolor\x1b[0m %s\r\n" % (i, i % 8, b"x" * (i % 60)) for i in range(6000)) + b"end")
        time.sleep(1)
    elif name == "history":
        pane.show(b"".join(b"%d%s\r\n" % (i, b" \x1b[32mok\x1b[0m" if i % 50 == 0 else b"") for i in range(1000)) + b"end")
    else:
        raise SystemExit(f"unknown scenario {name}")


ALL = ["plain", "styled", "prompts", "alt", "narrowed", "widened", "altresized", "partial", "partialutf8",
       "partialosc", "image", "history", "scrollback"]


def main():
    binary, out, channel, names = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:] or ALL
    work = tempfile.mkdtemp()
    rex = os.path.join(work, "rex")
    shutil.copy(binary, rex)
    os.chmod(rex, 0o755)
    sock = os.path.join(work, "s.sock")
    env = dict(os.environ, SHELL="/bin/bash", HOME=work, PS1="$ ")
    log = open(os.path.join(work, "log"), "w+")
    server = subprocess.Popen([rex, "server", "run", "--listen", "unix://" + sock, "--state-dir",
                               os.path.join(work, "st"), "--restore=false"], env=env, cwd=work, stdout=log, stderr=log)
    try:
        for _ in range(80):
            if os.path.exists(sock):
                break
            time.sleep(0.1)
        control = Control(sock)
        for name in names:
            pane = Pane(control, name)
            scenario(pane, name)
            text = pane.do("format", format="text")["content"]
            vt = pane.do("format", format="vt")["content"]
            size = pane.do("size")
            data = pane.stream()
            base = os.path.join(out, f"{channel}-{name}")
            open(base + ".bin", "wb").write(data)
            open(base + ".txt", "w", newline="").write(text)
            open(base + ".vt", "w", newline="").write(vt)
            json.dump({"cols": size["columns"], "rows": size["rows"]}, open(base + ".json", "w"))
            print(channel, name, len(data), data[:10], flush=True)
            control.call("session.destroy", {"session_id": pane.session})
    finally:
        server.terminate()


main()
