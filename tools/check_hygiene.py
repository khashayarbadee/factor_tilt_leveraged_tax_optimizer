"""Look for private content in the files Git would publish: e-mail addresses, passwords and keys, paths of one computer,
large data files, and the words of an optional private list."""

import hashlib
import re
import subprocess
from pathlib import Path

# Words that must never be published, as SHA-256 hashes of the lower-case word, one per line. The list is optional and
# Git ignores it: a hash of a known word is easy to guess, so the list itself is private.
PRIVATE_WORDS = Path(__file__).with_name("private_words_sha256.local.txt")
FORBIDDEN_SHA256 = (
    set(PRIVATE_WORDS.read_text(encoding="utf-8").split()) if PRIVATE_WORDS.is_file() else set()
)

EMAIL = re.compile(r"[\w.+-]+@[\w-]+\.[\w.-]+")
PATH = re.compile(r"[A-Za-z]:\\(?:Users|Documents|reseach|research)|/home/[a-z]|/Users/")
ASSIGNMENT = re.compile(
    r"""(?i)(password|passwd|secret|api[_-]?key|token)\s*[:=]\s*["'][^"']+["']"""
)
WORDS = re.compile(r"[A-Za-z]+")
LINK = re.compile(r"https://\S+")  # the links to the two projects hold the owner's account name
NAME_THE_AUTHOR = ("LICENSE", "CITATION.cff")


def inspect(path, relative=None):
    relative = relative or path.name
    if relative == "tools/check_hygiene.py":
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

        for word in [] if relative in NAME_THE_AUTHOR else WORDS.findall(LINK.sub("", line)):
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
    words = f"{len(FORBIDDEN_SHA256)} private words" if FORBIDDEN_SHA256 else "no private word list"
    print("\n".join(issues) if issues else f"Hygiene OK ({words})")
    return int(bool(issues))


if __name__ == "__main__":
    raise SystemExit(main())
