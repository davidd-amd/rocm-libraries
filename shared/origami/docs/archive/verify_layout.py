#!/usr/bin/env python3
"""Check reader/archive separation and reader HTML links without network access."""

from collections import Counter
from functools import lru_cache
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import unquote, urlsplit
import re

DOCS = Path(__file__).resolve().parents[1]


class Page(HTMLParser):
    def __init__(self, path):
        super().__init__()
        self.ids, self.links = [], []
        self.feed(path.read_text())

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if "id" in attrs:
            self.ids.append(attrs["id"])
        for key in ("href", "src"):
            if key in attrs:
                self.links.append(attrs[key])


@lru_cache(maxsize=None)
def read_page(path):
    return Page(path)


def main():
    allowed = {"README.md", "index.html", ".gitattributes", ".gitignore"}
    reports = list(DOCS.glob("*-2026-*.md"))
    assert len(reports) == 11, "expected eleven reader-facing report pairs"
    for path in reports:
        assert path.with_suffix(".html").is_file(), path
        allowed.update((path.name, path.with_suffix(".html").name))
    assert {p.name for p in DOCS.iterdir() if p.is_file()} == allowed
    count = 0
    for path in DOCS.glob("*.html"):
        page = read_page(path)
        assert all(n == 1 for n in Counter(page.ids).values()), path
        for href in page.links:
            url = urlsplit(href)
            if url.scheme or url.netloc:
                continue
            target = (path.parent / unquote(url.path)).resolve() if url.path else path
            assert target.exists(), (path.name, href)
            if url.fragment and target.suffix == ".html":
                assert unquote(url.fragment) in read_page(target).ids, (path.name, href)
            count += 1
    for path in (DOCS / "README.md", DOCS / "archive/README.md"):
        for href in re.findall(r"\]\(([^)]+)\)", path.read_text()):
            url = urlsplit(href)
            if not url.scheme and url.path:
                assert (path.parent / unquote(url.path)).exists(), (path, href)
    print(f"PASS: eleven report pairs, separate archive, and {count} reader HTML links/assets")


if __name__ == "__main__":
    main()
