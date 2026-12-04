"""A podcast host for azahar_run.py deadzone: a feed behind a token (like Patreon's), an enclosure behind a redirect,
Range requests, and a first download that stalls halfway so the app has to resume it.
    python fake_podcast.py <folder with ep3.mp3> <log> [port]"""
import http.server
import sys
import time
from pathlib import Path

DIR, LOG = Path(sys.argv[1]), Path(sys.argv[2])
PORT = int(sys.argv[3]) if len(sys.argv) > 3 else 8398
FEED = """<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE rss>
<rss version="2.0" xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd">
<channel><title>Test &amp; Show</title><link>http://example.invalid/</link>
<item><title>Episode 3: Long one</title><pubDate>Thu, 3 Dec 2026 10:00:00 GMT</pubDate><itunes:duration>128</itunes:duration>
  <enclosure url="http://127.0.0.1:{port}/r/ep3?sig=a&amp;b=c" length="{size}" type="audio/mpeg"/><guid>3</guid></item>
<item><title><![CDATA[Episode 2 & Friends]]></title><pubDate>Fri, 20 Nov 2026 10:00:00 +0000</pubDate>
  <enclosure url="http://127.0.0.1:{port}/files/ep2.m4a" length="1000" type="audio/x-m4a"/></item>
<item><title>Episode 1: The Start</title><pubDate>Sat, 12 Mar 2016 10:00:00 GMT</pubDate><itunes:duration>0:40</itunes:duration>
  <enclosure url="http://127.0.0.1:{port}/files/ep1.mp3" length="640000" type="audio/mpeg"/></item>
</channel></rss>
"""
dropped = False


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        global dropped
        with open(LOG, "a") as f:
            f.write(f"GET {self.path} range={self.headers.get('Range')}\n")
        if self.path.startswith("/rss/TestShow"):
            if "auth=secret" not in self.path:
                return self.send_error(403)
            body = FEED.replace("{port}", str(PORT)).replace("{size}", str((DIR / "ep3.mp3").stat().st_size)).encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            return self.wfile.write(body)
        if self.path.startswith("/r/ep3"):
            self.send_response(302)
            self.send_header("Location", "/files/ep3.mp3")
            self.send_header("Content-Length", "0")
            return self.end_headers()
        f = DIR / self.path.rsplit("/", 1)[-1]
        if not self.path.startswith("/files/") or not f.exists():
            return self.send_error(404)
        data = f.read_bytes()
        start = int(self.headers["Range"].split("=")[1].split("-")[0]) if self.headers.get("Range") else 0
        self.send_response(206 if start else 200)
        if start:
            self.send_header("Content-Range", f"bytes {start}-{len(data) - 1}/{len(data)}")
        self.send_header("Content-Length", str(len(data) - start))
        self.end_headers()
        end = len(data) if dropped or start else len(data) // 2   # the first try stops halfway
        for i in range(start, end, 32768):
            self.wfile.write(data[i:min(i + 32768, end)])
            time.sleep(0.03)   # slow enough to see it come in
        if end < len(data):   # then nothing more, as when the Wi-Fi goes (Azahar doesn't pass a close or a reset on)
            dropped = True
            time.sleep(90)
            self.close_connection = True


http.server.ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
