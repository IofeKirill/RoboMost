"""Compiler for a single trusted user on loopback only. No robot access."""
from functools import partial
from pathlib import Path
from http.server import SimpleHTTPRequestHandler,ThreadingHTTPServer
import sys,webbrowser,urllib.parse,http.client
ROOT=Path(__file__).resolve().parent/'Web'
PORT=8120
import json, tempfile, subprocess, os, re, threading, secrets, time, runpy
HERE=ROOT.parent
TOKEN=secrets.token_urlsafe(32)
LOCK=threading.Lock()
import base64,hashlib
make=runpy.run_path(str(HERE/'compile.py'))['make']
class Web(SimpleHTTPRequestHandler):
    extensions_map={**SimpleHTTPRequestHandler.extensions_map, '.js':'application/javascript','.css':'text/css','.wasm':'application/wasm','.html':'text/html; charset=utf-8','.json':'application/json','.glb':'model/gltf-binary','.svg':'image/svg+xml','.woff2':'font/woff2'}
    def reply(self,status,**data):
        buf=json.dumps(data,ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header('Content-Type','application/json; charset=utf-8')
        self.send_header('Content-Length',str(len(buf)))
        self.send_header('Cache-Control','no-store')
        self.end_headers();self.wfile.write(buf)
    def local(self):
        return self.headers.get('Host') in (f'127.0.0.1:{PORT}',f'localhost:{PORT}') and self.client_address[0]=='127.0.0.1'
    def do_GET(self):
        if self.path!='/api/compile':return super().do_GET()
        if not self.local() or self.headers.get('Sec-Fetch-Site')!='same-origin' or self.headers.get('X-RoboMost')!='browser':return self.send_error(403)
        self.reply(200,key=TOKEN)
    def do_POST(self):
        if not self.local() or self.path!='/api/compile' or self.headers.get('Origin')!='http://'+self.headers['Host'] or self.headers.get('Sec-Fetch-Site')!='same-origin' or self.headers.get('X-RoboMost')!=TOKEN or self.headers.get_content_type()!='application/json':
            return self.send_error(403)
        if not LOCK.acquire(False):return self.reply(409,error='Идёт подготовка другой программы.')
        try:
            n=int(self.headers.get('Content-Length','0'))
            if not 0<n<=1024*1024:return self.send_error(413)
            self.connection.settimeout(30)
            job=json.loads(self.rfile.read(n).decode('utf-8'))
            if not isinstance(job,dict):raise ValueError('Ожидалось описание программы.')
            kind,data=make(job)
            self.reply(200,kind=kind,bytes=base64.b64encode(data).decode('ascii'),sha256=hashlib.sha256(data).hexdigest())
        except (ValueError,TypeError,SyntaxError,RecursionError) as e:
            self.reply(400,error=str(e))
        except (ConnectionError,TimeoutError):pass
        except Exception as e:
            print('RoboMost Web:',repr(e),flush=True)
            self.reply(500,error='Ошибка сборки. Проверь распаковку архива и окно Start-Web.')
        finally:LOCK.release()
    def send_head(self):
        if self.headers.get("Host") not in (f'127.0.0.1:{PORT}',f'localhost:{PORT}'):
            self.send_error(403);return
        path=Path(self.translate_path(self.path)).resolve()
        if not path.is_relative_to(ROOT) or ':' in urllib.parse.unquote(urllib.parse.urlsplit(self.path).path):
            self.send_error(403);return
        return super().send_head()
    def list_directory(self,path):self.send_error(404)
    def end_headers(self):
        for h,v in [('Cross-Origin-Opener-Policy','same-origin'),('Cross-Origin-Embedder-Policy','require-corp'),('Cross-Origin-Resource-Policy','same-origin'),('X-Content-Type-Options','nosniff'),('Content-Security-Policy',"frame-ancestors 'self'; connect-src 'self' data: blob:; object-src 'none'; form-action 'none'"),('Cache-Control','no-cache')]:self.send_header(h,v)
        super().end_headers()
    def log_message(self,fmt,*args):
        if args and str(args[1:2]) not in ("('200',)", "('304',)"):super().log_message(fmt,*args)
if __name__=='__main__':
    url=f'http://127.0.0.1:{PORT}/'
    if '--forma' in sys.argv:url+='roboforma/editor.html'
    try:
        listener=ThreadingHTTPServer(('127.0.0.1',PORT),partial(Web,directory=str(ROOT)))
    except OSError:
        conn=http.client.HTTPConnection('127.0.0.1',PORT,timeout=2)
        conn.request('GET','/index.html')
        if conn.getresponse().read(65536)!=(ROOT/'index.html').read_bytes():raise RuntimeError('Порт 8120 занят. Закрой предыдущее окно Start-Web и запусти снова.')
        if '--no-browser' not in sys.argv:webbrowser.open(url)
        sys.exit(0)
    with listener as server:
        print('RoboMost Web 2.0.0  |  '+url+'   |   Ctrl+C to stop',flush=True)
        if '--no-browser' not in sys.argv:webbrowser.open(url)
        try:server.serve_forever()
        except KeyboardInterrupt:pass
