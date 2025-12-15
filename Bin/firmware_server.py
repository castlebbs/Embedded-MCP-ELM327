#!/usr/bin/env python3
import http.server
import socketserver
import sys

PORT = 80  # default port
if len(sys.argv) > 1:
    PORT = int(sys.argv[1])

Handler = http.server.SimpleHTTPRequestHandler

class SingleRequestTCPServer(socketserver.TCPServer):
    allow_reuse_address = True

    def handle_request(self):
        """Handle a single request and then stop."""
        super().handle_request()
        print("Request served, exiting.")
        self.server_close()
        sys.exit(0)

with SingleRequestTCPServer(("", PORT), Handler) as httpd:
    print(f"Serving HTTP on port {PORT} (single request)...")
    httpd.handle_request()
