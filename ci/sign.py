#!/usr/bin/env python3
"""Isolated Actions job. Only public output packages and checksums leave this runner."""
import base64, hashlib, hmac, os, pathlib, re, runpy, subprocess, sys, tempfile, zipfile
from xml.etree import ElementTree as ET
from cryptography.hazmat.primitives.serialization import pkcs12, Encoding, PublicFormat
from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.hazmat.primitives import hashes

os.umask(0o077)
password=os.environ.pop("MT_P12_PASSWORD","")
if not password: sys.exit("Missing protected signing password")
bundles={}
for role in ("phone","tv","author","distributor"):
    prefix="MT_"+role.upper()
    fingerprint=os.environ.pop(prefix+"_SHA256","").lower()
    raw=base64.b64decode(os.environ.pop(prefix+"_P12_B64",""),validate=True)
    if not raw or not re.fullmatch("[a-f0-9]{64}",fingerprint):
        sys.exit("Missing bundle or certificate pin for "+role)
    key,cert,chain=pkcs12.load_key_and_certificates(raw,password.encode())
    if not isinstance(key,rsa.RSAPrivateKey) or key.key_size<2048 or not cert:
        sys.exit("Invalid signing key for "+role)
    if cert.public_key().public_numbers()!=key.public_key().public_numbers():
        sys.exit("Mismatched key pair")
    if not hmac.compare_digest(cert.fingerprint(hashes.SHA256()).hex(),fingerprint):
        sys.exit("Certificate pin mismatch for "+role)
    if chain: sys.exit("Developer workflow requires standalone P12 files, not Samsung certificate chains")
    bundles[role]=(key,cert,raw,fingerprint)
    print("Verified",role,"public SHA-256",fingerprint)
if len({b[3] for b in bundles.values()})!=4: sys.exit("Require four distinct certificates")
if len({b[0].public_key().public_numbers().n for b in bundles.values()})!=4: sys.exit("Require distinct keys")
if sys.argv[1:]==["check"]: sys.exit(0)
if sys.argv[1:]!=["sign"]: sys.exit("Expected check or sign")

source=pathlib.Path("unsigned")
out=pathlib.Path("signed")
out.mkdir(exist_ok=False)
tool=pathlib.Path(os.environ["ANDROID_HOME"])/"build-tools"/"35.0.0"
with tempfile.TemporaryDirectory(dir=os.environ["RUNNER_TEMP"]) as tmp:
    for role,name in (("phone","movietime-android.apk"),("tv","movietime-androidtv.apk")):
        key,cert,raw,pin=bundles[role]
        store=pathlib.Path(tmp)/(role+".p12")
        store.write_bytes(raw)
        subprocess.run([tool/"apksigner","sign","--ks",store,"--ks-type","PKCS12","--ks-key-alias",role,
            "--ks-pass","env:LOCAL_PASS","--key-pass","env:LOCAL_PASS","--v4-signing-enabled","false",
            "--out",out/name,source/name],check=True,env={**os.environ,"LOCAL_PASS":password})
        result=subprocess.check_output([tool/"apksigner","verify","--print-certs",out/name],text=True)
        if re.findall(r"certificate SHA-256 digest: ([a-f0-9]+)",result)!=[pin]: sys.exit("Wrong APK signer")
        meta=subprocess.check_output([tool/"aapt","dump","badging",out/name],text=True)
        if "application-debuggable" in meta or "name='app.movietime."+role+"'" not in meta.splitlines()[0]:
            sys.exit("Unexpected APK package or debug variant")
        print(meta.splitlines()[0])
    # Supply the verified keypairs in memory, never call the developer key generator.
    signer=runpy.run_path("tizen/tools/sign-tpk.py")["sign"]
    signer.__globals__["load_or_make"]=lambda name: bundles[name][:2]
    name="movietime-tizen.tpk"
    signer(str(source/name),str(out/name))
    with zipfile.ZipFile(out/name) as z:
        for role,xml in [("author","author-signature.xml"),("distributor","signature1.xml")]:
            root=ET.fromstring(z.read(xml))
            pins=[hashlib.sha256(base64.b64decode(e.text)).hexdigest() for e in root.iter() if e.tag.endswith("X509Certificate")]
            if pins!=[bundles[role][3]]: sys.exit("Wrong Tizen signer")
    name="movietime-webos.ipk"
    (out/name).write_bytes((source/name).read_bytes())
    subprocess.run(["ar","t",out/name],check=True)
    files=sorted(out.iterdir())
    if len(files)!=4: sys.exit("Incorrect release file set")
    with open(out/"SHA256SUMS","w") as checks:
        for f in files:
            checks.write(hashlib.sha256(f.read_bytes()).hexdigest()+"  "+f.name+"\n")
