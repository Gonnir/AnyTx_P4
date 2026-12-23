#!/usr/bin/env python3
"""Pictures and PDF of the user manual (docs/MANUAL.md -> docs/AnyTx_User_Manual.pdf).

  python3 tools/gen_manual.py            pictures from the simulator (sim/run/<board>_t1/shots) and the PDF
  python3 tools/gen_manual.py --pdf      only the PDF

Run "sim/run_tests.sh sim p4 s3" first to refresh the screenshots. The PDF is printed by Edge or Chrome
(or the browser given in the BROWSER_EXE variable); the pictures need Pillow.
"""
import html, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS, MD, PDF = ROOT / "docs", ROOT / "docs/MANUAL.md", ROOT / "docs/AnyTx_User_Manual.pdf"
CSS = """
@page { size: A4; margin: 17mm 16mm 18mm; @bottom-center { content: counter(page); font: 9pt sans-serif; color: #666 } }
body { font: 10.3pt/1.45 "Segoe UI", Arial, sans-serif; color: #1a1a1a; margin: 0 }
h1 { font-size: 27pt; margin: 0 0 8pt } h2 { font-size: 17pt; margin: 24pt 0 6pt; padding-bottom: 3pt; border-bottom: 2px solid #0a7f93 }
h3 { font-size: 12.5pt; margin: 15pt 0 4pt } h2, h3 { break-after: avoid } p { margin: 5pt 0 } ul, ol { margin: 5pt 0; padding-left: 18pt } li { margin: 2pt 0 }
table { border-collapse: collapse; width: 100%; margin: 7pt 0; font-size: 9.4pt } th, td { border: 1px solid #c8ced2; padding: 3.5pt 6pt; text-align: left; vertical-align: top }
th { background: #e9f1f3 } tr, .fig, blockquote, pre { break-inside: avoid } thead { display: table-header-group }
code { font: 9pt Consolas, monospace; background: #f0f2f3; padding: 0 2pt } pre { background: #f0f2f3; padding: 6pt; font-size: 8.2pt; white-space: pre-wrap } pre code { padding: 0; font-size: inherit }
blockquote { margin: 8pt 0; padding: 4pt 10pt; border-left: 4px solid #d9822b; background: #fdf4ea }
.fig { text-align: center; margin: 9pt 0; font-size: 9pt; color: #444 } .fig img { vertical-align: top; margin: 0 3pt 3pt }
a { color: #0a6678; text-decoration: none }
"""

def pictures():
    from PIL import Image
    names = sorted(set(re.findall(r'manual/((?:s3|p4)_\w+\.png)', MD.read_text("utf-8"))))
    out = DOCS / "manual"; out.mkdir(exist_ok=True)
    for n in names:
        src = ROOT / "sim/run" / (n[:2] + "_t1") / "shots" / ("t1_" + n[3:])
        Image.open(src).convert("RGB").quantize(128, dither=Image.Dither.NONE).save(out / n, optimize=True)
    print(len(names), "pictures")

def slug(h): return re.sub(r"[^\w\- ]", "", h.lower()).replace(" ", "-")

def inline(s):
    code = []
    s = re.sub(r"`([^`]+)`", lambda m: code.append(m[1]) or f"\0{len(code) - 1}\0", s)
    s = html.escape(s, quote=False)
    s = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", s)
    s = re.sub(r"\*(.+?)\*", r"<i>\1</i>", s)
    s = re.sub(r"\[([^\]]+)\]\((#[^)]+)\)", r'<a href="\2">\1</a>', s)
    s = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", s)              # links to files make no sense on paper
    return re.sub(r"\0(\d+)\0", lambda m: f"<code>{html.escape(code[int(m[1])])}</code>", s)

def to_html(md):
    """The subset of Markdown the manual uses: headings, paragraphs, lists, tables, quotes, code blocks, figure lines."""
    out, L, i = [], md.split("\n"), 0
    cells = lambda r: [inline(c.strip()) for c in r.strip().strip("|").split("|")]
    while i < len(L):
        s = L[i]
        if not s.strip(): i += 1
        elif s.startswith("```"):
            j = L.index("```", i + 1); out.append("<pre><code>" + html.escape("\n".join(L[i + 1:j])) + "</code></pre>"); i = j + 1
        elif m := re.match(r"(#+) (.+)", s):
            n = len(m[1]); out.append(f'<h{n} id="{slug(m[2])}">{inline(m[2])}</h{n}>'); i += 1
        elif s.startswith("<p"): out.append(s.replace('<p align="center">', '<p class="fig">')); i += 1
        elif s.startswith("|"):
            head = "".join(f"<th>{c}</th>" for c in cells(s)); i += 2; rows = ""
            while i < len(L) and L[i].startswith("|"): rows += "<tr>" + "".join(f"<td>{c}</td>" for c in cells(L[i])) + "</tr>"; i += 1
            out.append(f"<table><thead><tr>{head}</tr></thead><tbody>{rows}</tbody></table>")
        elif re.match(r"(- |\d+\. )", s):
            tag = "ul" if s[0] == "-" else "ol"; items = []
            while i < len(L) and L[i].strip():
                m = re.match(r"(?:- |\d+\. )(.+)", L[i])
                if m: items.append(m[1])
                else: items[-1] += " " + L[i].strip()
                i += 1
            out.append(f"<{tag}>" + "".join(f"<li>{inline(x)}</li>" for x in items) + f"</{tag}>")
        else:
            quote, p = s.startswith(">"), []
            while i < len(L) and L[i].strip() and not re.match(r"(#|\||<p|```|- |\d+\. )", L[i]): p.append(L[i].lstrip("> ")); i += 1
            t = f"<p>{inline(' '.join(p))}</p>"; out.append(f"<blockquote>{t}</blockquote>" if quote else t)
    return f'<!DOCTYPE html><html lang="en"><meta charset="utf-8"><title>AnyTx - User Manual</title><style>{CSS}</style><body>' + "\n".join(out)

def browser():
    pf = [os.environ.get("ProgramFiles", ""), os.environ.get("ProgramFiles(x86)", "")]
    c = [os.environ.get("BROWSER_EXE")] + [p + e for p in pf for e in (r"\Microsoft\Edge\Application\msedge.exe", r"\Google\Chrome\Application\chrome.exe")]
    c += [shutil.which(n) for n in ("google-chrome", "chromium", "chromium-browser", "microsoft-edge")]
    return next((x for x in c if x and os.path.exists(x)), None) or sys.exit("No Edge / Chrome found, set BROWSER_EXE")

def pdf():
    page = DOCS / "_manual.html"                                # next to the pictures, so that the relative paths work
    page.write_text(to_html(MD.read_text("utf-8")), "utf-8")
    try:
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as prof:
            PDF.unlink(missing_ok=True)
            subprocess.run([browser(), "--headless", "--disable-gpu", f"--user-data-dir={prof}", "--no-pdf-header-footer",
                            f"--print-to-pdf={PDF}", page.as_uri()], check=True, timeout=120, stderr=subprocess.DEVNULL)
    finally: page.unlink()
    print(PDF.name, PDF.stat().st_size // 1024, "KB")

if __name__ == "__main__":
    if "--pdf" not in sys.argv: pictures()
    pdf()
