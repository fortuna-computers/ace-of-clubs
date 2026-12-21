"""TLS against real servers (task 8.11): Python's ssl module serves HTTPS
on this PC (the Pi), and the board fetches from it over Wi-Fi. Covers a
verified fetch with --cacert, an unknown CA, -k, a certificate for another
host, an expired one, a TLS 1.2-only server, fetch -v's TLS lines, a
256 KB body, and the 12-session limit (ENFILE) with tlstest's hold/enfile
modes against a silent server.

Skipped unless the board is on Wi-Fi and reaches this PC. The test CA
(tls/ca.pem, tls/ca.key; 100 years) is committed; the server certificates
are made at the start with the openssl command."""

import http.server
import os
import re
import socket
import ssl
import subprocess
import tempfile
import threading
import time

from run import Skip

HERE = os.path.dirname(os.path.abspath(__file__))
CA_PEM = os.path.join(HERE, "tls", "ca.pem")
CA_KEY = os.path.join(HERE, "tls", "ca.key")
BODY = b"hello over tls\n"
# 256 KB, the same bytes the board makes with lua for cmp.
BIG = b"".join(b"%031d\n" % i for i in range(1, 8193))
BIG_LUA = 'for i = 1, 8192 do io.write(string.format("%031d\\n", i)) end'

state = {}   # pi address, certificate files, the plain HTTP server


def openssl(*args):
    subprocess.run(["openssl", *args], check=True, capture_output=True)


def make_cert(tmp, name, san, past=False):
    """A server key and certificate signed by the test CA; past: expired."""
    key, csr, crt = (os.path.join(tmp, f"{name}.{e}") for e in ("key", "csr", "pem"))
    ext = os.path.join(tmp, f"{name}.ext")
    with open(ext, "w") as f:
        f.write(f"subjectAltName={san}\nextendedKeyUsage=serverAuth\n")
    openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", key)
    openssl("req", "-new", "-key", key, "-subj", f"/CN={name}", "-out", csr)
    # Valid from two minutes ago: the board's clock holds UTC (16.51), so a
    # fresh certificate verifies whatever clock.utc_offset is.
    when = lambda seconds: time.strftime("%Y%m%d%H%M%SZ", time.gmtime(time.time() + seconds))
    dates = (["-not_before", "20200101000000Z", "-not_after", "20210101000000Z"] if past
             else ["-not_before", when(-120), "-not_after", when(30 * 86400)])
    openssl("x509", "-req", "-in", csr, "-CA", CA_PEM, "-CAkey", CA_KEY, "-CAcreateserial",
            "-CAserial", os.path.join(tmp, "ca.srl"),
            "-extfile", ext, "-sha256", "-out", crt, *dates)
    return crt, key


def pi_address(board_ip):
    """This PC's address on the board's network (the route's source)."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.connect((board_ip, 9))
        return s.getsockname()[0]


def listener():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", 0))
    s.listen(16)
    return s


def serve_tls(cert, body=BODY, max_version=None, count=1):
    """An HTTPS server answering `count` requests with body, in a thread.
    Returns its port."""
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(*cert)
    if max_version is not None:
        ctx.maximum_version = max_version
    s = listener()
    s.settimeout(60)

    def run():
        with s:
            for _ in range(count):
                try:
                    conn, _ = s.accept()
                except OSError:
                    return
                try:
                    with ctx.wrap_socket(conn, server_side=True) as t:
                        t.settimeout(30)
                        req = b""
                        while b"\r\n\r\n" not in req:
                            chunk = t.recv(4096)
                            if not chunk:
                                break
                            req += chunk
                        t.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n"
                                  % len(body) + body)
                except (ssl.SSLError, OSError):
                    pass   # the client refused the certificate

    threading.Thread(target=run, daemon=True).start()
    return s.getsockname()[1]


def serve_silent():
    """A TCP server that accepts and never says anything. Returns (port, stop)."""
    s = listener()
    held = []
    stop = threading.Event()

    def run():
        s.settimeout(0.2)
        while not stop.is_set():
            try:
                c, _ = s.accept()
                held.append(c)
            except OSError:
                pass
        for c in held:
            c.close()
        s.close()

    threading.Thread(target=run, daemon=True).start()
    return s.getsockname()[1], stop.set


def setup(b):
    """Skip unless on Wi-Fi; make the certificates; put ca.pem on the board."""
    if "pi" in state:
        return state
    out, _ = b.run("wifi; sleep 1; wifi", timeout=20)
    for _ in range(10):
        text = "\n".join(out)
        if "state      connected" in text:
            break
        out, _ = b.run("sleep 2; wifi", timeout=20)
    m = re.search(r"address\s+(\d+\.\d+\.\d+\.\d+)", "\n".join(out))
    if not m:
        raise Skip("the board is not on Wi-Fi")
    pi = pi_address(m.group(1))
    out, status = b.run(f"ping -c 1 {pi}", timeout=20)
    if status != 0:
        raise Skip(f"the board does not reach this PC ({pi})")
    tmp = tempfile.mkdtemp(prefix="tls-test-")
    state.update(pi=pi, tmp=tmp,
                 good=make_cert(tmp, "pi", f"IP:{pi}"),
                 other=make_cert(tmp, "wrong.test", "DNS:wrong.test"),
                 expired=make_cert(tmp, "old", f"IP:{pi}", past=True))
    # ca.pem through a plain HTTP server, as the board has no other way in.
    handler = lambda *a: http.server.SimpleHTTPRequestHandler(*a, directory=os.path.dirname(CA_PEM))
    httpd = http.server.ThreadingHTTPServer(("0.0.0.0", 0), handler)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    out, status = b.run(f"fetch -s -o ca.pem http://{pi}:{httpd.server_address[1]}/ca.pem", timeout=30)
    httpd.shutdown()
    assert status == 0, out
    return state


def fetch(b, args, cert_name="good", **server):
    st = setup(b)
    port = serve_tls(st[cert_name], **server)
    return b.run(f"fetch {args} https://{st['pi']}:{port}/", timeout=60)


def test_verified(b):
    out, status = fetch(b, "--cacert ca.pem")
    assert status == 0 and out == [BODY.decode().strip()], out


def test_unknown_ca(b):
    out, status = fetch(b, "")
    assert status == 1 and out == [f"fetch: {state['pi']}: TLS: unknown certificate authority"], out


def test_no_verify(b):
    out, status = fetch(b, "-k")
    assert status == 0 and out == [BODY.decode().strip()], out


def test_another_host(b):
    out, status = fetch(b, "--cacert ca.pem", "other")
    assert status == 1 and out == [f"fetch: {state['pi']}: TLS: certificate is for another host"], out


def test_expired(b):
    out, status = fetch(b, "--cacert ca.pem", "expired")
    assert status == 1 and out == [f"fetch: {state['pi']}: TLS: certificate has expired"], out


def test_tls12_only(b):
    out, status = fetch(b, "-v --cacert ca.pem", max_version=ssl.TLSVersion.TLSv1_2)
    assert status == 0 and out[-1] == BODY.decode().strip(), out
    assert any(re.fullmatch(r"\* TLS: TLSv1\.2, .+", line) for line in out), out


def test_fresh_certificate_with_a_west_offset(b):
    # 16.51: the clock holds UTC, so a certificate issued two minutes ago
    # verifies even at -12:00, the zone farthest behind UTC.
    b.run("config set clock.utc_offset -12:00")
    try:
        out, status = fetch(b, "--cacert ca.pem")
    finally:
        b.run("config unset clock.utc_offset")
    assert status == 0 and out == [BODY.decode().strip()], out


def test_verbose(b):
    out, status = fetch(b, "-v --cacert ca.pem")
    assert status == 0, out
    assert any(re.fullmatch(r"\* TLS: TLSv1\.3, .+", line) for line in out), out
    assert any(re.fullmatch(r"\* Certificate: CN=pi, issued by CN=Ace of Clubs test CA, "
                            r"expires \d{4}-\d\d-\d\d", line) for line in out), out
    assert not any("not verified" in line for line in out), out
    out, status = fetch(b, "-v -k")
    assert status == 0 and "* Certificate not verified (-k)" in out, out


def want_fingerprint(cert_name):
    out = subprocess.run(["openssl", "x509", "-in", state[cert_name][0], "-noout",
                          "-fingerprint", "-sha256"], check=True, capture_output=True, text=True).stdout
    return out.split("=", 1)[1].strip().replace(":", "").lower()


def test_fingerprint(b):
    st = setup(b)
    port = serve_tls(st["good"])
    out, status = b.run(f"/sd/tests/tlstest get {st['pi']} {port} -k", timeout=60)
    assert f"fingerprint: {want_fingerprint('good')}" in out, out


def test_big_body(b):
    out, status = fetch(b, "-s -o big --cacert ca.pem", body=BIG)
    assert status == 0, out
    b.run(f"lua -e '{BIG_LUA}' > want")
    out, status = b.run("cmp want big; rm want big")
    assert status == 0, out


def test_session_limit(b):
    st = setup(b)
    port, stop = serve_silent()
    pids = []
    try:
        # One short line, so nothing is typed while the holds print (and
        # long lines are where the UART link garbles).
        b.run(f"T=/sd/tests/tlstest; A={st['pi']}; P={port}")
        out, _ = b.run("$T hold $A $P 6 & $T hold $A $P 6 & sleep 4; $T enfile $A $P", timeout=30)
        pids = re.findall(r"^\[(\d+)\]$", "\n".join(out), re.M)
        assert len(pids) == 2 and out.count("holding 6") == 2, out
        assert out[-1:] == ["enfile: yes"], out
    finally:
        # sh has no kill command: Lua's posix.kill.
        kills = " ".join(f"P.kill({p}, 9)" for p in pids)
        b.run(f"lua -e 'P = require(\"posix\") {kills}'; sleep 1")
    out, _ = b.run("$T enfile $A $P", timeout=30)
    stop()
    assert out[-1:] == ["enfile: no (handshake timed out)"], out


# --- the Lua ssl module (task 8.17), through /sd/tests/luasec.lua

def luasec(b, mode, args="", cert_name="good", **server):
    st = setup(b)
    port = serve_tls(st[cert_name], **server)
    target = f"https://{st['pi']}:{port}/" if mode == "get" else f"{st['pi']} {port}"
    return b.run(f"lua /sd/tests/luasec.lua {mode} {target} {args}", timeout=60)


def test_lua_verified(b):
    out, status = luasec(b, "get", "ca.pem")
    assert status == 0 and out == ["200\tHTTP/1.1 200 OK", BODY.decode().strip()], out


def test_lua_unknown_ca(b):
    out, status = luasec(b, "get")
    assert status == 1 and "unknown certificate authority" in out[-1], out


def test_lua_another_host(b):
    out, status = luasec(b, "get", "ca.pem", "other")
    assert status == 1 and "another host" in out[-1], out


def test_lua_tls12_only(b):
    out, status = luasec(b, "get", "ca.pem tlsv1_2", max_version=ssl.TLSVersion.TLSv1_2)
    assert status == 0 and out[-1] == BODY.decode().strip(), out


def test_lua_info(b):
    out, status = luasec(b, "info", "ca.pem")
    assert status == 0, out
    assert re.fullmatch(r"TLSv1\.3\t\S+", out[0]), out
    assert "subject\tCN\tpi" in out and "issuer\tCN\tAce of Clubs test CA" in out, out
    assert any(re.fullmatch(r"notafter\t\w{3} [ \d]\d \d\d:\d\d:\d\d \d{4} GMT", l) for l in out), out
    assert "verified\ttrue" in out and out[-1].startswith("HTTP/1.1 200"), out
    # verify = none: the session is not verified
    out, status = luasec(b, "info")
    assert status == 0 and "verified\tfalse" in out, out


def test_lua_fingerprint(b):
    out, status = luasec(b, "info")
    assert status == 0 and f"fingerprint\t{want_fingerprint('good')}" in out, out
