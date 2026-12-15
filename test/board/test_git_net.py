"""git over HTTPS (task 14.24c/d): a shallow clone of a small public GitHub
repository (octocat/Hello-World: one file, a few commits) through the
board's TLS, certificate checked. Skipped unless the board is on Wi-Fi.
Push with a token, the credential prompt and a wrong token are checked by
hand (COVERAGE "Checks by hand")."""

from run import Skip

URL = "https://github.com/octocat/Hello-World"
DIR = "/sd/tmp/bt/hw"


def on_wifi(b):
    out, _ = b.run("wifi", timeout=20)
    for _ in range(10):
        if "state      connected" in "\n".join(out):
            return
        out, _ = b.run("sleep 2; wifi", timeout=20)
    raise Skip("the board is not on Wi-Fi")


def test_clone_depth_1(b):
    on_wifi(b)
    b.run(f"rm -rf {DIR}", timeout=30)
    out, status = b.run(f"git clone --depth 1 {URL} {DIR}", timeout=120)
    assert status == 0, out
    out, status = b.run(f"cd {DIR}; git log --oneline | wc -l; cat README; git status --porcelain; cd /", timeout=30)
    assert status == 0, out
    assert out[0].strip() == "1", out
    assert "Hello World!" in out[1], out
    assert len(out) == 2, out   # a clean working tree
    b.run(f"rm -rf {DIR}", timeout=30)
