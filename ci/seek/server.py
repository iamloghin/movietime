from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os, time
size=os.path.getsize("movie.mp4")
class Handler(BaseHTTPRequestHandler):
 def log_message(self,*a): pass
 def do_HEAD(self): self.do_GET()
 def do_GET(self):
  path=self.path.split('?')[0]
  expired=os.path.exists("expired")
  rg=self.headers.get("Range","bytes=0-")
  print(self.command,path,rg,"expired" if expired else "valid",flush=True)
  if path.endswith("/start"):
   self.send_response(404 if expired else 302)
   if not expired: self.send_header("Location","http://127.0.0.1:18181"+path[:-5]+"cdn.mp4")
   self.send_header("Content-Length","0");self.send_header("Cache-Control","no-store");self.end_headers();return
  a,b=rg[6:].split("-");a=int(a);b=min(size-1,int(b or size-1))
  if a>=size:self.send_error(416);return
  self.send_response(206 if "Range" in self.headers else 200)
  self.send_header("Content-Type","video/mp4")
  self.send_header("Content-Length",str(b-a+1));self.send_header("Accept-Ranges","bytes")
  if "Range" in self.headers:self.send_header("Content-Range",f"bytes {a}-{b}/{size}")
  self.end_headers()
  if self.command=="HEAD":return
  try:
   with open("movie.mp4","rb") as f:
    f.seek(a)
    while a<=b:
     data=f.read(min(32768,b-a+1))
     if not data:break
     self.wfile.write(data); a+=len(data); time.sleep(.025)
  except OSError:pass
ThreadingHTTPServer(("127.0.0.1",18181),Handler).serve_forever()
