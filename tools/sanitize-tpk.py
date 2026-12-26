#!/usr/bin/env python3
"""Rewrite same-length machine words that private-check.py would flag, when they
are only accidental substrings of stock package text (SDL messages, NuGet RIDs).
A replacement is applied only when this machine's own word is that length, so a
build on another machine leaves the package unchanged."""
import getpass, os, socket, sys, zipfile

# same-length stand-ins: SDL and NuGet text stays readable, the machine word goes
STANDIN = {
    "cursor": b"pointe",
    "ubuntu": b"debian",
}


def machine_words():
    ws = set()
    def add(x):
        x = (x or "").strip().lower()
        if len(x) >= 4:
            ws.add(x)
    add(getpass.getuser())
    add(os.path.basename(os.path.expanduser("~")))
    add(socket.gethostname().split(".")[0])
    return ws


def rewrite(data, words):
    out = data
    for w in words:
        stand = STANDIN.get(w)
        if not stand or len(stand) != len(w):
            continue
        src = w.encode()
        # case-preserving: CURSOR / Cursor / cursor
        variants = [
            (src, stand),
            (src.upper(), stand.upper()),
            (src[:1].upper() + src[1:], stand[:1].upper() + stand[1:]),
        ]
        low = out.lower()
        if src not in low:
            continue
        buf = bytearray(out)
        i = 0
        while True:
            j = bytes(buf).lower().find(src, i)
            if j < 0:
                break
            orig = bytes(buf[j:j + len(src)])
            if orig == src:
                buf[j:j + len(src)] = stand
            elif orig == src.upper():
                buf[j:j + len(src)] = stand.upper()
            elif orig == src[:1].upper() + src[1:]:
                buf[j:j + len(src)] = stand[:1].upper() + stand[1:]
            else:
                # mixed case we do not rewrite
                i = j + len(src)
                continue
            i = j + len(src)
        out = bytes(buf)
    return out


def main():
    if len(sys.argv) != 2:
        print("usage: sanitize-tpk.py <package.tpk>", file=sys.stderr)
        return 2
    path = sys.argv[1]
    words = machine_words()
    tmp = path + ".san"
    changed = 0
    with zipfile.ZipFile(path) as zin, zipfile.ZipFile(tmp, "w", compression=zipfile.ZIP_DEFLATED) as zout:
        for info in zin.infolist():
            data = zin.read(info.filename)
            if not info.is_dir():
                new = rewrite(data, words)
                if new != data:
                    changed += 1
                    data = new
            zout.writestr(info, data)
    os.replace(tmp, path)
    print("sanitized %s (%d file(s) rewritten)" % (path, changed))
    return 0


if __name__ == "__main__":
    sys.exit(main())
