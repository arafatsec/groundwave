"""Preview the web UI on a PC with a simulated node (no hardware needed).

    python tools/ui_preview.py          (from the firmware/ folder)
    then open http://localhost:8765

Edits in web/ show up on reload. Type "fail" in a message to see a failed send.
"""
import http.server
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB = os.path.join(ROOT, "web")
MOCK = os.path.join(ROOT, "tools", "mock_ws.js")
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
TYPES = {".html": "text/html", ".css": "text/css", ".js": "application/javascript"}


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/":
            path = "/index.html"
        if path == "/mock_ws.js":
            file = MOCK
        else:
            file = os.path.normpath(os.path.join(WEB, path.lstrip("/")))
            if not file.startswith(WEB) or not os.path.isfile(file):
                self.send_error(404)
                return
        with open(file, "rb") as f:
            body = f.read()
        if path == "/index.html":
            body = body.replace(b'<script src="/script.js">', b'<script src="/mock_ws.js"></script>\n<script src="/script.js">')
        self.send_response(200)
        self.send_header("Content-Type", TYPES.get(os.path.splitext(file)[1], "application/octet-stream"))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    print(f"UI preview with simulated node: http://localhost:{PORT}")
    http.server.ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
