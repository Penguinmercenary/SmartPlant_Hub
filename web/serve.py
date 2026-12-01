#!/usr/bin/env python3
"""
SmartPlant frontend dev server.

Why not `python -m http.server`:
  On Windows the registry maps .js to text/plain, and Python's mimetypes reads
  that registry. http.server then serves .js as plain text, and browsers REFUSE
  to execute ES modules with a non-JS MIME type. Symptom: the 3D view hangs and
  the console says "Expected a JavaScript module script but the server responded
  with a MIME type of text/plain".

This script pins the MIME types and disables caching (so an edit + refresh shows).

Usage:
    python serve.py [port]     # default 5173
"""

import http.server
import os
import socketserver
import sys
import threading
import time
import webbrowser

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 5173

os.chdir(os.path.dirname(os.path.abspath(__file__)))


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".js": "text/javascript; charset=utf-8",
        ".mjs": "text/javascript; charset=utf-8",
        ".json": "application/json; charset=utf-8",
        ".html": "text/html; charset=utf-8",
        ".css": "text/css; charset=utf-8",
        ".svg": "image/svg+xml",
    }

    def end_headers(self):
        self.send_header("Cache-Control", "no-store, max-age=0")
        super().end_headers()

    def log_message(self, fmt, *args):
        sys.stdout.write("  %s\n" % (fmt % args))
        sys.stdout.flush()


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


def open_browser():
    time.sleep(1.0)
    url = "http://localhost:%d" % PORT
    try:
        webbrowser.open(url)
    except Exception:
        pass


if __name__ == "__main__":
    threading.Thread(target=open_browser, daemon=True).start()
    try:
        httpd = Server(("", PORT), Handler)
    except OSError as e:
        print("")
        print("  [启动失败] 端口 %d 被占用了（%s）" % (PORT, e))
        print("  八成是之前那个 `python -m http.server` 还开着 —— 关掉它再跑。")
        print("  或者换个端口：  python serve.py 5174")
        print("")
        input("  按回车关闭…")
        sys.exit(1)

    with httpd:
        print("=" * 56)
        print("  SmartPlant web  ->  http://localhost:%d" % PORT)
        print("  下面每行是一个请求。关掉这个窗口即停止服务。")
        print("=" * 56)
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\n已停止")
