"""Prevent licensed data, credentials and machine-specific paths in Git."""

import hashlib
import re
import subprocess
from pathlib import Path

FORBIDDEN_SHA256 = {
    "01f3c2eaed4a1fe7cc94ffff101993da43bacee851dc1bbbcf70f1f6f1af848d",
    "0d40b2e80f55b939361d20c7ea16e9ff04ef858328ab7a7885bacbd6a1642634",
    "0fb9765e58d296e5762b8a9d884224cf812f739f2815b12625bfc9c309486a4e",
    "1462fe8688993b3480eab61c1e3d6e6dd40fe8d194104faf4edc0d1cf7432c3a",
    "442bbe3036f0100e7322192888cbc52ea3ed5c21bf2268be619c1b83cfef3161",
    "64469c596b2d8211edd9bb38edcb8447dc66839db69de1aa2c7cefb41a86e7fa",
    "64da29b3162c548ffc9b780ce070b33915ff2f79e0345951b3eb3ffd9d848a48",
    "6bd4f5d8661afe2de425217153dc5b5489e2c88ad6aaca7a27bb295501f64514",
    "7bad9a2e28c4029ecb884cbcc72bc22833665f3e175c4e1634e9d9a693483f37",
    "7c823aaf3a6afcca4f60f9f414e0729ecd57deaa8a12830c95b45d34534b8137",
    "7e6578c2e34b53136741c6efe7799a2dce739651c22404a7894b48d42aa88b41",
    "8368e1ace1f25a6c05d2b6929a0c4e66d66bb428c9b59a8a94cf39da653b25c3",
    "84c7497f72a364dbd11636ddaaf2ed48705ae4790d4a70dc8f2aa302482b39db",
    "8f2b599b61cdb4f376d359b53ef170b025dfd1512fd0dad65a87184bb20fa20c",
    "95beadf0afee4499ee14d1b5adbe811c555da30feb6b07611524834dbab27b6e",
    "9d12012a507b05ddf17507d8fbd72964985bc0ff1921f4101c424b1081f8adde",
    "a8c9c0a3e7748e786dcd17bdef73b86f2eb9955223dc2c67e181cde56905d608",
    "aa11c680c0a7bc6394afe7365d79cb1f4a8a5154ffbfa9d3d85fb9c0ba09a867",
    "bb2255fa30c66120732ac53d4efd832ff908d980f2e40358b8eaa3c29d410881",
    "d3e6d3e57e3be149843053b4c8b8aed5d016d92a466624b411be3d95e7fadb94",
    "d5d4f1e5cc5a6d94cba168f97a4e0753a5a2123955180ff743ae71f2464c8a89",
    "dcd13d90316694c36ef77e0943fdca0159ee19267b99b47ee54442418ddd8e98",
    "ec87d0e0735ce8d20ddf792630a066ab99a7e3370281adc2eba9c3192033ff7f",
    "ecf8e5743f8620178eaa1442db2b9bef71c3d9b2f51977a90452537af3a33692",
    "edd8b455d91f0622d878862e5d94f86d6e6b71847df89c72c9735681e35d8777",
    "fb98cf2ade38179e2b33035d3ec37b1adab5508b222b8346c5d9cd46732229e4",
    "fd1fa5baa00345fc6bc833e7ef18d4da3b4bf3a7dcf1863e6500e6300382c61f",
}

EMAIL = re.compile(r"[\w.+-]+@[\w-]+\.[\w.-]+")
PATH = re.compile(r"[A-Za-z]:\\(?:Users|Documents|reseach|research)|/home/[a-z]|/Users/")
ASSIGNMENT = re.compile(
    r"""(?i)(password|passwd|secret|api[_-]?key|token)\s*[:=]\s*["'][^"']+["']"""
)
WORDS = re.compile(r"[A-Za-z]+")


def inspect(path, relative=None):
    relative = relative or path.name
    if relative in ("LICENSE", "tools/check_hygiene.py"):
        return []
    problems = []
    if path.stat().st_size > 1_000_000 or (
        path.suffix.lower() == ".csv" and path.stat().st_size > 200_000
    ):
        problems.append(f"{relative}: exceeds tracked file size limit")
    try:
        body = path.read_text(encoding="utf-8-sig")
    except UnicodeDecodeError:
        return problems
    for line_no, line in enumerate(body.splitlines(), 1):

        def problem(message, line_no=line_no):
            problems.append(f"{relative}:{line_no}: {message}")

        for word in WORDS.findall(line):
            if hashlib.sha256(word.lower().encode()).hexdigest() in FORBIDDEN_SHA256:
                problem(f"forbidden identifier {word}")
        for email in EMAIL.findall(line):
            if not email.lower().endswith(("@example.com", "@example.invalid")):
                problem("email address")
        if PATH.search(line):
            problem("absolute local path")
        if ASSIGNMENT.search(line):
            problem("secret-like assignment")
    return problems


def main():
    root = Path(__file__).resolve().parents[1]
    command = ["git", "ls-files", "--cached", "--others", "--exclude-standard", "-z"]
    entries = subprocess.check_output(command, cwd=root).decode("utf-8").split("\0")
    issues = []
    for name in sorted(set(entries) - {""}):
        path = root / name
        if path.is_file():
            issues.extend(inspect(path, relative=name))
    print("\n".join(issues) if issues else "Hygiene OK")
    return int(bool(issues))


if __name__ == "__main__":
    raise SystemExit(main())
