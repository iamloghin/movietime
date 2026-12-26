#!/usr/bin/env python3
"""Sign a Tizen .tpk with a local developer author and distributor certificate.

The private origin-build signer is not in this tree. This writes the same two
files Tizen Studio adds: author-signature.xml and signature1.xml (W3C XML
Digital Signatures for Widgets: exclusive C14N, RSA-SHA512, SHA-512 digests).
Certificates live under $ORIGIN_BUILD/tizen/certs and are never committed.
"""
import base64, hashlib, os, sys, tempfile, uuid, zipfile
from datetime import datetime, timedelta, timezone
from urllib.parse import quote

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa
from cryptography.x509.oid import NameOID
from lxml import etree

DS = "http://www.w3.org/2000/09/xmldsig#"
DSP = "http://www.w3.org/2009/xmldsig-properties"
C14N = "http://www.w3.org/2001/10/xml-exc-c14n#"
SIGALG = "http://www.w3.org/2001/04/xmldsig-more#rsa-sha512"
DIGALG = "http://www.w3.org/2001/04/xmlenc#sha512"


def cert_dir():
    root = os.environ.get("ORIGIN_BUILD") or os.path.expanduser("~/origin-build")
    d = os.path.join(root, "tizen", "certs")
    os.makedirs(d, exist_ok=True)
    return d


def load_or_make(name):
    d = cert_dir()
    key_path = os.path.join(d, name + ".key.pem")
    cert_path = os.path.join(d, name + ".cert.pem")
    if os.path.isfile(key_path) and os.path.isfile(cert_path):
        key = serialization.load_pem_private_key(open(key_path, "rb").read(), password=None)
        cert = x509.load_pem_x509_certificate(open(cert_path, "rb").read())
        return key, cert
    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    subject = issuer = x509.Name([
        x509.NameAttribute(NameOID.COUNTRY_NAME, "RO"),
        x509.NameAttribute(NameOID.ORGANIZATION_NAME, "Stremio Original"),
        x509.NameAttribute(NameOID.COMMON_NAME, "Stremio Original " + name),
    ])
    now = datetime.now(timezone.utc)
    cert = (
        x509.CertificateBuilder()
        .subject_name(subject)
        .issuer_name(issuer)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(now - timedelta(days=1))
        .not_valid_after(now + timedelta(days=3650))
        .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
        .sign(key, hashes.SHA256())
    )
    open(key_path, "wb").write(key.private_bytes(
        serialization.Encoding.PEM, serialization.PrivateFormat.TraditionalOpenSSL,
        serialization.NoEncryption()))
    open(cert_path, "wb").write(cert.public_bytes(serialization.Encoding.PEM))
    os.chmod(key_path, 0o600)
    return key, cert


def is_sig(name):
    base = os.path.basename(name)
    if base == "author-signature.xml":
        return True
    if base.startswith("signature") and base.endswith(".xml"):
        mid = base[len("signature"):-4]
        return mid.isdigit() and not mid.startswith("0")
    return False


def file_digest(path):
    h = hashlib.sha512()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return base64.b64encode(h.digest()).decode("ascii")


def c14n(el):
    return etree.tostring(el, method="c14n", exclusive=True, with_comments=False)


def make_signature(root, files, role, sig_id, key, cert):
    nsmap = {None: DS, "dsp": DSP}
    sig = etree.Element("{%s}Signature" % DS, nsmap=nsmap)
    sig.set("Id", sig_id)
    signed = etree.SubElement(sig, "{%s}SignedInfo" % DS)
    etree.SubElement(signed, "{%s}CanonicalizationMethod" % DS).set("Algorithm", C14N)
    etree.SubElement(signed, "{%s}SignatureMethod" % DS).set("Algorithm", SIGALG)
    for rel, path in files:
        ref = etree.SubElement(signed, "{%s}Reference" % DS)
        ref.set("URI", quote(rel, safe=""))
        etree.SubElement(ref, "{%s}DigestMethod" % DS).set("Algorithm", DIGALG)
        etree.SubElement(ref, "{%s}DigestValue" % DS).text = file_digest(path)
    prop_ref = etree.SubElement(signed, "{%s}Reference" % DS)
    prop_ref.set("URI", "#prop")
    transforms = etree.SubElement(prop_ref, "{%s}Transforms" % DS)
    etree.SubElement(transforms, "{%s}Transform" % DS).set("Algorithm", C14N)
    etree.SubElement(prop_ref, "{%s}DigestMethod" % DS).set("Algorithm", DIGALG)
    digest_el = etree.SubElement(prop_ref, "{%s}DigestValue" % DS)

    obj = etree.SubElement(sig, "{%s}Object" % DS)
    obj.set("Id", "prop")
    props = etree.SubElement(obj, "{%s}SignatureProperties" % DS)
    p1 = etree.SubElement(props, "{%s}SignatureProperty" % DS)
    p1.set("Id", "profile"); p1.set("Target", "#" + sig_id)
    etree.SubElement(p1, "{%s}Profile" % DSP).set("URI", "http://www.w3.org/ns/widgets-digsig#profile")
    p2 = etree.SubElement(props, "{%s}SignatureProperty" % DS)
    p2.set("Id", "role"); p2.set("Target", "#" + sig_id)
    role_uri = "http://www.w3.org/ns/widgets-digsig#role-author" if role == "author" else "http://www.w3.org/ns/widgets-digsig#role-distributor"
    etree.SubElement(p2, "{%s}Role" % DSP).set("URI", role_uri)
    p3 = etree.SubElement(props, "{%s}SignatureProperty" % DS)
    p3.set("Id", "identifier"); p3.set("Target", "#" + sig_id)
    etree.SubElement(p3, "{%s}Identifier" % DSP).text = uuid.uuid4().hex

    # digest of the properties object, exclusive-c14n, after the tree is attached
    digest_el.text = base64.b64encode(hashlib.sha512(c14n(obj)).digest()).decode("ascii")

    signed_c14n = c14n(signed)
    signature = key.sign(signed_c14n, padding.PKCS1v15(), hashes.SHA512())
    etree.SubElement(sig, "{%s}SignatureValue" % DS).text = base64.b64encode(signature).decode("ascii")
    ki = etree.SubElement(sig, "{%s}KeyInfo" % DS)
    xd = etree.SubElement(ki, "{%s}X509Data" % DS)
    der = cert.public_bytes(serialization.Encoding.DER)
    etree.SubElement(xd, "{%s}X509Certificate" % DS).text = base64.b64encode(der).decode("ascii")
    # KeyInfo must sit before Object, as Tizen writes it
    sig.remove(ki)
    sig.insert(list(sig).index(obj), ki)
    return etree.tostring(sig, xml_declaration=True, encoding="UTF-8", standalone=False)


def collect(root):
    out = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames.sort(); filenames.sort()
        for fn in filenames:
            path = os.path.join(dirpath, fn)
            rel = os.path.relpath(path, root).replace(os.sep, "/")
            if is_sig(rel):
                continue
            out.append((rel, path))
    out.sort(key=lambda x: x[0])
    return out


def sign(src, dst):
    author_key, author_cert = load_or_make("author")
    dist_key, dist_cert = load_or_make("distributor")
    with tempfile.TemporaryDirectory() as tmp:
        with zipfile.ZipFile(src) as z:
            z.extractall(tmp)
        for dirpath, _, filenames in os.walk(tmp):
            for fn in filenames:
                if is_sig(fn):
                    os.remove(os.path.join(dirpath, fn))
        files = collect(tmp)
        author_xml = make_signature(tmp, files, "author", "AuthorSignature", author_key, author_cert)
        author_path = os.path.join(tmp, "author-signature.xml")
        open(author_path, "wb").write(author_xml)
        dist_files = files + [("author-signature.xml", author_path)]
        dist_files.sort(key=lambda x: x[0])
        dist_xml = make_signature(tmp, dist_files, "distributor", "DistributorSignature", dist_key, dist_cert)
        open(os.path.join(tmp, "signature1.xml"), "wb").write(dist_xml)
        if os.path.exists(dst):
            os.remove(dst)
        with zipfile.ZipFile(dst, "w", compression=zipfile.ZIP_DEFLATED) as z:
            for dirpath, dirnames, filenames in os.walk(tmp):
                dirnames.sort(); filenames.sort()
                for fn in filenames:
                    path = os.path.join(dirpath, fn)
                    rel = os.path.relpath(path, tmp).replace(os.sep, "/")
                    z.write(path, rel)
    print("signed", dst)


def main():
    if len(sys.argv) != 3:
        print("usage: sign-tpk.py <in.tpk> <out.tpk>", file=sys.stderr)
        sys.exit(2)
    sign(sys.argv[1], sys.argv[2])


if __name__ == "__main__":
    main()
