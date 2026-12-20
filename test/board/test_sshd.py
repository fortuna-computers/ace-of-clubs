"""sshd against the Pi's stock OpenSSH client (task 14.12c). The board runs `sshd -p 2222` with
HOME at /sd/tmp/sshdtest (its own authorized_keys, so the real one is untouched; the host key is
the real /sd/etc/ssh one), and this PC connects over Wi-Fi: key login, password login (through
SSH_ASKPASS), exec, a pty shell, exit status, stderr, stdin, refusals.

Skipped unless the board is on Wi-Fi and reaches this PC, or there is no ssh client.
The board's remote.password is set to a test value and restored by the last test."""

import atexit
import os
import re
import shutil
import socket
import stat
import subprocess
import tempfile
import time

from run import Skip

PORT = 2222
PASSWORD = "sshd-test-pw"
BOARD_HOME = "/sd/tmp/sshdtest"
state = {}   # board address, temp dir, the old password


def keygen(path):
    subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "boardtest", "-f", path],
                   check=True, capture_output=True)


def cleanup():
    if "tmp" in state:
        shutil.rmtree(state["tmp"], ignore_errors=True)


def write_script(path, text):
    with open(path, "w") as f:
        f.write("#!/bin/sh\n" + text + "\n")
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)


def board_log(b):
    out, _ = b.run(f"cat {BOARD_HOME}/log")
    return "\n".join(out)


def start_board_sshd(b):
    b.run(f"HOME={BOARD_HOME}; lua -e 'P=require(\"posix\") f=P.open(\"{BOARD_HOME}/log\",\"w\") "
          f"pid=P.spawn({{\"/sys/sh/sshd\",\"-p\",\"{PORT}\"}},{{stderr=f}}) "
          f"io.open(\"{BOARD_HOME}/pid\",\"w\"):write(pid):close()'")
    time.sleep(2)


def stop_board_sshd(b):
    b.run(f"lua -e 'P=require(\"posix\") P.kill(tonumber(io.open(\"{BOARD_HOME}/pid\"):read(\"a\")),15) P.sleep(1)'")


def setup(b):
    if "addr" in state:
        return state
    if shutil.which("ssh") is None or shutil.which("ssh-keygen") is None:
        raise Skip("no ssh client on this PC")
    out, _ = b.run("wifi; sleep 1; wifi", timeout=20)
    for _ in range(10):
        if "state      connected" in "\n".join(out):
            break
        out, _ = b.run("sleep 2; wifi", timeout=20)
    m = re.search(r"address\s+(\d+\.\d+\.\d+\.\d+)", "\n".join(out))
    if not m:
        raise Skip("the board is not on Wi-Fi")
    addr = m.group(1)
    try:
        socket.create_connection((addr, 7), 1).close()
    except ConnectionRefusedError:
        pass   # reachable: the port is closed
    except OSError:
        out = subprocess.run(["ping", "-c", "1", "-W", "2", addr], capture_output=True)
        if out.returncode != 0:
            raise Skip(f"this PC does not reach the board ({addr})")
    tmp = tempfile.mkdtemp(prefix="sshd-test-")
    atexit.register(cleanup)
    state.update(addr=addr, tmp=tmp)
    key = os.path.join(tmp, "id")
    keygen(key)
    keygen(os.path.join(tmp, "other"))
    write_script(os.path.join(tmp, "askpass_ok"), f"echo {PASSWORD}")
    write_script(os.path.join(tmp, "askpass_bad"), "echo wrong-password")
    with open(key + ".pub") as f:
        pub = f.read().strip()
    out, status = b.run("config get remote.password")
    state["old_password"] = out[0] if status == 0 and out else None
    out, _ = b.run("echo $HOME")
    state["old_home"] = out[0] if out else "/"
    b.run(f"rm -r {BOARD_HOME}; mkdir {BOARD_HOME}; mkdir {BOARD_HOME}/.ssh")
    b.run(f"echo '{pub}' > {BOARD_HOME}/.ssh/authorized_keys")
    b.run(f"config set remote.password {PASSWORD}")
    start_board_sshd(b)
    return state


def ssh(args, key=True, password=None, stdin=None, timeout=60, extra=(), loglevel="ERROR"):
    """Run the Pi's ssh against the board. key: log in with the test key (else with the other
    one when key == 'other'); password: 'ok' or 'bad' answers the prompt by SSH_ASKPASS."""
    st = state
    cmd = ["ssh", "-p", str(PORT), "-o", f"UserKnownHostsFile={st['tmp']}/known", "-o", "StrictHostKeyChecking=accept-new",
           "-o", f"LogLevel={loglevel}", "-o", "ConnectTimeout=20", "-o", "IdentitiesOnly=yes", *extra]
    env = dict(os.environ)
    if password:
        cmd += ["-o", "PubkeyAuthentication=no"]
        env["SSH_ASKPASS"] = os.path.join(st["tmp"], "askpass_" + password)
        env["SSH_ASKPASS_REQUIRE"] = "force"
    else:
        which = "other" if key == "other" else "id"
        cmd += ["-i", os.path.join(st["tmp"], which), "-o", "PasswordAuthentication=no",
                "-o", "KbdInteractiveAuthentication=no"]
    cmd += [f"u@{st['addr']}", *args]
    return subprocess.run(cmd, input=stdin, capture_output=True, text=True, timeout=timeout, env=env)


def test_key_login_runs_a_command(b):
    setup(b)
    r = ssh(["echo", "hi"])
    assert r.returncode == 0 and r.stdout == "hi\n", (r.returncode, r.stdout, r.stderr)
    log = board_log(b)
    assert re.search(r"login OK: publickey boardtest", log), log
    assert re.search(r"session: exec echo hi", log), log


def test_exit_status_and_stderr(b):
    setup(b)
    r = ssh(["exit", "3"])
    assert r.returncode == 3, (r.returncode, r.stderr)
    r = ssh(["ls", "/nope"])
    assert r.returncode != 0 and r.stdout == "" and "/nope" in r.stderr, (r.returncode, r.stdout, r.stderr)


def test_stdin_to_a_pipe(b):
    setup(b)
    r = ssh(["cat"], stdin="abc\n")
    assert r.returncode == 0 and r.stdout == "abc\n", (r.returncode, r.stdout, r.stderr)
    big = "0123456789abcdef" * 8192   # 128 KB: flow control both ways
    r = ssh(["cat"], stdin=big)
    assert r.returncode == 0 and r.stdout == big, (r.returncode, len(r.stdout), r.stderr)


def test_pty_shell(b):
    setup(b)
    # -tt: a pty even though stdin is a pipe; the shell sees the client's TERM
    script = "sleep 2; echo 'echo T=$TERM'; sleep 2; echo exit; sleep 1"
    env = dict(os.environ, TERM="vt100")
    cmd = ["ssh", "-tt", "-p", str(PORT), "-o", f"UserKnownHostsFile={state['tmp']}/known", "-o", "LogLevel=ERROR",
           "-o", "StrictHostKeyChecking=accept-new", "-o", "PasswordAuthentication=no", "-i", os.path.join(state["tmp"], "id"),
           f"u@{state['addr']}"]
    r = subprocess.run(["sh", "-c", f"({script}) | " + " ".join(f"'{c}'" for c in cmd)],
                       capture_output=True, text=True, timeout=60, env=env)
    assert r.returncode == 0 and "T=vt100" in r.stdout, (r.returncode, r.stdout, r.stderr)


def test_password_login(b):
    setup(b)
    r = ssh(["echo", "pw"], password="ok")
    assert r.returncode == 0 and r.stdout == "pw\n", (r.returncode, r.stdout, r.stderr)
    assert "login OK: password" in board_log(b)


def test_wrong_password_three_tries(b):
    setup(b)
    t = time.time()
    r = ssh(["echo", "no"], password="bad")
    took = time.time() - t
    assert r.returncode == 255 and "Permission denied" in r.stderr, (r.returncode, r.stderr)
    assert took >= 6, took   # 2 s of pause after each wrong try
    log = board_log(b)
    assert len(re.findall(r"login failed: password", log)) >= 3, log
    assert PASSWORD not in log and "wrong-password" not in log


def test_key_not_listed(b):
    setup(b)
    r = ssh(["echo", "no"], key="other")
    assert r.returncode == 255 and "Permission denied" in r.stderr, (r.returncode, r.stdout, r.stderr)


def test_forwarding_refused_shell_works(b):
    setup(b)
    r = ssh(["echo", "ok"], extra=["-R", "9999:localhost:22"])
    assert r.returncode == 0 and r.stdout == "ok\n", (r.returncode, r.stdout, r.stderr)
    r = ssh(["echo", "ok"], extra=["-R", "9999:localhost:22", "-o", "ExitOnForwardFailure=yes"])
    assert r.returncode == 255 and "forwarding failed" in r.stderr, (r.returncode, r.stdout, r.stderr)


def test_other_subsystem_is_refused(b):
    setup(b)
    r = ssh(["nosuch"], extra=["-s"])
    assert r.returncode != 0 and r.stdout == "", (r.returncode, r.stdout, r.stderr)
    assert "subsystem 'nosuch' refused" in board_log(b)


def sftp_opts():
    st = state
    return ["-P", str(PORT), "-o", f"UserKnownHostsFile={st['tmp']}/known", "-o", "StrictHostKeyChecking=accept-new",
            "-o", "LogLevel=ERROR", "-o", "ConnectTimeout=20", "-o", "IdentitiesOnly=yes",
            "-i", os.path.join(st["tmp"], "id"), "-o", "PasswordAuthentication=no",
            "-o", "KbdInteractiveAuthentication=no"]


def run_tool(cmd, timeout=120):
    return subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)


def test_scp_round_trip_and_speed(b):
    setup(b)
    if shutil.which("scp") is None or shutil.which("sftp") is None:
        raise Skip("no scp or sftp on this PC")
    tmp = state["tmp"]
    src = os.path.join(tmp, "random.bin")
    back = os.path.join(tmp, "back.bin")
    with open(src, "wb") as f:
        f.write(os.urandom(300 * 1024))
    b.run("rm -r /sd/tmp-sftp; mkdir /sd/tmp-sftp")
    t0 = time.time()
    r = run_tool(["scp", *sftp_opts(), src, f"u@{state['addr']}:/sd/tmp-sftp/random.bin"])
    dt = time.time() - t0
    assert r.returncode == 0, (r.stdout, r.stderr)
    print(f"scp 300 KB to the board: {300 / dt:.0f} KB/s")
    r = run_tool(["scp", *sftp_opts(), f"u@{state['addr']}:/sd/tmp-sftp/random.bin", back])
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert subprocess.run(["cmp", src, back]).returncode == 0
    out, _ = b.run("ls -l /sd/tmp-sftp/random.bin")
    assert "307200" in "\n".join(out), out


def test_sftp_batch(b):
    setup(b)
    if shutil.which("sftp") is None:
        raise Skip("no sftp on this PC")
    tmp = state["tmp"]
    f1 = os.path.join(tmp, "one.txt")
    with open(f1, "w") as f:
        f.write("hello sftp\n")
    batch = os.path.join(tmp, "batch")
    with open(batch, "w") as f:
        f.write(f"ls /\nmkdir /sd/tmp-sftp/d\nput {f1} /sd/tmp-sftp/d/one.txt\nrename /sd/tmp-sftp/d/one.txt /sd/tmp-sftp/d/two.txt\n"
                "ls /sd/tmp-sftp/d\nrm /sd/tmp-sftp/d/two.txt\nrmdir /sd/tmp-sftp/d\nls /sd/tmp-sftp\n")
    b.run("rm -r /sd/tmp-sftp; mkdir /sd/tmp-sftp")
    r = run_tool(["sftp", *sftp_opts(), "-b", batch, f"u@{state['addr']}"])
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert "sd" in r.stdout and "sys" in r.stdout
    assert "/sd/tmp-sftp/d/two.txt" in r.stdout or "two.txt" in r.stdout, r.stdout
    log = board_log(b)
    assert "rmdir" in log and "rename" in log, log


def test_sftp_sys_is_read_only(b):
    setup(b)
    if shutil.which("sftp") is None:
        raise Skip("no sftp on this PC")
    f1 = os.path.join(state["tmp"], "one.txt")
    with open(f1, "w") as f:
        f.write("x\n")
    batch = os.path.join(state["tmp"], "batch2")
    with open(batch, "w") as f:
        f.write(f"put {f1} /sys/x\n")
    r = run_tool(["sftp", *sftp_opts(), "-b", batch, f"u@{state['addr']}"])
    assert r.returncode != 0 and "ermission denied" in r.stderr + r.stdout, (r.returncode, r.stdout, r.stderr)


def test_scp_recursive(b):
    setup(b)
    if shutil.which("scp") is None:
        raise Skip("no scp on this PC")
    d = os.path.join(state["tmp"], "tree")
    os.makedirs(d, exist_ok=True)
    for n in ("a", "b", "c"):
        with open(os.path.join(d, n), "w") as f:
            f.write(n * 1000)
    b.run("rm -r /sd/tmp-sftp; mkdir /sd/tmp-sftp")
    r = run_tool(["scp", "-r", *sftp_opts(), d, f"u@{state['addr']}:/sd/tmp-sftp/"])
    assert r.returncode == 0, (r.stdout, r.stderr)
    out, _ = b.run("ls /sd/tmp-sftp/tree")
    assert sorted(out) == ["a", "b", "c"], out
    b.run("rm -r /sd/tmp-sftp")


def test_five_connections(b):
    setup(b)
    # Four clients that say hello and then nothing take the four places (no shells: four
    # shells do not fit in the board's internal RAM, and that is not what is tested here).
    held = []
    try:
        for _ in range(4):
            c = socket.create_connection((state["addr"], PORT), 10)
            c.sendall(b"SSH-2.0-holder\r\n")
            held.append(c)
        time.sleep(2)
        r = ssh(["echo", "x"], timeout=40, loglevel="INFO")
        assert r.returncode == 255 and "too many sessions" in r.stderr, (r.returncode, r.stdout, r.stderr)
        assert "rejected: too many sessions" in board_log(b)
    finally:
        for c in held:
            c.close()
    time.sleep(2)
    r = ssh(["echo", "again"])   # the places are free again
    assert r.returncode == 0 and r.stdout == "again\n", (r.returncode, r.stdout, r.stderr)


def test_restart_keeps_the_host_key(b):
    setup(b)
    stop_board_sshd(b)
    start_board_sshd(b)
    r = ssh(["echo", "same"], extra=["-o", "StrictHostKeyChecking=yes"])   # known from the first test
    assert r.returncode == 0 and r.stdout == "same\n", (r.returncode, r.stdout, r.stderr)
    stop_board_sshd(b)
    b.run(f"HOME={state['old_home']}; rm -r {BOARD_HOME}")
    if state["old_password"] is None:
        b.run("config unset remote.password")
    else:
        b.run(f"config set remote.password {state['old_password']}")
    cleanup()
