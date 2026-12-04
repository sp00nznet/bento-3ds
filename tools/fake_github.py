"""The parts of GitHub's REST API octoquill uses, for azahar_run.py octoquill: a repo me/novel on branch main, git blob
shas, the Contents API's compare-and-swap (409 on a stale sha, 422 on creating a file that exists), raw reads.
After the first commit lands, "a laptop" commits to chapters/02 next.md and README.md, so the next commits of those
conflict. Every request goes to <log>; the repo as it ends up is written to <log>.repo/.
    python fake_github.py <log> [port]"""
import base64
import hashlib
import http.server
import json
import sys
import urllib.parse
from pathlib import Path

LOG = Path(sys.argv[1])
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 8397
FILES = {
    "README.md": b"# Novel\n\nA test repo.\n",
    "chapters/01 start.md": b"It was a dark night.\n",
    "chapters/02 next.md": b"Then morning came.\n",
    "cover.png": b"\x89PNG not really",
    ".github/workflow.yml": b"on: push\n",
}
commits = 0


def sha(data):
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def dump():
    out = Path(str(LOG) + ".repo")
    for p, data in FILES.items():
        (out / p).parent.mkdir(parents=True, exist_ok=True)
        (out / p).write_bytes(data)


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def reply(self, status, obj=None, raw=None):
        body = raw if raw is not None else json.dumps(obj).encode()
        with open(LOG, "a") as f:
            f.write(f"{self.command} {urllib.parse.unquote(self.path)} -> {status}\n")
        self.send_response(status)
        self.send_header("Content-Type", "application/json" if raw is None else "application/octet-stream")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def route(self):
        if self.headers.get("Authorization") != "Bearer testtoken":
            return self.reply(401, {"message": "Bad credentials"}), None
        u = urllib.parse.urlsplit(self.path)
        p = urllib.parse.unquote(u.path)
        if not p.startswith("/repos/me/novel"):
            return self.reply(404, {"message": "Not Found"}), None
        return p[len("/repos/me/novel"):], urllib.parse.parse_qs(u.query)

    def do_GET(self):
        p, q = self.route()
        if p is None:
            return
        if p == "":
            return self.reply(200, {"full_name": "me/novel", "default_branch": "main"})
        if p == "/git/trees/main":
            return self.reply(200, {"sha": "t", "truncated": False, "tree":
                [{"path": k, "mode": "100644", "type": "blob", "sha": sha(v), "size": len(v)} for k, v in FILES.items()]
                + [{"path": "chapters", "mode": "040000", "type": "tree", "sha": "d"}]})
        if p.startswith("/contents/"):
            path = p[len("/contents/"):]
            if path not in FILES:
                return self.reply(404, {"message": "Not Found"})
            if "raw" in self.headers.get("Accept", ""):
                return self.reply(200, raw=FILES[path])
            return self.reply(200, {"type": "file", "path": path, "sha": sha(FILES[path]),
                                    "content": base64.b64encode(FILES[path]).decode()})
        self.reply(404, {"message": "Not Found"})

    def do_PUT(self):
        global commits
        p, q = self.route()
        if p is None:
            return
        path = p[len("/contents/"):]
        req = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        if req.get("branch") != "main":
            return self.reply(422, {"message": "branch not found"})
        if path in FILES and req.get("sha") != sha(FILES[path]):
            return self.reply(409, {"message": f"{path} does not match {req.get('sha')}"})
        if path not in FILES and req.get("sha"):
            return self.reply(404, {"message": "Not Found"})
        FILES[path] = base64.b64decode(req["content"])
        with open(LOG, "a") as f:
            f.write(f"commit {path}: {req['message']}\n")
        commits += 1
        if commits == 1:   # someone else, on a laptop
            for other in ("chapters/02 next.md", "README.md"):
                FILES[other] += b"Edited on a laptop.\n"
        dump()
        self.reply(200, {"content": {"name": path.rsplit("/", 1)[-1], "path": path, "sha": sha(FILES[path]),
                                     "_links": {"self": "x"}}, "commit": {"sha": "c%d" % commits}})


dump()
http.server.ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
