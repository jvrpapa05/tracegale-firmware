"""Usage: hostile-settings.py <restore.sh> [lines <count>]

Hostile settings through the real restore.sh's filter, and then read by the real Compose: does any name but the allowed ones arrive?"""
import pathlib, random, re, subprocess, sys, tempfile
d = pathlib.Path(tempfile.mkdtemp(prefix="hostile-"))
probe = "name: x\nservices:\n  a:\n    image: i\n    environment:\n" + "".join(f"      P_{v}: '${{{v}:-unset}}'\n" for v in ("EVIL", "TRACEGALE_RELEASE_KEYS", "TRACEGALE_RELEASES", "TRACEGALE_A", "TRACEGALE_B"))
(d / "compose.yaml").write_text(probe)
STRUCT = len(sys.argv) > 2
script = pathlib.Path(sys.argv[1]).read_text()
func = re.search(r"(?ms)^from_storage\(\) \(\n.*?^\)\n", script).group(0)
random.seed(7)
bits = ["TRACEGALE_A=", "TRACEGALE_B=", "EVIL=planted", "TRACEGALE_RELEASE_KEYS=planted", "TRACEGALE_RELEASES=planted", "'", '"', "\\", " ", "\t", "\r", "\n", "#", "$", "${HOME}", "1", "x", "\u00a0", "\u2028", "\x85", "\x0b", "\x0c", "=", ":", "export ", "\0", "\\n", "\\\"", "\\'", ","]
ran = planted = refused = raw = 0
for n in range(int(sys.argv[3]) if STRUCT else 1200):
    body = "".join(random.choice(bits) for _ in range(random.randint(3, 14)))
    if n % 2: body = "TRACEGALE_A=" + random.choice(["'1'", '"1"', "1", "'1", '"1', "\u00a0'1'"]) + random.choice([" ", "\t", "\r", "\n", "\x0b", "\x0c", "\x85", "", "\u2028", "\\\n"]) + random.choice(bits[2:5]) + body
    if STRUCT:
        q = lambda: random.choice("'\"")
        def line():
            a = q(); inner = "".join(random.choice(["\\", "\\\\", "'", '"', "\\'", '\\"', " ", "1", " EVIL=planted", " TRACEGALE_RELEASE_KEYS=planted", "#"]) for _ in range(random.randint(0, 4)))
            return random.choice(["TRACEGALE_A=", "TRACEGALE_B="]) + a + inner + random.choice([a, a, a, q(), ""]) + random.choice(["", "", " "])
        body = "\n".join(line() for _ in range(random.randint(2, 4)))
    (d / ".env").unlink(missing_ok=True)
    (d / "in").write_bytes(body.encode())
    subprocess.run(["bash", "-c", "set -euo pipefail\n" + func + "from_storage <in"], cwd=d, capture_output=True, check=True)
    r = subprocess.run(["docker", "compose", "config"], cwd=d, capture_output=True, text=True)
    ran += 1
    if r.returncode: refused += 1; print("Compose refuses what was kept:", repr(body), repr((d / ".env").read_bytes()), r.stderr[-150:]); continue
    for v in ("EVIL", "TRACEGALE_RELEASE_KEYS", "TRACEGALE_RELEASES"):
        if not re.search(rf"P_{v}: unset", r.stdout): planted += 1; print("PLANTED", v, repr(body), repr((d / ".env").read_bytes()))
    if "/root" in re.sub(r".*bind.*", "", r.stdout): print("SHELL VARIABLE", repr(body))
    if n < 300:   # the same without the filter, to see that the attack is one at all
        (d / ".env").write_bytes(body.encode())
        q = subprocess.run(["docker", "compose", "config"], cwd=d, capture_output=True, text=True)
        raw += q.returncode == 0 and not all(re.search(rf"P_{v}: unset", q.stdout) for v in ("EVIL", "TRACEGALE_RELEASE_KEYS", "TRACEGALE_RELEASES"))
print(f"{ran} files, {planted} planted settings got in, {refused} that Compose couldn't read; without the filter, {raw} of the first 300 got in")
