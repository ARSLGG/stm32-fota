#!/usr/bin/env python3
"""
fota_server.py - small HTTP server for testing updates on the bench.

    python3 tools/fota_server.py --dir build --port 8080

Serves the files in --dir with Range support and logs every request, so you
can watch a device fetch the header, download, drop the link and resume.

    --rate 20000      limit to ~20 kB/s (feels like a weak GSM link)
    --drop 50000      close the connection after 50 kB, once per request,
                      to see the resume logic at work
"""
import argparse
import os
import re
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

RANGE_RE = re.compile(r"bytes=(\d+)-(\d*)$")


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    root = "."
    rate = 0
    drop = 0

    def log_message(self, fmt, *args):
        print("%s %s" % (self.client_address[0], fmt % args), flush=True)

    def _path(self):
        rel = self.path.split("?", 1)[0].lstrip("/")
        full = os.path.realpath(os.path.join(self.root, rel))
        if not full.startswith(os.path.realpath(self.root) + os.sep) or not os.path.isfile(full):
            return None
        return full

    def _send_body(self, f, length):
        sent, t0 = 0, time.time()
        while sent < length:
            chunk = f.read(min(4096, length - sent))
            if not chunk:
                break
            if self.drop and sent + len(chunk) > self.drop:
                chunk = chunk[: max(0, self.drop - sent)]
                self.wfile.write(chunk)
                print("  dropping connection after %d bytes" % (sent + len(chunk)), flush=True)
                self.close_connection = True
                return
            self.wfile.write(chunk)
            sent += len(chunk)
            if self.rate:
                ahead = sent / self.rate - (time.time() - t0)
                if ahead > 0:
                    time.sleep(ahead)

    def do_HEAD(self):
        self.do_GET(head=True)

    def do_GET(self, head=False):
        path = self._path()
        if path is None:
            self.send_error(404)
            return
        size = os.path.getsize(path)
        start, end, status = 0, size - 1, 200

        rng = self.headers.get("Range")
        if rng:
            m = RANGE_RE.match(rng.strip())
            if not m:
                self.send_error(416)
                return
            start = int(m.group(1))
            end = int(m.group(2)) if m.group(2) else size - 1
            end = min(end, size - 1)
            if start > end:
                self.send_response(416)
                self.send_header("Content-Range", "bytes */%d" % size)
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            status = 206

        length = end - start + 1
        self.send_response(status)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(length))
        if status == 206:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (start, end, size))
        self.end_headers()
        if head:
            return
        with open(path, "rb") as f:
            f.seek(start)
            self._send_body(f, length)


def main():
    ap = argparse.ArgumentParser(description="HTTP server with Range support for stm32-fota")
    ap.add_argument("--dir", default=".", help="directory to serve")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--bind", default="0.0.0.0")
    ap.add_argument("--rate", type=int, default=0, help="bytes per second, 0 = unlimited")
    ap.add_argument("--drop", type=int, default=0, help="close each response after N bytes")
    args = ap.parse_args()

    Handler.root = args.dir
    Handler.rate = args.rate
    Handler.drop = args.drop
    srv = ThreadingHTTPServer((args.bind, args.port), Handler)
    print("serving %s on http://%s:%d" % (os.path.abspath(args.dir), args.bind, args.port), flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
