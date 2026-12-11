#!/usr/bin/env bash
# Refuses a push that would publish something private. Run by .git/hooks/pre-push (install: bash check-public.sh --install)
# and by hand at any time: bash check-public.sh
#   1. No private path may be tracked (the private tools, the backlog, audio, screenshots, local settings, and any
#      .claude/ folder: Claude Code's settings.local.json keeps approved commands verbatim, secrets included).
#   2. No tracked text file may name this machine's paths or a private word (PRIVATE_WORDS in local.env).
#   3. Comments and notes are about the code only: no tracked text file may cite "the author" or "the user", or swear
#      (third-party licence texts and headers excepted).
#   4. As the pre-push hook (--pre-push, refs on stdin as git passes them): checks 1-3 on what the push publishes, read
#      from git rather than from the files on disk: every path in each pushed ref's tree, every file version the remote
#      does not have yet (nor any remote-tracking ref, such as a fetched pull request head), and the message of every commit and annotated tag it would publish. The files on disk are not
#      what a push publishes: a release pushes a packaged commit older than the checkout, and uncommitted edits are
#      never pushed.
set -e
R="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$R"
if [ "$1" = "--install" ]; then
	hooks="$(git rev-parse --git-common-dir)/hooks"
	printf '#!/usr/bin/env bash\nexec bash "$(git rev-parse --show-toplevel)/check-public.sh" --pre-push\n' > "$hooks/pre-push"
	chmod +x "$hooks/pre-push"
	echo "pre-push hook installed"
	exit 0
fi
[ -f local.env ] && while IFS= read -r line || [ -n "$line" ]; do
	case "$line" in PRIVATE_WORDS=*) export "PRIVATE_WORDS=${line#*=}" ;; esac
done < local.env
# a push: git passes one line per ref on stdin, "<local ref> <local sha> <remote ref> <remote sha>"
export AG_PUSH_REFS=""
if [ "$1" = "--pre-push" ]; then
	AG_PUSH_REFS="$(mktemp)"; trap 'rm -f "$AG_PUSH_REFS"' EXIT
	cat > "$AG_PUSH_REFS"
fi

python -c '
import os, re, subprocess, sys
def git(*args, data=None):
    return subprocess.run(["git", *args], input=data, stdout=subprocess.PIPE, check=True).stdout
bad = []
private_path = re.compile(r"(^|/)\.claude/|^(BACKLOG\.md$|local\.env$|tools/(?!EspGen/|HallGen/|Localize/)|config/Sound/|docs/images/|docs/SCREENSHOTS\.md$|snapshots/|release/|build/)|\.(wav|lip|fuz|xwm)$", re.I)
words = [w.strip() for w in os.environ.get("PRIVATE_WORDS", "").split(",") if w.strip()]
if not words:
    bad.append("PRIVATE_WORDS is not set in local.env: the personal-word check cannot run")
leak = re.compile("|".join([r"C:[/\\]mods", r"C:[/\\]Users", r"/c/Users", r"C:[/\\]dev[/\\]", r"FUS v5", r"Librum"]
                           + [r"\b" + re.escape(w) + r"\b" for w in words]), re.I)
about = re.compile(r"\b(the author|the user)\b|\bfuck|\bshit\b|\bgoddamn", re.I)
third_party = ("LICENSE", "config/PrismaUI/views/AdventurersGuild/fonts/Cyrodiil-OFL.txt", "src/plugin/src/MagelightUI_API.h",
               "src/plugin/external/skyrimnet/PublicAPI.h", "src/plugin/external/skyrimnet/PublicAPIMemoryQuery.h",
               "src/plugin/external/skyrimnet/PublicAPIDiaryQuery.h")
own = ("check-public.sh", "package-source.sh", "packaging/package.py")  # hold the path patterns themselves


def check_file(f, data):
    if f in own:
        return
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        try:
            text = data.decode("utf-16")
        except UnicodeDecodeError:
            return  # binary
    for n, line in enumerate(text.splitlines(), 1):
        if leak.search(line):
            bad.append(f"{f}:{n}: {line.strip()[:100]}")
        elif f not in third_party and about.search(line):
            bad.append(f"{f}:{n}: not about the code: {line.strip()[:100]}")


def check_message(label, line):
    if leak.search(line):
        bad.append(f"{label}: {line.strip()[:100]}")
    elif about.search(line):
        bad.append(f"{label}, not about the code: {line.strip()[:100]}")


refs = os.environ.get("AG_PUSH_REFS")
if not refs:
    # by hand: the tracked files as they are on disk
    files = [f for f in git("ls-files", "-z").decode("utf-8").split("\0") if f]
    for f in files:
        if private_path.search(f):
            bad.append(f"private path is tracked: {f}")
    for f in files:
        with open(f, "rb") as fh:
            check_file(f, fh.read())
    done = f"{len(files)} tracked files"
else:
    # a push: what it publishes, read from git
    pushed, deleted = [], 0
    for line in open(refs, encoding="utf-8"):
        parts = line.split()
        if not parts:
            continue
        if len(parts) != 4:
            bad.append(f"ref line not understood, so not checked: {line.strip()[:100]}")
            continue
        lref, lsha, rref, rsha = parts
        if not lsha.strip("0"):
            deleted += 1  # a deleted ref publishes nothing
            continue
        # what is already public: the old commit of the remote when this repository knows it, and every remote-tracking
        # ref (the head of a pull request from a contributor is one once fetched: git fetch origin refs/pull/N/head:refs/remotes/origin/pull/N)
        known = rsha.strip("0") and subprocess.run(["git", "cat-file", "-e", rsha + "^{commit}"],
                                                   stderr=subprocess.DEVNULL).returncode == 0
        pushed.append((lref, lsha, ([lsha, "^" + rsha] if known else [lsha]) + ["--not", "--remotes"]))
    paths, named, messages = set(), {}, 0
    for lref, lsha, span in pushed:
        tip = [p for p in git("ls-tree", "-r", "-z", "--name-only", lsha + "^{tree}").decode("utf-8").split("\0") if p]
        if not tip:
            bad.append(f"{lref}: no files read from {lsha[:9]}, so nothing in it was checked")
        paths.update(tip)
        for row in git("rev-list", "--objects", *span).decode("utf-8").splitlines():
            sha, _, path = row.partition(" ")
            if path:
                named.setdefault(sha, path)  # trees and blobs the remote lacks, each at the first path seen
        commit = "?"
        for line in git("log", "--format=--- commit %h%n%B", *span).decode("utf-8", "replace").splitlines():
            if line.startswith("--- commit "):
                commit = line[11:]
                messages += 1
            else:
                check_message(f"commit {commit} message", line)
        if git("cat-file", "-t", lsha).strip() == b"tag":
            messages += 1
            for line in git("cat-file", "tag", lsha).decode("utf-8", "replace").partition("\n\n")[2].splitlines():
                check_message(f"tag {lref} message", line)
    for f in sorted(paths):
        if private_path.search(f):
            bad.append(f"private path is pushed: {f}")
    blobs = []
    for row in git("cat-file", "--batch-check", data="".join(s + "\n" for s in named).encode()).decode().splitlines():
        sha, kind = (row.split() + ["", ""])[:2]
        if kind == "blob":
            blobs.append(sha)
    out, at = git("cat-file", "--batch", data="".join(s + "\n" for s in blobs).encode()), 0
    for sha in blobs:  # each one: "<sha> blob <size>", a newline, the content, a newline
        eol = out.index(b"\n", at)
        head = out[at:eol].split()
        if head[0].decode() != sha:
            sys.exit(f"PUSH REFUSED - git cat-file returned {head[0].decode()} for {sha}")
        check_file(named[sha], out[eol + 1:eol + 1 + int(head[2])])
        at = eol + 2 + int(head[2])
    done = (f"push of {len(pushed)} ref(s)" + (f" and {deleted} deleted" if deleted else "")
            + f": {len(paths)} paths, {len(blobs)} file versions the remote lacks, {messages} messages")
if bad:
    print("PUSH REFUSED - this would publish something private:", *bad, sep="\n  ")
    sys.exit(1)
print(f"check-public: {done}, nothing private")
'
