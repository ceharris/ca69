#!/usr/bin/env python3
"""The PDF of the user's manual, and a check of its links.

Developer tool, run by the `manual` target (cmake -DCA69_MANUAL=ON),
after `mdbook build` (docs/PLAN.md, "Documentation (milestone 10)").
Python 3 and its standard library only.

    manual-pdf.py check-links HTML_DIR
    manual-pdf.py pdf --summary SUMMARY.md --chrome CHROME
                      --title TITLE --version VERSION HTML_DIR OUT.pdf

check-links checks every page of the built book: each link within the
book must name a file that exists and, with a fragment, an id on that
page. mdBook says nothing about a link to a missing page or heading.

pdf prints mdBook's print.html (the whole book on one page) to a PDF
with headless Chrome, whose --generate-pdf-document-outline makes the
PDF's bookmarks from the headings. print.html gives every chapter's
title an h1, however deep the chapter is, and has no headings for the
parts, so its outline would be flat. This writes a copy in which each
chapter's headings are moved down by its depth in SUMMARY.md, with each
part's title before its first chapter as an h1, and a title page, and
prints that.
"""

import argparse
import html
import os
import re
import subprocess
import sys
import tempfile
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import unquote, urlsplit


# ---- SUMMARY.md ----

class Chapter:
    def __init__(self, title, path, depth, part):
        self.title = title
        self.path = path
        self.depth = depth    # 0 for a chapter at the top of the list
        self.part = part      # the part's title, or None


LINK_RE = re.compile(r'^\[(?P<title>.*)\]\((?P<path>[^)]*)\)\s*$')
ITEM_RE = re.compile(r'^(?P<indent>\s*)[-*]\s+\[(?P<title>.*)\]\((?P<path>[^)]*)\)\s*$')


def read_summary(path):
    """The chapters of SUMMARY.md that mdBook prints, in order.

    Draft chapters (`[Title]()`) aren't printed, so they aren't listed,
    but their children are, at their own depth.
    """
    text = Path(path).read_text(encoding='utf-8')
    text = re.sub(r'<!--.*?-->', '', text, flags=re.S)
    chapters = []
    part = None
    seen_title = False
    seen_item = False
    indents = []          # indentation of each open level of the list
    for lineno, line in enumerate(text.splitlines(), 1):
        if not line.strip() or line.strip() == '---':
            continue
        if line.startswith('#'):
            heading = line.lstrip('#').strip()
            # The first heading, before any chapter, is the summary's
            # own title; the others are parts.
            if not seen_title and not chapters and not seen_item and part is None:
                seen_title = True
                continue
            part = heading
            indents = []
            continue
        m = ITEM_RE.match(line)
        if m:
            seen_item = True
            indent = len(m.group('indent').expandtabs(4))
            while indents and indent < indents[-1]:
                indents.pop()
            if not indents or indent > indents[-1]:
                indents.append(indent)
            depth = len(indents) - 1
            if m.group('path'):
                chapters.append(Chapter(m.group('title'), m.group('path'), depth, part))
            continue
        m = LINK_RE.match(line.strip())
        if m:
            # A prefix chapter, or a suffix chapter after the list:
            # neither is in a part.
            if seen_item:
                part = None
            if m.group('path'):
                chapters.append(Chapter(m.group('title'), m.group('path'), 0, None))
            continue
        sys.exit(f'{path}:{lineno}: not a line manual-pdf.py understands: {line.strip()}')
    return chapters


# ---- The PDF ----

BREAK_RE = re.compile(
    r'<div style="break-before: page; page-break-before: always;"></div>\n?')
HEADING_RE = re.compile(r'<(/?)h([1-6])\b')


def shift_headings(text, by):
    def repl(m):
        return f'<{m.group(1)}h{min(6, int(m.group(2)) + by)}'
    return HEADING_RE.sub(repl, text)


def nest(print_html, chapters, title, version):
    """print.html with nested headings, part titles and a title page."""
    start = print_html.find('<main>')
    end = print_html.find('</main>')
    if start < 0 or end < 0:
        sys.exit('print.html: no <main> element')
    start += len('<main>')
    chunks = BREAK_RE.split(print_html[start:end])
    if len(chunks) != len(chapters):
        sys.exit(f'print.html has {len(chunks)} chapters, but SUMMARY.md lists '
                 f'{len(chapters)}')

    brk = '<div style="break-before: page; page-break-before: always;"></div>\n'
    m = re.search(r'<meta name="description" content="([^"]*)"', print_html)
    subtitle = m.group(1) if m else ''
    out = [
        '\n<div class="manual-title-page">\n'
        f'<p class="manual-title">{html.escape(title)}</p>\n'
        f'<p class="manual-version">Version {html.escape(version)}</p>\n'
        f'<p class="manual-subtitle">{subtitle}</p>\n'
        '</div>\n'
    ]
    part = None
    for chapter, chunk in zip(chapters, chunks):
        if chapter.part is not None and chapter.part != part:
            out.append(brk)
            out.append(f'<h1 class="manual-part">{html.escape(chapter.part)}</h1>\n')
        part = chapter.part
        out.append(brk)
        shift = chapter.depth + (1 if chapter.part is not None else 0)
        out.append(shift_headings(chunk, shift))

    page = print_html[:start] + ''.join(out) + print_html[end:]
    # Print in the light theme, whatever the system's preference, and
    # don't open the print dialog.
    page = re.sub(r'const default_dark_theme = "[^"]*";',
                  'const default_dark_theme = default_light_theme;', page)
    page = page.replace('window.setTimeout(window.print, 100);', '')
    return page


def make_pdf(args):
    html_dir = Path(args.html_dir).resolve()
    out = Path(args.output).resolve()
    chapters = read_summary(args.summary)
    page = nest((html_dir / 'print.html').read_text(encoding='utf-8'),
                chapters, args.title, args.version)
    # The copy goes beside print.html, so that its links to the
    # stylesheets and scripts work, and is removed afterwards: it isn't
    # part of the book.
    nested = html_dir / 'print-nested.html'
    nested.write_text(page, encoding='utf-8')
    try:
        out.unlink(missing_ok=True)
        with tempfile.TemporaryDirectory() as profile:
            cmd = [args.chrome, '--headless', '--disable-gpu', '--no-first-run',
                   '--no-default-browser-check', f'--user-data-dir={profile}',
                   '--no-pdf-header-footer', '--generate-pdf-document-outline',
                   f'--print-to-pdf={out}', nested.as_uri()]
            result = subprocess.run(cmd, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True)
    finally:
        nested.unlink(missing_ok=True)
    if result.returncode != 0 or not out.exists():
        sys.stderr.write(result.stdout)
        sys.exit(f'{args.chrome} failed to write {out}')
    print(f'Wrote {out}')


# ---- Links ----

class PageParser(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.ids = set()
        self.links = []

    def handle_starttag(self, tag, attrs):
        for name, value in attrs:
            if value is None:
                continue
            if name == 'id' or (name == 'name' and tag == 'a'):
                self.ids.add(value)
            elif (name == 'href' and tag in ('a', 'link')) or \
                    (name == 'src' and tag in ('img', 'script')):
                self.links.append((self.getpos()[0], value))


def parse_page(path, cache):
    if path not in cache:
        parser = PageParser()
        parser.feed(path.read_text(encoding='utf-8'))
        parser.close()
        cache[path] = parser
    return cache[path]


def check_links(args):
    root = Path(args.html_dir).resolve()
    cache = {}
    broken = 0
    pages = sorted(root.rglob('*.html'))
    for page in pages:
        for line, link in parse_page(page, cache).links:
            if re.match(r'^[a-z][a-z0-9+.-]*:', link, re.I) or link.startswith('//'):
                continue    # elsewhere on the web
            parts = urlsplit(link)
            if parts.path.startswith('/'):
                target = root / unquote(parts.path).lstrip('/')
            elif parts.path:
                target = page.parent / unquote(parts.path)
            else:
                target = page
            target = Path(os.path.normpath(target))
            if target.is_dir():
                target = target / 'index.html'
            problem = None
            if root not in target.parents and target != root:
                problem = 'outside the book'
            elif not target.is_file():
                problem = 'no such file'
            elif parts.fragment and target.suffix == '.html' and \
                    unquote(parts.fragment) not in parse_page(target, cache).ids:
                problem = f'no id "{unquote(parts.fragment)}" on {target.relative_to(root)}'
            if problem:
                print(f'{page.relative_to(root)}:{line}: broken link "{link}": {problem}',
                      file=sys.stderr)
                broken += 1
    if broken:
        sys.exit(f'{broken} broken link{"s" if broken != 1 else ""}')
    print(f'Checked the links of {len(pages)} pages')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    sub = ap.add_subparsers(dest='command', required=True)

    p = sub.add_parser('check-links', help="check the links of the built book's pages")
    p.add_argument('html_dir', help="mdbook build's output directory")
    p.set_defaults(func=check_links)

    p = sub.add_parser('pdf', help='print the book to a PDF with bookmarks')
    p.add_argument('--summary', required=True, help="the book's SUMMARY.md")
    p.add_argument('--chrome', required=True, help='Chrome or Chromium')
    p.add_argument('--title', required=True, help="the title page's title")
    p.add_argument('--version', required=True, help='the version of the tools')
    p.add_argument('html_dir', help="mdbook build's output directory")
    p.add_argument('output', help='the PDF to write')
    p.set_defaults(func=make_pdf)

    args = ap.parse_args()
    args.func(args)


if __name__ == '__main__':
    main()
