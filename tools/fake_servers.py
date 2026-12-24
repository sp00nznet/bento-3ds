"""Tiny Gopher, IRC, Gemini (TLS) and VNC servers on 127.0.0.1, standing in for the internet in the Azahar tests.

    python tools/fake_servers.py LOG     gopher on 7070, irc on 6667; every IRC line received is appended to LOG

Gopher: a menu (info, a text file, a submenu, a search), the text file, and search results that echo the query.
IRC: answers NICK/USER with 001 and a PING, JOIN with the join and a line from alice, and each channel message with
alice repeating it ("you said: ..."); QUIT closes.
"""
import socketserver
import struct
import sys
import threading
import time

LOG = sys.argv[1] if len(sys.argv) > 1 else "fake_servers.log"
H = "127.0.0.1"
MENU = (f"iWelcome to the test hole\t\t{H}\t7070\r\n"
        f"0About this hole\t/about.txt\t{H}\t7070\r\n"
        f"1A submenu\t/sub\t{H}\t7070\r\n"
        f"7Search\t/search\t{H}\t7070\r\n"
        ".\r\n")
PAGES = {
    "": MENU,
    "/about.txt": "This is a gopher text file.\r\nIts second line.\r\n.\r\n",
    "/sub": f"iDown in the submenu\t\t{H}\t7070\r\n0About again\t/about.txt\t{H}\t7070\r\n.\r\n",
}


class Gopher(socketserver.StreamRequestHandler):
    def handle(self):
        req = self.rfile.readline().decode(errors="replace").rstrip("\r\n")
        sel, _, query = req.partition("\t")
        if sel == "/search":
            body = f"iyou searched for: {query}\t\t{H}\t7070\r\n.\r\n"
        else:
            body = PAGES.get(sel, "3no such page\t\t\t0\r\n.\r\n")
        self.wfile.write(body.encode())


class Irc(socketserver.StreamRequestHandler):
    def handle(self):
        nick = "someone"

        def out(s):
            self.wfile.write((s + "\r\n").encode())
        for raw in self.rfile:
            line = raw.decode(errors="replace").rstrip("\r\n")
            with open(LOG, "a") as f:
                f.write(line + "\n")
            cmd, _, rest = line.partition(" ")
            if cmd == "NICK":
                nick = rest
            elif cmd == "USER":
                out(f":fake 001 {nick} :Welcome to the fake net")
                out("PING :fake-ping")
            elif cmd == "JOIN":
                out(f":{nick}!u@h JOIN {rest}")
                out(f":alice!a@h PRIVMSG {rest} :hi from alice")
            elif cmd == "PRIVMSG":
                to, _, text = rest.partition(" :")
                if text.startswith("psst"):   # late enough for another window to be in front by then
                    time.sleep(0.5)
                if not text.startswith("\x01"):
                    out(f":alice!a@h PRIVMSG {to} :you said: {text}")
            elif cmd == "QUIT":
                return


GEM_HOME = ("# Test capsule\nWelcome to the fake Gemini.\n=> /page A page\n=> /ask Ask me\n=> /redir Redirected\n"
            f"=> gopher://{H}:7070/ Gopher hole\n```\npre text\n```\n* item\n> quote\n")


def gemini_answer(url):
    path = url.split("://", 1)[-1].split("/", 1)
    path = "/" + (path[1] if len(path) > 1 else "")
    if path == "/":
        return "20 text/gemini\r\n" + GEM_HOME
    if path == "/page":
        return "20 text/gemini\r\nThis is the page.\n=> / Home\n"
    if path == "/ask":
        return "10 Your name\r\n"
    if path.startswith("/ask?"):
        return f"20 text/gemini\r\nHello, {path[5:]}!\n"
    if path == "/redir":
        return "31 /page\r\n"
    return "51 Not found\r\n"


class Gemini(socketserver.StreamRequestHandler):
    def handle(self):
        url = self.rfile.readline().decode(errors="replace").rstrip("\r\n")
        self.wfile.write(gemini_answer(url).encode())


# ---- VNC: an 800x600 desktop in four coloured quarters with a white grid every 100 px. 5940 has no password,
# 5941 wants "bento" (displays 40 and 41: 5900 may be this PC's real VNC server). A click paints a black square and sends the change. Everything the viewer does is logged to
# LOG.vnc ("ptr x y mask", "key down sym", "req full|incr x y w h", "auth ok|bad").
FBW, FBH = 800, 600


def make_fb():
    fb = bytearray(FBW * FBH * 2)
    for y in range(FBH):
        for x in range(FBW):
            if x % 100 == 0 or y % 100 == 0:
                c = 0xFFFF
            else:
                c = (0xF800, 0x07E0, 0x001F, 0xFFE0)[(x >= FBW // 2) + 2 * (y >= FBH // 2)]
            fb[(y * FBW + x) * 2:(y * FBW + x) * 2 + 2] = c.to_bytes(2, "little")
    return fb


FB = make_fb()


def vnc_des(password, challenge):
    from cryptography.hazmat.decrepit.ciphers.algorithms import TripleDES
    from cryptography.hazmat.primitives.ciphers import Cipher, modes
    key = bytes(int(f"{b:08b}"[::-1], 2) for b in password.encode()[:8].ljust(8, b"\0"))
    enc = Cipher(TripleDES(key * 3), modes.ECB()).encryptor()   # three equal keys: plain DES
    return enc.update(challenge) + enc.finalize()


class Vnc(socketserver.StreamRequestHandler):
    PASSWORD = None

    def log(self, s):
        with open(LOG + ".vnc", "a") as f:
            f.write(s + "\n")

    def need(self, n):
        b = self.rfile.read(n)
        if len(b) < n:
            raise EOFError
        return b

    def rect(self, x, y, w, h):
        x, y = min(x, FBW), min(y, FBH)
        w, h = max(0, min(w, FBW - x)), max(0, min(h, FBH - y))
        rows = b"".join(bytes(FB[((y + r) * FBW + x) * 2:((y + r) * FBW + x + w) * 2]) for r in range(h))
        self.wfile.write(struct.pack(">BxHHHHHi", 0, 1, x, y, w, h, 0) + rows)

    def handle(self):
        import os
        self.wfile.write(b"RFB 003.008\n")
        self.need(12)
        if self.PASSWORD:
            self.wfile.write(b"\x01\x02")
            self.need(1)
            ch = os.urandom(16)
            self.wfile.write(ch)
            if self.need(16) != vnc_des(self.PASSWORD, ch):
                self.log("auth bad")
                why = b"wrong password"
                self.wfile.write(struct.pack(">II", 1, len(why)) + why)
                return
            self.log("auth ok")
        else:
            self.wfile.write(b"\x01\x01")
            self.need(1)
        self.wfile.write(struct.pack(">I", 0))
        self.need(1)   # ClientInit
        name = b"fake desktop"
        self.wfile.write(struct.pack(">HH", FBW, FBH) + bytes(16) + struct.pack(">I", len(name)) + name)
        pending = None
        try:
            while True:
                t = self.need(1)[0]
                if t == 0:
                    self.need(19)
                elif t == 2:   # SetEncodings: pad, count, count * s32
                    self.need(4 * struct.unpack(">xH", self.need(3))[0])
                elif t == 3:
                    incr, x, y, w, h = struct.unpack(">BHHHH", self.need(9))
                    self.log(f"req {'incr' if incr else 'full'} {x} {y} {w} {h}")
                    if incr:
                        pending = (x, y, w, h)   # nothing changed: hold it
                    else:
                        self.rect(x, y, w, h)
                elif t == 4:
                    down, sym = struct.unpack(">BxxI", self.need(7))
                    self.log(f"key {down} {sym}")
                elif t == 5:
                    mask, x, y = struct.unpack(">BHH", self.need(5))
                    self.log(f"ptr {x} {y} {mask}")
                    if mask & 1:
                        for yy in range(max(0, y - 3), min(FBH, y + 3)):
                            for xx in range(max(0, x - 3), min(FBW, x + 3)):
                                FB[(yy * FBW + xx) * 2:(yy * FBW + xx) * 2 + 2] = b"\0\0"
                        if pending:
                            self.rect(*pending)
                            pending = None
                elif t == 6:
                    self.need(3)
                    self.need(struct.unpack(">I", self.need(4))[0])
                else:
                    return
        except EOFError:
            return


class VncPassword(Vnc):
    PASSWORD = "bento"


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


class TlsServer(Server):
    def __init__(self, addr, handler, cert, key):
        import ssl
        super().__init__(addr, handler)
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.ctx.load_cert_chain(cert, key)

    def get_request(self):
        sock, addr = super().get_request()
        return self.ctx.wrap_socket(sock, server_side=True), addr


def make_cert(base):
    """A self-signed certificate (openssl, as Git Bash has it); returns cert, key and the SHA-256 of its DER."""
    import hashlib
    import ssl
    import subprocess
    cert, key = f"{base}.crt", f"{base}.key"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", cert,
                    "-days", "2", "-subj", "/CN=127.0.0.1"], check=True, capture_output=True)
    der = ssl.PEM_cert_to_DER_cert(open(cert).read())
    return cert, key, hashlib.sha256(der).hexdigest()


if __name__ == "__main__":
    import os
    open(LOG, "w").close()
    open(LOG + ".vnc", "w").close()
    for port, handler in ((7070, Gopher), (6667, Irc), (5940, Vnc), (5941, VncPassword)):
        threading.Thread(target=Server((H, port), handler).serve_forever, daemon=True).start()
    # two Gemini capsules with their own certificates: 1965 for a normal visit, 1966 for "the certificate changed"
    fps = []
    for port in (1965, 1966):
        cert, key, fp = make_cert(os.path.join(os.path.dirname(os.path.abspath(LOG)), f"gem{port}"))
        fps.append(f"{port} {fp}")
        threading.Thread(target=TlsServer((H, port), Gemini, cert, key).serve_forever, daemon=True).start()
    open(LOG + ".fingerprints", "w").write("\n".join(fps) + "\n")
    threading.Event().wait()
