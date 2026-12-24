#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Makes the credentials for a test run against spec_server.py. They're for tests only: every private key is in the folder.

Usage: make_creds.py <folder> [--host NAME] [--port N]

Writes a CA, a server certificate for --host, a device's certificate (device.*) for a run without enrollment, and an
enrollment key: its claim certificate (claim.*), tracegale.conf as the web app gives it, and the token in token.txt.
Needs the openssl command.
"""
import argparse
import base64
import ipaddress
import secrets
import subprocess
import tempfile
from pathlib import Path

# A P-256 public key in DER: this, and then the 65 bytes of the uncompressed point.
SPKI_PREFIX = bytes.fromhex("3059301306072a8648ce3d020106082a8648ce3d030107034200")


def openssl(*args, data=None):
    return subprocess.run(["openssl", *map(str, args)], input=data, check=True, capture_output=True).stdout


def make_ca(folder):
    openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", folder / "ca.key")
    openssl("req", "-x509", "-new", "-key", folder / "ca.key", "-subj", "/CN=Tracegale test CA", "-days", 3650, "-sha256",
            "-out", folder / "ca.pem")


def issue(folder, common_name, public_key, alt_name=None):
    """Returns a certificate, in DER, that the folder's CA signs for someone else's P-256 public key: for a server if it has the name
    that devices connect to, otherwise for a client, as the product's server does."""
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / "public.der").write_bytes(SPKI_PREFIX + public_key)
        (tmp / "ext").write_text("basicConstraints=CA:FALSE\n" + (f"extendedKeyUsage=serverAuth\nsubjectAltName={alt_name}\n"
                                                                 if alt_name else "extendedKeyUsage=clientAuth\n"))
        # A request must be signed by its own key, which only the device has. So one with a key made here is signed, and
        # openssl puts the device's public key in the certificate instead.
        openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", tmp / "any.key")
        openssl("req", "-new", "-key", tmp / "any.key", "-subj", f"/CN={common_name}", "-out", tmp / "csr")
        openssl("pkey", "-pubin", "-inform", "DER", "-in", tmp / "public.der", "-out", tmp / "public.pem")
        return openssl("x509", "-req", "-in", tmp / "csr", "-CA", folder / "ca.pem", "-CAkey", folder / "ca.key", "-set_serial",
                       f"0x{secrets.token_hex(15)}", "-days", 3650, "-sha256", "-extfile", tmp / "ext", "-force_pubkey",
                       tmp / "public.pem", "-outform", "DER")


def public_key(key):
    return openssl("pkey", "-in", key, "-pubout", "-outform", "DER")[-65:]


def make(folder, name, common_name, alt_name=None):
    """Writes name.key, name.pem and name.der."""
    key = folder / f"{name}.key"
    openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", key)
    der = issue(folder, common_name, public_key(key), alt_name)
    (folder / f"{name}.der").write_bytes(der)
    (folder / f"{name}.pem").write_bytes(openssl("x509", "-inform", "DER", data=der))
    return der


IMPOSTORS = ("name", "ca", "device")


def make_impostor(folder, kind):
    """Makes the certificate of a server that isn't the devices' own, so that they must refuse it. Returns its path without the ending.

    name    from the devices' CA, for another server's name
    ca      for the right name, from another CA
    device  a device's own, from the same CA too: whoever takes one device apart has its key
    """
    if kind == "name":
        make(folder, "impostor-name", "another-server.example", "DNS:another-server.example")
    elif kind == "device":
        make(folder, "impostor-device", f"dev-{secrets.token_hex(16)}")
    else:
        names = openssl("x509", "-in", folder / "server.pem", "-noout", "-ext", "subjectAltName").decode()
        other = folder / "impostor-ca"
        other.mkdir(exist_ok=True)
        make_ca(other)
        make(other, "impostor-ca", "impostor", names.split("\n")[1].strip().replace("IP Address:", "IP:"))
        return other / "impostor-ca"
    return folder / f"impostor-{kind}"


def private_scalar(key):
    """The 32-byte private value, which is what a token holds."""
    der = openssl("ec", "-in", key, "-outform", "DER", "-no_public")
    # ECPrivateKey: SEQUENCE { INTEGER 1, OCTET STRING of 32 bytes, ... }
    at = der.index(b"\x02\x01\x01\x04\x20") + 5
    return der[at:at + 32]


def make_all(folder, host, port=8443):
    folder.mkdir(parents=True, exist_ok=True)
    make_ca(folder)
    try:
        alt_name = f"IP:{ipaddress.ip_address(host)}"
    except ValueError:
        alt_name = f"DNS:{host}"
    make(folder, "server", host, alt_name)
    make(folder, "device", f"dev-{secrets.token_hex(16)}")
    claim = make(folder, "claim", f"enroll-{secrets.token_hex(16)}")
    ca = openssl("x509", "-in", folder / "ca.pem", "-outform", "DER")
    token = "tge_" + base64.urlsafe_b64encode(private_scalar(folder / "claim.key")).decode().rstrip("=")
    (folder / "token.txt").write_text(token + "\n")
    (folder / "tracegale.conf").write_text(
        "# An enrollment key for tests, made by make_creds.py.\n"
        "CONFIG_TRACEGALE_ENROLL=y\n"
        f'CONFIG_TRACEGALE_SERVER_HOST="{host}"\n'
        f"CONFIG_TRACEGALE_SERVER_PORT_HTTPS={port}\n"
        "CONFIG_TRACEGALE_SERVER_PORT_MQTT=8883\n"
        f'CONFIG_TRACEGALE_SERVER_CA="{base64.b64encode(ca).decode()}"\n'
        f'CONFIG_TRACEGALE_ENROLL_CERT="{base64.b64encode(claim).decode()}"\n')
    return token


def main():
    p = argparse.ArgumentParser(description="Makes credentials for tests with spec_server.py.")
    p.add_argument("folder", type=Path)
    p.add_argument("--host", default="localhost", help="the name or address devices connect to")
    p.add_argument("--port", type=int, default=8443, help="the port written to tracegale.conf")
    a = p.parse_args()
    make_all(a.folder, a.host, a.port)
    print(f"Made test credentials in {a.folder}: tracegale.conf, and the token in token.txt.")


if __name__ == "__main__":
    main()
