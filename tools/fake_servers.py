"""A tiny Gopher server and a tiny IRC server on 127.0.0.1, standing in for the internet in the Azahar test.

    python tools/fake_servers.py LOG     gopher on 7070, irc on 6667; every IRC line received is appended to LOG

Gopher: a menu (info, a text file, a submenu, a search), the text file, and search results that echo the query.
IRC: answers NICK/USER with 001 and a PING, JOIN with the join and a line from alice, and each channel message with
alice repeating it ("you said: ..."); QUIT closes.
"""
import socketserver
import sys
import threading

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
    for port, handler in ((7070, Gopher), (6667, Irc)):
        threading.Thread(target=Server((H, port), handler).serve_forever, daemon=True).start()
    # two Gemini capsules with their own certificates: 1965 for a normal visit, 1966 for "the certificate changed"
    fps = []
    for port in (1965, 1966):
        cert, key, fp = make_cert(os.path.join(os.path.dirname(os.path.abspath(LOG)), f"gem{port}"))
        fps.append(f"{port} {fp}")
        threading.Thread(target=TlsServer((H, port), Gemini, cert, key).serve_forever, daemon=True).start()
    open(LOG + ".fingerprints", "w").write("\n".join(fps) + "\n")
    threading.Event().wait()
