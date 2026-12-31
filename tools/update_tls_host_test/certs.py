#!/usr/bin/env python3
"""Private CA shaped like GitHub's (Let's Encrypt generation Y), and
z2s_tls_roots.h with its roots, written by the real tools/gen_tls_roots.py.
Usage: certs.py <repository>  (writes into the current directory)"""
import datetime
import sys

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, rsa

NOW = datetime.datetime.now(datetime.timezone.utc)
DAY = datetime.timedelta(days=1)


def key(kind):
    return rsa.generate_private_key(65537, 4096) if kind == "rsa" else ec.generate_private_key(kind())


def cert(name, k, issuer, issuer_key, ca=True, start=-1, days=90, host=None):
    subject = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, name)])
    b = (x509.CertificateBuilder().subject_name(subject)
         .issuer_name(issuer.subject if issuer else subject).public_key(k.public_key())
         .serial_number(x509.random_serial_number())
         .not_valid_before(NOW + start * DAY).not_valid_after(NOW + (start + days) * DAY)
         .add_extension(x509.BasicConstraints(ca, None), True))
    if host:
        b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(host)]), False)
    return b.sign(issuer_key or k, hashes.SHA384())


def pem(*certs):
    return b"".join(c.public_bytes(serialization.Encoding.PEM) for c in certs)


def leaf(file, host, sub, sub_key, *chain, **kw):
    k = key(ec.SECP256R1)
    c = cert(host, k, sub, sub_key, ca=False, host=host, **kw)
    open(file + ".chain", "wb").write(pem(c, sub, *chain))
    open(file + ".key", "wb").write(k.private_bytes(
        serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))


def hierarchy(prefix):
    x1k, x2k, yek, sk = key("rsa"), key(ec.SECP384R1), key(ec.SECP384R1), key(ec.SECP384R1)
    x1 = cert(prefix + " Root X1", x1k, None, None, start=-400, days=4000)
    x2 = cert(prefix + " Root X2", x2k, None, None, start=-400, days=4000)
    x2x = cert(prefix + " Root X2", x2k, x1, x1k, start=-400, days=4000)      # cross-signed
    ye = cert(prefix + " Root YE", yek, x2, x2k, start=-400, days=4000)       # cross-signed
    sub = cert(prefix + " YE2", sk, ye, yek, start=-400, days=4000)
    return x1, x2, x2x, ye, sub, sk


FILES = "release-assets.githubusercontent.com"
x1, x2, x2x, ye, sub, sk = hierarchy("Test")
leaf("gh", "github.com", sub, sk, ye)
leaf("full", "github.com", sub, sk, ye, x2x)       # ends at the RSA root
leaf("cdn", FILES, sub, sk, ye, x2x)
leaf("other", "github.com.example", sub, sk, ye)
leaf("expired", "github.com", sub, sk, ye, start=-100, days=90)

_, _, _, uye, usub, usk = hierarchy("Unknown")
k = key(ec.SECP256R1)
c = None
# one server for both names
sans = [x509.DNSName("github.com"), x509.DNSName(FILES)]
b = (x509.CertificateBuilder().subject_name(x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, "github.com")]))
     .public_key(k.public_key()).serial_number(1).not_valid_before(NOW - DAY).not_valid_after(NOW + 90 * DAY)
     .add_extension(x509.SubjectAlternativeName(sans), False))
raw = k.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
for file, issuer, ik, chain in (("unknown", usub.subject, usk, [usub, uye]),
                                ("self", x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, "github.com")]), k, [])):
    c = b.issuer_name(issuer).sign(ik, hashes.SHA256())
    open(file + ".chain", "wb").write(pem(c, *chain))
    open(file + ".key", "wb").write(raw)

open("roots.pem", "wb").write(pem(x1, x2))
sys.path.insert(0, sys.argv[1] + "/tools")
import gen_tls_roots as g  # noqa: E402
g.certifi.where = lambda: "roots.pem"
g.ROOTS = [("Test Root X1", None), ("Test Root X2", None)]
g.OUT = "z2s_tls_roots.h"
g.main()
