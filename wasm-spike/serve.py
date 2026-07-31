#!/usr/bin/env python3
"""Static server for the Phase 0 spikes.

The pthreads build needs SharedArrayBuffer, which browsers only enable under
cross-origin isolation. That means these two headers on every response:

    Cross-Origin-Opener-Policy: same-origin
    Cross-Origin-Embedder-Policy: require-corp

This is the hosting constraint called out in docs/wasm-port-plan.md -- a plain
static host or file:// URL will not work.

    ./serve.py [port]              default 8080, serves ./out
    ./serve.py [port] --no-coop    omit the isolation headers

The Asyncify/fiber spikes need NO SharedArrayBuffer and therefore no isolation.
Serve those with --no-coop: if they still run, that proves the port can be
hosted on any plain static file server, which is the main practical win over
the pthreads route.
"""
import http.server
import os
import socketserver
import sys

args = [a for a in sys.argv[1:] if not a.startswith("-")]
ISOLATE = "--no-coop" not in sys.argv

PORT = int(args[0]) if args else 8080
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "out")


class CrossOriginIsolatedHandler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=ROOT, **kwargs)

    def end_headers(self):
        if ISOLATE:
            self.send_header("Cross-Origin-Opener-Policy", "same-origin")
            self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
            self.send_header("Cross-Origin-Resource-Policy", "cross-origin")
        # spikes are rebuilt constantly; never let the browser cache them
        self.send_header("Cache-Control", "no-store")
        super().end_headers()


class ReusableTCPServer(socketserver.TCPServer):
    allow_reuse_address = True
    daemon_threads = True


if __name__ == "__main__":
    if not os.path.isdir(ROOT):
        sys.exit(f"no build output at {ROOT} -- run ./build.sh first")

    with ReusableTCPServer(("0.0.0.0", PORT), CrossOriginIsolatedHandler) as httpd:
        print(f"serving {ROOT} on http://0.0.0.0:{PORT} "
              f"(COOP/COEP {'enabled' if ISOLATE else 'DISABLED'})")
        print(f"  fiber spike: http://localhost:{PORT}/spike-fiber-canvas.html")
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\nstopped")
