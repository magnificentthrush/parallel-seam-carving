"""Build report/report.pdf from report/report.md.

Usage:  python report/build_pdf.py
Needs:  pip install markdown, and Google Chrome or Microsoft Edge (used headless to print the PDF).
"""
import html
import os
import re
import shutil
import subprocess
import sys
import tempfile
from datetime import date
from pathlib import Path

import markdown

HERE = Path(__file__).resolve().parent
SRC = HERE / "report.md"
OUT = HERE / "report.pdf"

BROWSERS = [
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
    r"C:\Program Files (x86)\Google\Chrome\Application\chrome.exe",
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
    "google-chrome", "chromium", "chromium-browser", "msedge",
]

# Title page details (same layout as the course's lab report template).
COURSE = "Parallel Processing"
REPORT = "Project Report"
FACULTY = "Faculty of Computer Science"
INSTRUCTOR = ""          # e.g. "Dr. ..."; the line is left out while this is empty
LOGO = "logo.png"        # file in report/; set to "" to leave it out

# Black and white only; hierarchy comes from size and weight, not colour.
CSS = """
@page {
  size: A4;
  margin: 25.4mm;
  @bottom-center { content: counter(page); font: 10pt Calibri, Carlito, Arial, sans-serif; }
}
@page :first { @bottom-center { content: none; } }
html { font-family: Calibri, Carlito, Arial, sans-serif; font-size: 11pt; line-height: 1.4; color: #000; }
body { margin: 0; }
a { color: inherit; text-decoration: none; }
h1, h2, h3 { font-weight: bold; break-after: avoid; color: #000; }
h2 { font-size: 16pt; margin: 24px 0 8px; }
h3 { font-size: 13pt; margin: 16px 0 6px; }
p, li { text-align: justify; hyphens: auto; }
p { margin: 0 0 8px; orphans: 2; widows: 2; }
li { margin-bottom: 3px; }
code { font-family: Consolas, 'Courier New', monospace; font-size: 9.5pt; }
pre { border: 0.75pt solid #000; padding: 6px 9px; margin: 8px 0 12px;
      font-size: 9pt; line-height: 1.3; white-space: pre; overflow: hidden; break-inside: avoid; }
pre code { font-size: inherit; }
table { border-collapse: collapse; width: 100%; margin: 8px 0 14px; font-size: 9.5pt; break-inside: avoid; }
th, td { border: 0.75pt solid #000; padding: 3px 6px; text-align: left; vertical-align: top; }
th { font-weight: bold; }
td p { margin: 0; text-align: left; }
td code, th code { font-size: 8.5pt; }
figure { margin: 12px 0; text-align: center; break-inside: avoid; }
figure img { max-width: 100%; max-height: 100mm; }
figcaption { font-size: 10pt; font-style: italic; margin-top: 4px; }
.todo { font-weight: bold; font-style: italic; }
.todo::before { content: "["; } .todo::after { content: "]"; }

/* Title page: everything centred, 22 pt, like the template */
.titlepage { height: 246mm; display: flex; flex-direction: column; justify-content: center;
             text-align: center; break-after: page; font-size: 22pt; line-height: 1.3; }
.titlepage p { text-align: center; margin: 0; }
.titlepage .course { font-weight: bold; }
.titlepage .title { font-weight: bold; margin-top: 4px; }
.titlepage img { width: 64mm; height: 64mm; margin: 34px auto; display: block; }
.titlepage .bold { font-weight: bold; }
.titlepage .gap { margin-top: 26px; }
.titlepage .small { font-size: 14pt; margin-top: 26px; }

/* Contents */
.toc { break-after: page; }
.toc h2 { margin-top: 0; }
.toc ol { list-style: none; padding: 0; margin: 0; }
.toc li { padding: 3px 0; text-align: left; margin: 0; }
.toc li.sub { padding-left: 24px; font-size: 10.5pt; }
"""


def find_browser():
    for b in BROWSERS:
        p = b if os.path.isabs(b) else shutil.which(b)
        if p and os.path.exists(p):
            return p
    sys.exit("No Chrome/Edge found to print the PDF.")


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")


def main():
    text = SRC.read_text(encoding="utf-8")

    # Split off the title (first H1) and the lines before the first H2: they become the title page.
    m = re.match(r"\s*# (.+?)\n(.*?)(?=^## )", text, re.S | re.M)
    title, front, body = m.group(1).strip(), m.group(2).strip(), text[m.end():]

    md = markdown.Markdown(extensions=["tables", "fenced_code", "toc", "sane_lists"],
                           extension_configs={"toc": {"slugify": lambda v, sep: slug(v)}})
    body_html = md.convert(body)
    # Group members from the line under the title, e.g. "**Yawar Kamal (2023763)** and ...".
    members = re.findall(r"\*\*([^*(]+?)\s*\((\d+)\)\*\*", front)
    members_html = "".join(f"<p>{html.escape(name.upper())} &ndash; {sid}</p>" for name, sid in members)
    if not members:
        members_html = markdown.markdown(front)

    # Image followed by an italic caption paragraph -> <figure>; lone images also become figures.
    body_html = re.sub(
        r'<p><img alt="([^"]*)" src="([^"]+)" ?/?></p>\s*<p><em>(.*?)</em></p>',
        r'<figure><img alt="\1" src="\2"><figcaption>\3</figcaption></figure>', body_html, flags=re.S)
    body_html = re.sub(
        r'<p><img alt="([^"]*)" src="([^"]+)" ?/?></p>',
        r'<figure><img alt="\1" src="\2"><figcaption>\1</figcaption></figure>', body_html)

    # Make leftover TODO markers stand out so they are not missed before submission.
    hl = lambda s: re.sub(r"<strong>(TODO[^<]*)</strong>", r'<span class="todo">\1</span>', s)
    body_html = hl(body_html)

    # Table of contents from H2/H3.
    toc = []
    for level, ident, label in re.findall(r'<h([23]) id="([^"]+)">(.*?)</h\1>', body_html):
        cls = ' class="sub"' if level == "3" else ""
        toc.append(f'<li{cls}><a href="#{ident}">{label}</a></li>')

    doc = f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<base href="{HERE.as_uri()}/">
<title>{html.escape(title)}</title><style>{CSS}</style></head>
<body>
<section class="titlepage">
  <p class="course">{html.escape(COURSE)} &ndash; {html.escape(REPORT)}</p>
  <p class="title">{html.escape(title)}</p>
  {f'<img src="{LOGO}" alt="">' if LOGO else '<div class="gap"></div>'}
  <p class="bold">{html.escape(FACULTY)}</p>
  {f'<p class="bold">Instructor &ndash; {html.escape(INSTRUCTOR)}</p>' if INSTRUCTOR else ''}
  <div class="gap"></div>
  {members_html}
  <p class="small">{date.today():%d %B %Y}</p>
</section>
<nav class="toc"><h2>Contents</h2><ol>{''.join(toc)}</ol></nav>
<main>{body_html}</main>
</body></html>"""

    with tempfile.TemporaryDirectory() as tmp:
        page = Path(tmp) / "report.html"
        page.write_text(doc, encoding="utf-8")
        cmd = [find_browser(), "--headless=new", "--disable-gpu", "--no-pdf-header-footer",
               f"--user-data-dir={Path(tmp) / 'profile'}",
               f"--print-to-pdf={OUT}", page.as_uri()]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
        if "--keep-html" in sys.argv:
            shutil.copy(page, HERE / "report.html")

    print(f"Wrote {OUT} ({OUT.stat().st_size // 1024} KB)")


if __name__ == "__main__":
    main()
