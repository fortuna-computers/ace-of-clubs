"""ssh against a real OpenSSH server (task 8.12c): this PC (the Pi) runs a
private sshd as the user running the battery (no root, port 2222), and the
board connects over Wi-Fi. A non-root sshd can't check passwords, so every
login fails: that is expected (decided with Andre; real logins are by hand
until 8.12d). What it proves is the whole path up to the login: version,
strict kex, ECDH, the host-key signature, NEWKEYS, the cipher both ways and
the authentication messages, against OpenSSH 10, plus known_hosts and the
prompts.

Skipped unless the board is on Wi-Fi and reaches this PC, or there is no
sshd. HOME on the board points at /sd/tmp/sshtest, so the board's real
known_hosts is untouched."""

import atexit
import getpass
import os
import re
import shutil
import socket
import subprocess
import tempfile
import time

from run import Skip, WORKDIR

PORT = 2222
SSHD = "/usr/sbin/sshd"
PROMPT = r"\$ (\x1b\[K)?$"
state = {}   # pi address, temp dir, the sshd process, the board's old HOME


def pi_address(board_ip):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.connect((board_ip, 9))
        return s.getsockname()[0]


def keygen(path, kind="ed25519"):
    subprocess.run(["ssh-keygen", "-q", "-t", kind, "-N", "", "-f", path], check=True, capture_output=True)


def stop_sshd():
    p = state.pop("sshd", None)
    if p:
        p.terminate()
        p.wait()


def start_sshd(host_key, extra=""):
    """(Re)start the private sshd with this host key and extra config lines."""
    stop_sshd()
    tmp = state["tmp"]
    conf = os.path.join(tmp, "sshd_config")
    with open(conf, "w") as f:
        f.write(f"HostKey {host_key}\nPidFile none\nUsePAM no\nPasswordAuthentication yes\n"
                f"KbdInteractiveAuthentication no\nPubkeyAuthentication no\n{extra}")
    p = subprocess.Popen([SSHD, "-D", "-e", "-f", conf, "-p", str(PORT)],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    state["sshd"] = p
    for _ in range(50):
        try:
            socket.create_connection(("127.0.0.1", PORT), 0.2).close()
            return
        except OSError:
            time.sleep(0.1)
    raise AssertionError("the private sshd did not start")


def cleanup():
    stop_sshd()
    if "tmp" in state:
        shutil.rmtree(state["tmp"], ignore_errors=True)


def setup(b):
    if "pi" in state:
        return state
    if not os.path.exists(SSHD) or shutil.which("ssh-keygen") is None:
        raise Skip("no sshd or ssh-keygen on this PC")
    out, _ = b.run("wifi; sleep 1; wifi", timeout=20)
    for _ in range(10):
        if "state      connected" in "\n".join(out):
            break
        out, _ = b.run("sleep 2; wifi", timeout=20)
    m = re.search(r"address\s+(\d+\.\d+\.\d+\.\d+)", "\n".join(out))
    if not m:
        raise Skip("the board is not on Wi-Fi")
    pi = pi_address(m.group(1))
    _, status = b.run(f"ping -c 1 {pi}", timeout=20)
    if status != 0:
        raise Skip(f"the board does not reach this PC ({pi})")
    tmp = tempfile.mkdtemp(prefix="ssh-test-")
    atexit.register(cleanup)
    state.update(pi=pi, tmp=tmp, user=getpass.getuser())
    keygen(os.path.join(tmp, "host_ed"))
    start_sshd(os.path.join(tmp, "host_ed"))
    out, _ = b.run("echo $HOME")
    state["old_home"] = out[0] if out else ""
    return state


def board_home(b, name):
    """Point the board's HOME at a fresh scratch directory."""
    path = f"/sd/tmp/{name}"
    b.run(f"rm -r {path}; mkdir {path}")
    b.run(f"HOME={path}")   # sh has no export: an assignment sets the environment
    return path


def known_hosts_line(st):
    with open(os.path.join(st["tmp"], "host_ed.pub")) as f:
        kind, blob = f.read().split()[:2]
    return f"[{st['pi']}]:{PORT} {kind} {blob}"


def ssh_cmd(st):
    return f"ssh -p {PORT} {st['user']}@{st['pi']}"


def test_unknown_key_answered_no(b):
    st = setup(b)
    board_home(b, "sshtest")
    start = b.enter(ssh_cmd(st))
    m = b.wait_for(r"ED25519 key fingerprint is (SHA256:\S+)\.\r?\nAre you sure.*\? $", 20, start=start)
    want = subprocess.run(["ssh-keygen", "-lf", os.path.join(st["tmp"], "host_ed.pub")],
                          capture_output=True, text=True, check=True).stdout.split()[1]
    assert m.group(1) == want, (m.group(1), want)
    b.send("no\r")
    b.wait_for(r"Host key verification failed\.", 5, start=start)
    b.wait_for(PROMPT, 5, start=start)
    assert b.last_status() == 255
    out, status = b.run("cat $HOME/.ssh/known_hosts")
    assert status != 0, out   # no file


def test_unknown_key_answered_yes_then_wrong_passwords(b):
    st = setup(b)
    start = b.enter(ssh_cmd(st))
    b.wait_for(r"Are you sure.*\? $", 20, start=start)
    b.send("yes\r")
    b.wait_for(r"Warning: Permanently added '\[[\d.]+\]:%d' \(ED25519\)" % PORT, 5, start=start)
    for i in range(3):
        m = b.wait_for(re.escape(f"{st['user']}@{st['pi']}'s password: "), 10, start=start)
        start += m.end()   # the next wait looks for the next prompt
        b.send("wrong\r")
    b.wait_for(r"ssh: Permission denied", 10, start=start)
    b.wait_for(PROMPT, 5, start=start)
    assert b.last_status() == 255
    out, status = b.run("cat $HOME/.ssh/known_hosts")
    assert status == 0 and out == [known_hosts_line(st)], out


def test_known_key_and_ctrl_c_at_the_prompt(b):
    st = setup(b)
    start = b.enter(ssh_cmd(st))
    b.wait_for(re.escape(f"{st['user']}@{st['pi']}'s password: "), 20, start=start)
    assert "Are you sure" not in b.uart.text(start)
    b.send("\x03")
    b.wait_for(PROMPT, 5, start=start)
    assert b.last_status() == 255
    out, status = b.run("echo ok")   # the terminal echoes again
    assert status == 0 and out == ["ok"], out


def test_changed_key_is_refused(b):
    st = setup(b)
    keygen(os.path.join(st["tmp"], "host_ed2"))
    start_sshd(os.path.join(st["tmp"], "host_ed2"))
    out, status = b.run(f"{ssh_cmd(st)}", timeout=30)
    text = "\n".join(out)
    assert status == 255 and "THE HOST KEY FOR" in text and "HAS CHANGED" in text, out
    assert "password" not in text, out
    out, status = b.run("cat $HOME/.ssh/known_hosts")
    assert out == [known_hosts_line(st)], out


def test_no_common_algorithms(b):
    st = setup(b)
    rsa = os.path.join(st["tmp"], "host_rsa")
    keygen(rsa, "rsa")
    start_sshd(rsa, "HostKeyAlgorithms rsa-sha2-256\n")
    board_home(b, "sshtest3")
    out, status = b.run(ssh_cmd(st), timeout=30)
    assert status == 255 and any("no common host key algorithm" in l and "rsa-sha2-256" in l for l in out), out
    start_sshd(os.path.join(st["tmp"], "host_ed"), "Ciphers aes128-ctr\n")
    out, status = b.run(ssh_cmd(st), timeout=30)
    assert status == 255 and any("no common cipher" in l for l in out), out


def test_no_terminal_no_question(b):
    st = setup(b)
    start_sshd(os.path.join(st["tmp"], "host_ed"))
    board_home(b, "sshtest4")
    out, status = b.run(f"echo | {ssh_cmd(st)} true", timeout=30)
    assert status == 255 and any("no terminal to ask" in l for l in out), out
    b.run(f"HOME={state['old_home']}; rm -r /sd/tmp/sshtest /sd/tmp/sshtest3 /sd/tmp/sshtest4")
    cleanup()
