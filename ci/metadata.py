import os, subprocess as sp,zipfile,tarfile,json,io,base64,hashlib,xml.etree.ElementTree as ET,glob
def out(*args):
 return sp.check_output(args,stderr=sp.DEVNULL)
def compare(f):
 if f.endswith('.apk'):
  tools=os.environ['ANDROID_HOME']+'/build-tools/35.0.0/'
  data=out(tools+'aapt','dump','badging',f).decode(errors='replace').splitlines()
  print(data[0][:165], 'debuggable',any('application-debuggable' in x for x in data))
  print([x for x in out(tools+'apksigner','verify','--print-certs',f).decode().splitlines() if 'certificate SHA-256 digest:' in x])
  names=zipfile.ZipFile(f).namelist()
 elif f.endswith('.tpk'):
  z=zipfile.ZipFile(f);names=z.namelist()
  print('manifest',ET.fromstring(z.read('tizen-manifest.xml')).attrib)
  for n in names:
   if n in ('author-signature.xml','signature1.xml'):
    print(n,[hashlib.sha256(base64.b64decode(el.text)).hexdigest() for el in ET.fromstring(z.read(n)).iter() if el.tag.endswith('X509Certificate')])
 else:
  names=out('ar','t',f).decode().splitlines()
  data=next(n for n in names if n.startswith('data.tar'))
  t=tarfile.open(fileobj=io.BytesIO(out('ar','p',f,data)))
  names=t.getnames()
  for n in names:
   if n.endswith('/appinfo.json'):
    info=json.load(t.extractfile(n));print('appinfo',info.get('id'),info.get('version'))
  print('IPK members',out('ar','t',f).decode().splitlines())
 print('libs',sorted(set(os.path.basename(n) for n in names if n.endswith('.so'))))
for f in sorted(glob.glob('stable/*')+glob.glob('candidate/*')):
 print('FILE',f,os.path.getsize(f))
 try: compare(f)
 except Exception as e: print('audit-error',type(e).__name__,str(e)[:110])
