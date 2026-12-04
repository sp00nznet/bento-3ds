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


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


if __name__ == "__main__":
    open(LOG, "w").close()
    for port, handler in ((7070, Gopher), (6667, Irc)):
        threading.Thread(target=Server((H, port), handler).serve_forever, daemon=True).start()
    threading.Event().wait()
