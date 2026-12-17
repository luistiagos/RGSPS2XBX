# Local HTTP server with scripted faults for the RomDownloader harness (AI-assisted).
# Path = /<scenario>/<anything>.chd. Every scenario serves the same generated file (byte i = (i*7+3) & 0xFF)
# with Range support, after its fault. Each request is logged to stdout as: REQ <scenario> <n> range=<header>.
import http.server, socketserver, sys, threading, time

SIZE = int(sys.argv[2]) if len(sys.argv) > 2 else 8 * 1024 * 1024
counts = {}
lock = threading.Lock()

def gen(start, end):
    return bytes(((i * 7 + 3) & 0xFF) for i in range(start, end))

DATA = gen(0, SIZE)

class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def do_GET(self):
        scen = self.path.strip("/").split("/")[0]
        with lock:
            n = counts[scen] = counts.get(scen, 0) + 1
        rng = self.headers.get("Range")
        print(f"REQ {scen} {n} range={rng}", flush=True)

        if scen == "e404":
            return self.simple(404)
        if scen == "always503":
            return self.simple(503)
        if scen == "e503" and n <= 2:
            return self.simple(503)
        if scen == "huge":
            self.send_response(200)
            self.send_header("Content-Length", str(10**15))
            self.end_headers()
            self.close_connection = True
            return

        start = 0
        if rng and rng.startswith("bytes="):
            start = int(rng[6:].split("-")[0])
            if start >= SIZE:
                return self.simple(416)
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {start}-{SIZE - 1}/{SIZE}")
        else:
            self.send_response(200)
        self.send_header("Content-Length", str(SIZE - start))
        self.send_header("Content-Type", "application/octet-stream")
        self.end_headers()

        cut = None
        if scen == "drop" and n == 1:
            cut = 3 * 1024 * 1024  # close mid-stream, like the CDN after an idle pause
        delay = 0.02 if scen == "slow" else 0.0
        pos = start
        try:
            while pos < SIZE:
                end = min(SIZE, pos + 64 * 1024)
                if cut is not None and end > cut:
                    self.wfile.write(DATA[pos:cut])
                    self.wfile.flush()
                    self.close_connection = True
                    return
                self.wfile.write(DATA[pos:end])
                pos = end
                if delay:
                    time.sleep(delay)
        except (ConnectionError, OSError):
            self.close_connection = True

    def simple(self, code):
        self.send_response(code)
        self.send_header("Content-Length", "0")
        self.end_headers()

class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True

if __name__ == "__main__":
    port = int(sys.argv[1])
    print(f"READY {port} size={SIZE}", flush=True)
    S(("127.0.0.1", port), H).serve_forever()
