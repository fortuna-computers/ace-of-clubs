"""gemfetch against a Gemini server on this PC (task 17.19b): Python's ssl module serves
gemini:// over TLS, and the board fetches from it over Wi-Fi. Covers the statuses and
meta, a 2 MB body cut at 1 MB, a header without CRLF and one that is too long, the
trust-on-first-use store (new, known, changed, an expired certificate replaced) and the
fingerprint against openssl's.

Skipped unless the board is on Wi-Fi and reaches this PC (as test_tls.py, whose helpers
this file imports). Certificates A and B are self-signed and made at the start; C is
already expired."""

import os
import re
import socket
import ssl
import subprocess
import tempfile
import threading
import time

import test_tls
from run import Skip

GEMFETCH = "/sd/tests/gemfetch"
BODY = "# Hello\n=> /x a link\n"
BIG = b"x" * (2 * 1024 * 1024)

state = {}   # pi address, the three certificates, the server


def self_signed(tmp, name, ip, past=False):
    key, crt = (os.path.join(tmp, f"{name}.{e}") for e in ("key", "pem"))
    when = lambda s: time.strftime("%Y%m%d%H%M%SZ", time.gmtime(time.time() + s))
    dates = (["-not_before", "20200101000000Z", "-not_after", "20210101000000Z"] if past
             else ["-not_before", when(-120), "-not_after", when(30 * 86400)])
    test_tls.openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", key)
    ext = os.path.join(tmp, f"{name}.ext")
    with open(ext, "w") as f:
        f.write(f"subjectAltName=IP:{ip}\n")
    csr = os.path.join(tmp, f"{name}.csr")
    test_tls.openssl("req", "-new", "-key", key, "-subj", f"/CN={name}", "-out", csr)
    # Signed by its own key: a self-signed certificate, as a capsule's.
    test_tls.openssl("x509", "-req", "-in", csr, "-signkey", key, "-extfile", ext,
                     "-sha256", "-out", crt, *dates)
    return crt, key


def reply(path):
    """The bytes the server answers to a request for path."""
    if path == "/":
        return b"20 text/gemini\r\n" + BODY.encode()
    if path == "/big":
        return b"20 text/plain\r\n" + BIG
    if path == "/in":
        return b"10 Name\r\n"
    if path == "/red":
        return b"31 /\r\n"
    if path == "/gone":
        return b"52 Gone\r\n"
    if path == "/bad":
        return b"20 text/gemini"
    if path == "/long":
        return b"20 " + b"m" * 1997 + b"\r\n"
    return b"51 Not found\r\n"


class Server:
    """A Gemini server in a thread; swap() changes the certificate for later connections."""

    def __init__(self, cert):
        self.sock = test_tls.listener()
        self.sock.settimeout(0.2)
        self.stop = threading.Event()
        self.swap(cert)
        threading.Thread(target=self.run, daemon=True).start()
        self.port = self.sock.getsockname()[1]

    def swap(self, cert):
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.ctx.load_cert_chain(*cert)

    def run(self):
        while not self.stop.is_set():
            try:
                conn, _ = self.sock.accept()
            except OSError:
                continue
            try:
                with self.ctx.wrap_socket(conn, server_side=True) as t:
                    t.settimeout(10)
                    req = b""
                    while b"\r\n" not in req and len(req) < 2048:
                        chunk = t.recv(1024)
                        if not chunk:
                            break
                        req += chunk
                    m = re.match(rb"gemini://[^/]+(/[^?\r]*)", req)
                    t.sendall(reply(m.group(1).decode() if m else "/nothing"))
            except (ssl.SSLError, OSError):
                pass   # the client stopped at the certificate


def setup(b):
    st = test_tls.setup(b)   # skips without Wi-Fi
    if "server" not in state:
        for name in ("a", "b", "c"):
            state[name] = self_signed(st["tmp"], f"gem{name}", st["pi"], past=name == "c")
        state["server"] = Server(state["a"])
        state["pi"] = st["pi"]
    return state


def gemfetch(b, path, known=None):
    st = setup(b)
    k = f"-k {known} " if known else ""
    return b.run(f"{GEMFETCH} {k}gemini://{st['pi']}:{st['server'].port}{path}", timeout=60)


def sha(cert):
    out = subprocess.run(["openssl", "x509", "-in", cert[0], "-noout", "-fingerprint", "-sha256"],
                         check=True, capture_output=True, text=True).stdout
    return out.split("=", 1)[1].strip().replace(":", "").lower()


def test_success(b):
    out, status = gemfetch(b, "/")
    assert status == 0, out
    assert out[:2] == ["status: 20", "meta: text/gemini"], out
    assert out[2] == f"fingerprint: {sha(state['a'])}", out
    assert out[3:] == BODY.strip().split("\n"), out


def test_statuses(b):
    for path, status_line, meta, code in (
            ("/in", "10", "Name", 1), ("/red", "31", "/", 1), ("/gone", "52", "Gone", 1),
            ("/missing", "51", "Not found", 1)):
        out, status = gemfetch(b, path)
        assert status == code and out[:2] == [f"status: {status_line}", f"meta: {meta}"], (path, out)


def test_big_body_is_cut(b):
    st = setup(b)
    url = f"gemini://{st['pi']}:{st['server'].port}/big"
    out, status = b.run(f"{GEMFETCH} {url} > big; echo rc=$?; wc -c < big", timeout=90)
    b.run("rm -f big")
    assert out[-2] == "rc=0", out     # sh has no 2>: the message comes on the terminal
    # the three header lines, then 1 MB of body
    assert 1024 * 1024 < int(out[-1]) < 1024 * 1024 + 200, out
    assert "gemfetch: body cut at 1048576 bytes" in out, out


def test_header_without_crlf(b):
    out, status = gemfetch(b, "/bad")
    assert status == 1 and out[-1] == f"gemfetch: {state['pi']}: bad response header", out


def test_header_too_long(b):
    out, status = gemfetch(b, "/long")
    assert status == 1 and out[-1] == f"gemfetch: {state['pi']}: bad response header", out


def test_known_hosts(b):
    st = setup(b)
    st["server"].swap(st["a"])
    b.run("rm -f kh")
    out, status = gemfetch(b, "/", "kh")
    assert status == 0 and "trust: new" in out, out
    out, status = gemfetch(b, "/", "kh")
    assert status == 0 and "trust: known" in out, out
    # The same name, another certificate: refused, the file untouched.
    before, _ = b.run("cat kh")
    st["server"].swap(st["b"])
    out, status = gemfetch(b, "/", "kh")
    assert status == 3 and "trust: changed" in out, out
    assert f"fingerprint: {sha(st['b'])}" in out, out
    after, _ = b.run("cat kh")
    assert after == before and sha(st["a"]) in "".join(after), (before, after)
    # A stored certificate that had expired is replaced without asking.
    port = st["server"].port
    b.run(f"printf '{st['pi']}:{port}\\t{sha(st['c'])}\\t1609459200\\n' > kh")
    out, status = gemfetch(b, "/", "kh")
    assert status == 0 and "trust: expired-replaced" in out, out
    after, _ = b.run("cat kh")
    assert sha(st["b"]) in "".join(after), after
    st["server"].swap(st["a"])
    b.run("rm -f kh")
