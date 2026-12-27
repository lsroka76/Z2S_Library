#!/usr/bin/env python3
"""
Generate examples/Z2S_Gateway/z2s_tls_roots.h: the root certificates that
z2s.http({verify = true}) trusts, as constant BearSSL trust anchors (name and
public key only, so they stay in flash and need no RAM).

Source: Mozilla's CA list from the Python package "certifi". ROOTS below picks
the CAs that home automation services, clouds and Polish sites use.

  pip install certifi cryptography
  python3 tools/gen_tls_roots.py

Run it again (with a new certifi) when a CA adds or replaces a root, and commit
the header. A root missing from Mozilla's list stops the script: remove it from
ROOTS then, it is no longer trusted.
"""

import os
import warnings

import certifi
from cryptography import x509
from cryptography.hazmat.primitives.asymmetric import ec, rsa

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "examples", "Z2S_Gateway", "z2s_tls_roots.h")

# (common name, organizational unit or None): the OU tells the GlobalSign roots apart
ROOTS = [
    ("ISRG Root X1", None),                       # Let's Encrypt
    ("ISRG Root X2", None),
    ("DigiCert Global Root G2", None),
    ("DigiCert Global Root G3", None),
    ("DigiCert TLS RSA4096 Root G5", None),
    ("DigiCert TLS ECC P384 Root G5", None),
    ("GTS Root R1", None),                        # Google
    ("GTS Root R3", None),
    ("GTS Root R4", None),
    ("GlobalSign", "GlobalSign Root CA - R3"),
    ("GlobalSign", "GlobalSign Root CA - R6"),
    ("GlobalSign", "GlobalSign ECC Root CA - R4"),
    ("GlobalSign", "GlobalSign ECC Root CA - R5"),
    ("GlobalSign Root R46", None),
    ("GlobalSign Root E46", None),
    ("Amazon Root CA 1", None),
    ("Amazon Root CA 2", None),
    ("Amazon Root CA 3", None),
    ("Amazon Root CA 4", None),
    ("Starfield Services Root Certificate Authority - G2", None),   # Amazon
    ("USERTrust RSA Certification Authority", None),                # Sectigo
    ("USERTrust ECC Certification Authority", None),
    ("Sectigo Public Server Authentication Root R46", None),
    ("Sectigo Public Server Authentication Root E46", None),
    ("Go Daddy Root Certificate Authority - G2", None),
    ("Microsoft RSA Root Certificate Authority 2017", None),
    ("Microsoft ECC Root Certificate Authority 2017", None),
    ("SSL.com Root Certification Authority RSA", None),
    ("SSL.com TLS RSA Root CA 2022", None),
    ("SSL.com TLS ECC Root CA 2022", None),
    ("Certum Trusted Network CA", None),
    ("Certum Trusted Network CA 2", None),
    ("Certum Trusted Root CA", None),
    ("Certum EC-384 CA", None),
]

CURVES = {"secp256r1": "BR_EC_secp256r1", "secp384r1": "BR_EC_secp384r1"}


def attr(cert, oid):
    found = cert.subject.get_attributes_for_oid(oid)
    return found[0].value if found else None


def int_bytes(n: int) -> bytes:
    return n.to_bytes((n.bit_length() + 7) // 8, "big")


def c_bytes(name: str, data: bytes) -> str:
    rows = [", ".join(f"0x{b:02x}" for b in data[i:i + 16])
            for i in range(0, len(data), 16)]
    return f"const uint8_t {name}[] = {{\n  " + ",\n  ".join(rows) + "};\n"


def main() -> None:
    warnings.filterwarnings("ignore")
    with open(certifi.where(), "rb") as f:
        certs = x509.load_pem_x509_certificates(f.read())

    arrays, anchors, size = [], [], 0
    for k, (cn, ou) in enumerate(ROOTS):
        hits = [c for c in certs
                if attr(c, x509.NameOID.COMMON_NAME) == cn and
                (ou is None or attr(c, x509.NameOID.ORGANIZATIONAL_UNIT_NAME) == ou)]
        if len(hits) != 1:
            raise SystemExit(f"{cn} / {ou}: {len(hits)} certificates in Mozilla's list")
        cert = hits[0]
        key = cert.public_key()
        dn = cert.subject.public_bytes()
        label = f"{ou or cn}, until {cert.not_valid_after_utc:%Y-%m-%d}"
        arrays.append(f"// {label}\n" + c_bytes(f"DN{k}", dn))
        size += len(dn)
        dn_ref = f"{{(unsigned char *)DN{k}, sizeof(DN{k})}}"
        if isinstance(key, rsa.RSAPublicKey):
            pub = key.public_numbers()
            n, e = int_bytes(pub.n), int_bytes(pub.e)
            # e right after n: the linker puts arrays of up to 8 bytes in RAM
            arrays.append(c_bytes(f"N{k}", n + e))
            size += len(n) + len(e)
            anchors.append(
                f"  {{{dn_ref}, BR_X509_TA_CA, {{BR_KEYTYPE_RSA, {{.rsa = "
                f"{{(unsigned char *)N{k}, {len(n)}, (unsigned char *)N{k} + {len(n)}, {len(e)}}}}}}}}},")
        elif isinstance(key, ec.EllipticCurvePublicKey):
            from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
            q = key.public_bytes(Encoding.X962, PublicFormat.UncompressedPoint)
            arrays.append(c_bytes(f"Q{k}", q))
            size += len(q)
            anchors.append(
                f"  {{{dn_ref}, BR_X509_TA_CA, {{BR_KEYTYPE_EC, {{.ec = "
                f"{{{CURVES[key.curve.name]}, (unsigned char *)Q{k}, sizeof(Q{k})}}}}}}}},")
        else:
            raise SystemExit(f"{cn}: unknown key type")

    size += len(anchors) * 32   # sizeof(br_x509_trust_anchor), 32-bit
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(
            "// Generated by tools/gen_tls_roots.py - do not edit.\n"
            f"// {len(anchors)} root certificates from Mozilla's list (certifi {certifi.__version__}),\n"
            f"// about {size} B of flash.\n"
            "// Only for z2s_tls_verify.cpp.\n\n#pragma once\n\n"
            "namespace z2s_tls_roots {\n\n" + "\n".join(arrays) +
            "\nconst br_x509_trust_anchor ANCHORS[] = {\n" + "\n".join(anchors) +
            f"\n}};\nconstexpr size_t COUNT = {len(anchors)};\n\n"
            "}  // namespace z2s_tls_roots\n")
    print(f"{OUT}: {len(anchors)} roots, about {size} B")


if __name__ == "__main__":
    main()
