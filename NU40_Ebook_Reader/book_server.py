#!/usr/bin/env python3
"""
NU40 e-book server (PC side).

Serves a small library of TXT books (CP949/EUC-KR or UTF-8) to the board over
USB serial. Each book is split into display lines (38 width-units per line);
the board asks for chunks of lines and shows them.

Usage:
    pip3 install pyserial
    python3 book_server.py                        # serves ./books/*.txt
    python3 book_server.py a.txt b.txt dir/       # files and/or folders
    python3 book_server.py -p /dev/cu.usbmodemXXXX
    python3 book_server.py --check                # only paginate + statistics

Protocol (board -> PC, PC -> board)
    LIST                -> "BOOKS <n>\\n<title>\\n<title>...\\x03"
    OPEN <i>            -> "OK\\x03"                  (select book i)
    GET <start> <count> -> "LINES <start> <count> <total>\\n<line>\\n...\\x03"
                           (start -1 = resume bookmark of the open book)
    MARK <line>         -> (no reply) save reading position of the open book
"""
import argparse
import glob
import json
import re
import sys
import time
import unicodedata
from pathlib import Path

LINE_UNITS = 38      # 304 px: hangul = 2 units (16 px), ASCII = 1 unit (8 px)
LINES_PER_PAGE = 11


def strip_binary_header(raw: bytes) -> bytes:
    """Some TXT viewers prepend a binary header (magic + NUL padding).
    Skip it: the text starts where 64 consecutive printable bytes begin."""
    if b"\x00" not in raw[:512]:
        return raw

    def texty(c):
        return c in (9, 10, 13) or 0x20 <= c < 0x7F or c >= 0x80

    run = 0
    for i, c in enumerate(raw[:20000]):
        run = run + 1 if texty(c) else 0
        if run >= 64:
            return raw[i - 63:]
    return raw


def load_text(path: Path) -> str:
    raw = strip_binary_header(path.read_bytes())
    for enc in ("utf-8-sig", "cp949"):
        try:
            return raw.decode(enc)
        except UnicodeDecodeError:
            continue
    return raw.decode("cp949", errors="replace")


def char_units(ch: str) -> int:
    if ch == "\t":
        return 2
    # wide, fullwidth and ambiguous (quotes, ellipsis...) -> 2 to stay safe
    return 2 if unicodedata.east_asian_width(ch) in ("W", "F", "A") else 1


def wrap_paragraph(par: str):
    lines, cur, units = [], "", 0
    last_space = -1                      # index in cur of last space
    for ch in par:
        u = char_units(ch)
        if units + u > LINE_UNITS:
            if ch == " ":
                lines.append(cur)
                cur, units, last_space = "", 0, -1
                continue
            # prefer breaking at a space close to the end of the line
            if last_space >= len(cur) - 8 and last_space > 0:
                lines.append(cur[:last_space])
                cur = cur[last_space + 1:]
                units = sum(char_units(c) for c in cur)
            else:
                lines.append(cur)
                cur, units = "", 0
            last_space = -1
        if ch == " ":
            if not cur:                  # no leading space on a wrapped line
                continue
            last_space = len(cur)
        cur += ch
        units += u
    if cur:
        lines.append(cur)
    return lines


def build_lines(text: str):
    text = text.replace("\r\n", "\n").replace("\r", "\n").replace("　", " ")
    text = re.sub(r"[ \t]+\n", "\n", text)
    text = re.sub(r"\n{3,}", "\n\n", text)       # max one blank line

    lines = []
    for par in text.split("\n"):
        par = par.strip()
        if not par:
            if lines and lines[-1] != "":
                lines.append("")
        else:
            lines.extend(wrap_paragraph(par))
    return lines


def book_title(path: Path) -> str:
    """'[작가]_제목-abc123.txt' -> '제목 - 작가' (fits one menu line)."""
    stem = path.stem
    m = re.match(r"^\[(.+?)\][\s_+]*(.*)$", stem)
    author, title = (m.group(1), m.group(2)) if m else ("", stem)
    title = re.sub(r"[-+\s]*\(?[A-Za-z]+\d{3,}\)?$", "", title)   # trailing id: -sdh1811, +(pinkstar0611)
    title = re.sub(r"[_+]+", " ", title).strip()
    text = f"{title} - {author}" if author else title

    out, units = "", 0
    for ch in text:
        u = char_units(ch)
        if units + u > LINE_UNITS - 2:
            return out + ".."
        out += ch
        units += u
    return out


def collect_books(args_paths):
    files = []
    for p in args_paths:
        p = Path(p).expanduser()
        if p.is_dir():
            files.extend(sorted(p.glob("*.txt")))
        elif p.is_file():
            files.append(p)
    return files


def find_port():
    ports = sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*"))
    return ports[0] if ports else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("books", nargs="*",
                    help="txt files or folders (default: ./books next to this script)")
    ap.add_argument("-p", "--port")
    ap.add_argument("--check", action="store_true",
                    help="only paginate and print statistics")
    args = ap.parse_args()

    here = Path(__file__).resolve().parent
    files = collect_books(args.books or [here / "books"])
    if not files:
        sys.exit("No .txt books found. Put files in the books/ folder or pass paths.")

    library = []
    for f in files:
        lines = build_lines(load_text(f))
        longest = max(len(l.encode("utf-8")) for l in lines)
        library.append({"file": f, "title": book_title(f), "lines": lines})
        print(f"[book] {f.name}: {len(lines)} lines "
              f"(~{len(lines) // LINES_PER_PAGE} pages, longest line {longest} bytes)"
              f"  -> menu: {library[-1]['title']}")
    if args.check:
        return

    import serial  # pyserial

    bookmark_file = here / "bookmark.json"

    def load_bm(name):
        try:
            return json.loads(bookmark_file.read_text()).get(name, 0)
        except Exception:
            return 0

    def save_bm(name, n):
        try:
            data = json.loads(bookmark_file.read_text())
        except Exception:
            data = {}
        data[name] = n
        bookmark_file.write_text(json.dumps(data, ensure_ascii=False))

    port = args.port or find_port()
    if not port:
        sys.exit("No board found. Plug in the NU40 DK or pass -p <port>.")
    print(f"[serial] opening {port}  (Ctrl+C to quit)")

    current = 0

    with serial.Serial(port, 115200, timeout=0.2) as ser:
        buf = b""
        while True:
            buf += ser.read(256)
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                line = line.strip()

                if line == b"LIST":
                    titles = "\n".join(b["title"] for b in library)
                    ser.write(f"BOOKS {len(library)}\n{titles}".encode("utf-8") + b"\x03")
                    print(f"[send] library ({len(library)} books)")
                    continue

                m = re.match(rb"OPEN (\d+)", line)
                if m:
                    current = min(int(m.group(1)), len(library) - 1)
                    ser.write(b"OK\x03")
                    print(f"[open] {library[current]['title']}")
                    continue

                m = re.match(rb"MARK (-?\d+)", line)
                if m:
                    save_bm(library[current]["file"].name, int(m.group(1)))
                    continue

                m = re.match(rb"GET (-?\d+) (\d+)", line)
                if not m:
                    continue
                book = library[current]
                lines = book["lines"]
                total = len(lines)
                start, count = int(m.group(1)), int(m.group(2))
                if start < 0:
                    start = load_bm(book["file"].name)
                start = max(0, min(total - 1, start))
                chunk = lines[start:start + count]
                head = f"LINES {start} {len(chunk)} {total}\n"
                ser.write(head.encode() + "\n".join(chunk).encode("utf-8") + b"\x03")
                print(f"[send] lines {start}-{start + len(chunk) - 1} / {total}")
            time.sleep(0.01)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
