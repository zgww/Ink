"""Run the native integration test with two locally served catalog pages."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import subprocess
import sys
import threading


class Catalog(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path not in ('/', '/next'):
            self.send_error(404)
            return
        first = self.path == '/'
        link = '/next' if first else 'https://example.invalid/blocked'
        rows = ''.join(f'<tr><td><a href="/item/{n}">商品 {n}</a></td><td>{n * 10}</td></tr>'
                       for n in ([1, 2] if first else [3, 4]))
        body = (f'<table><tr><th>名称</th><th>价格</th></tr>{rows}</table>'
                f'<a rel="next" href="{link}">下一页</a>').encode('utf-8')
        self.send_response(200)
        self.send_header('Content-Type', 'text/html; charset=utf-8')
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)


with ThreadingHTTPServer(('127.0.0.1', 0), Catalog) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        sys.exit(subprocess.call([sys.argv[1], f'http://127.0.0.1:{server.server_port}/']))
    finally:
        server.shutdown()
