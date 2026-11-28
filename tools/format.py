#!/usr/bin/env python3
"""
LiteTX code formatter: clang-format for the C code (src/, tests/), Prettier for the WebUI (webui/).

Style: .clang-format (project root) and webui/.prettierrc.json.
Setup once:  python -m pip install -r tools/requirements.txt   (clang-format)
             cd webui && npm install                          (Prettier, with the other WebUI tools)

  python tools/format.py            format every file
  python tools/format.py --check    only list files that are not formatted (exit 1 if any)
  python tools/format.py <files>    format only these files (files of other kinds are skipped)
  python tools/format.py --hook     Claude Code hook: formats the file named in the hook JSON on stdin
"""
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WEBUI = ROOT / "webui"
SKIP_DIRS = {"node_modules", "dist", "build", ".git", "__pycache__", "sdk"}
C_RE = re.compile(r"^(src|tests)/(?!.*/sdk/).*\.(c|h)$")
WEB_RE = re.compile(r"^webui/(?!.*/(node_modules|dist)/).*\.(ts|tsx|css|html)$")


def rel(f):
    """Project-relative path with forward slashes, or None when outside the project."""
    p = Path(f)
    p = (p if p.is_absolute() else ROOT / p).resolve()
    try:
        return p.relative_to(ROOT).as_posix()
    except ValueError:
        return None


def walk(top):
    out = []
    for dirpath, dirnames, filenames in os.walk(ROOT / top):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        out += [rel(Path(dirpath) / n) for n in filenames]
    return out


def clang_format_exe():
    try:
        import clang_format  # pip package "clang-format"

        return clang_format.get_executable("clang-format")
    except ImportError:
        return shutil.which("clang-format")


def prettier_cmd():
    cli = WEBUI / "node_modules" / "prettier" / "bin" / "prettier.cjs"
    node = shutil.which("node")
    return [node, str(cli)] if node and cli.exists() else None


def format_c(files, check):
    if not files:
        return []
    exe = clang_format_exe()
    if not exe:
        raise RuntimeError("clang-format not installed: python -m pip install -r tools/requirements.txt")
    args = ["--dry-run", "--Werror"] if check else ["-i"]
    r = subprocess.run([exe, *args, *files], cwd=ROOT, capture_output=True, text=True)
    if not check:
        if r.returncode != 0:
            raise RuntimeError(r.stderr or f"clang-format exit {r.returncode}")
        return []
    bad = {rel(m.group(1)) for m in re.finditer(r"^(.+?):\d+:\d+: (?:error|warning):", r.stderr, re.M)}
    return sorted(b for b in bad if b)


def format_web(files, check):
    if not files:
        return []
    cmd = prettier_cmd()
    if not cmd:
        raise RuntimeError("Prettier not installed: run npm install in webui/")
    paths = [f[len("webui/") :] for f in files]
    args = ["--list-different"] if check else ["--write", "--log-level", "warn"]
    r = subprocess.run([*cmd, *args, *paths], cwd=WEBUI, capture_output=True, text=True)
    if check:
        return ["webui/" + line.strip() for line in r.stdout.splitlines() if line.strip()]
    if r.returncode != 0:
        raise RuntimeError(r.stderr or f"prettier exit {r.returncode}")
    return []


STRIP_RE = re.compile(r'"(?:[^"\\\n]|\\.)*"|\'(?:[^\'\\\n]|\\.)*\'|/\*.*?\*/|//[^\n]*', re.S)
DEFINE_RE = re.compile(r"\s*#\s*(define|undef)\b")


def check_defines(path):
    """Rule: every #define / #undef sits at the top of the file, before the first function
    (inline functions included). Returns 'file:line: message' strings for the ones that do not."""
    text = (ROOT / path).read_text(encoding="utf-8")
    # blank out comments and string / char literals, keeping the line breaks
    clean = STRIP_RE.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)
    lines = clean.split("\n")
    out = []
    depth = 0
    first_fn = None  # line of the first function body
    last_code = ""  # last code character before the current position, at any depth
    in_directive = False
    for no, line in enumerate(lines, 1):
        directive = in_directive or line.lstrip().startswith("#")
        in_directive = directive and line.rstrip().endswith("\\")  # continued on the next line
        if directive:
            if DEFINE_RE.match(line) and first_fn is not None:
                kind = "inside a function" if depth > 0 else f"after the first function (line {first_fn})"
                out.append(f"{path}:{no}: #define / #undef {kind}: move it to the top of the file")
            continue
        for ch in line:
            if ch == "{":
                # a function body opens at file level right after the parameter list: ") {"
                if depth == 0 and last_code == ")" and first_fn is None:
                    first_fn = no
                depth += 1
            elif ch == "}":
                depth = max(0, depth - 1)
            if not ch.isspace():
                last_code = ch
    return out


def hook_file():
    try:
        j = json.load(sys.stdin)
    except ValueError:
        return None
    return (j.get("tool_input") or {}).get("file_path") or (j.get("tool_response") or {}).get("filePath")


def main():
    argv = sys.argv[1:]
    check = "--check" in argv
    hook = "--hook" in argv
    files = [a for a in argv if not a.startswith("--")]

    if hook:
        f = hook_file()
        if not f:
            return 0
        files = [f]
        # a formatter that is not installed yet never gets in the way of an edit
        r = rel(f) or ""
        if (C_RE.match(r) and not clang_format_exe()) or (WEB_RE.match(r) and not prettier_cmd()):
            return 0

    names = [rel(f) for f in files] if files else walk("src") + walk("tests") + walk("webui")
    names = [n for n in names if n]
    c_files = [n for n in names if C_RE.match(n)]
    web_files = [n for n in names if WEB_RE.match(n)]

    bad = format_c(c_files, check) + format_web(web_files, check)
    rules = [v for f in c_files for v in check_defines(f)]
    if hook:
        if rules:  # exit 2: Claude Code shows this to Claude, which must fix it
            print("LiteTX rule: all #defines at the top of the file.\n" + "\n".join(rules), file=sys.stderr)
            return 2
        return 0
    if rules:
        print(f"#define placement ({len(rules)}), all #defines go at the top of the file:\n  " + "\n  ".join(rules))
    if check:
        if bad:
            print(f"Not formatted ({len(bad)}):\n  " + "\n  ".join(bad) + "\nRun: python tools/format.py")
        if bad or rules:
            return 1
        print(f"All {len(c_files) + len(web_files)} files formatted, #define placement OK.")
    else:
        print(f"Formatted {len(c_files)} C and {len(web_files)} WebUI files.")
    return 1 if rules else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as e:  # noqa: BLE001 - report any tool failure in one line
        print(f"format: {e}", file=sys.stderr)
        sys.exit(0 if "--hook" in sys.argv else 1)
