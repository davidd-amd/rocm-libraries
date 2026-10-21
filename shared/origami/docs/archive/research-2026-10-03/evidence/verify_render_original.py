import json, re, sys
from html.parser import HTMLParser
from pathlib import Path

D = Path("/home/davdixon/projects/rocm-libraries/shared/origami/docs")
html = (D / "origami-research-2026-10-03.html").read_text()

class P(HTMLParser):
    def __init__(self):
        super().__init__(); self.buf = []; self.hrefs = []; self.skip = 0
    def handle_starttag(self, t, a):
        if t in ("style", "script"): self.skip += 1
        if t == "a": self.hrefs.append(dict(a).get("href", ""))
        if t in ("p", "li", "br", "div", "h1", "h2", "h3", "h4", "blockquote", "summary"): self.buf.append(" ")
    def handle_endtag(self, t):
        if t in ("style", "script"): self.skip -= 1
        if t in ("p", "li", "div", "h1", "h2", "h3", "h4", "blockquote", "summary"): self.buf.append(" ")
    def handle_data(self, d):
        if not self.skip: self.buf.append(d)

p = P(); p.feed(html)
TR = str.maketrans({"‘": "'", "’": "'", "“": '"', "”": '"', "–": "--", "—": "---", " ": " "})
def norm(s):
    s = s.translate(TR).replace("…", "...")
    return re.sub(r"\s+", " ", s).strip()
MARK = re.compile(r"^\s*(?:(?:[-+*]|\(?\d+[.)]|\(?(?:[a-zA-Z]|[ivxlcIVXLC]{1,5})[.)])\s+)+")
def src_norm(s):
    return norm(" ".join(MARK.sub("", line) for line in (s or "").split("\n"))).replace("`", "")
TEXT = norm("".join(p.buf))

r = json.loads((D / "research-2026-10-03/divergent-v2-results.json").read_text())
ev = json.loads((D / "research-2026-10-03/deep-research-results.json").read_text())["Synthesize"][0]["result"]
items = []
for f in r["families"]:
    for t in f["shortlist"].get("competing", []):
        items += [("tension", t["tension"]), ("decide", t["what_would_decide"]), *[("side", x) for x in t["sides"]]]
    for it in f["cards"]:
        c, v = it["card"], it["verify"]
        for k in ("title", "mechanism", "need", "published_results", "extrapolation", "assumptions", "limitations",
                  "negative_results", "experiment", "transfers", "new_research", "maturity"):
            items.append((f"{c['id']}.{k}", c[k]))
        for s in c["sources"]:
            items += [(f"{c['id']}.src.title", s["title"]), (f"{c['id']}.src.supports", s["supports"])]
        items += [(f"{c['id']}.corr", v["corrections"]), (f"{c['id']}.label", v.get("labeling_issue"))]
        items += [(f"{c['id']}.check", k["note"]) for k in v["source_checks"]]
    for n in (f.get("negatives") or {}).get("negative_results", []):
        items += [("neg.finding", n["finding"]), ("neg.lesson", n["lesson"])]
C = r["combined"]
for x in C["combinations"]:
    items += [(f"comb.{k}", x[k]) for k in ("title", "mechanism", "why_together", "risks", "experiment")]
for t in C["tensions"]:
    items += [("xt.tension", t["tension"]), ("xt.decide", t["evidence_that_would_decide"]), *[("xt.pos", q) for q in t["positions"]]]
for q in C["questions"]:
    items += [(f"q.{k}", q[k]) for k in ("question", "why_it_matters", "ask")]
items += [("gap", g) for g in C["gaps"]] + [("ev.summary", ev["summary"])] + [("ev.claim", f["claim"]) for f in ev["findings"]]

fails = []
for label, s in items:
    if not (s or "").strip(): continue
    n = src_norm(s)
    if n not in TEXT:
        lo, hi = 0, len(n)
        while lo < hi:
            mid = (lo + hi + 1) // 2
            if n[:mid] in TEXT: lo = mid
            else: hi = mid - 1
        fails.append((label, lo, len(n), n[max(0, lo - 40):lo + 60]))
print(f"checked {sum(1 for _, s in items if (s or '').strip())} strings, {len(fails)} not found verbatim")
for f in fails[:25]: print(f)

urls = set()
for f in r["families"]:
    for it in f["cards"]:
        urls |= {s["url"].strip() for s in it["card"]["sources"]} | {k["url"].strip() for k in it["verify"]["source_checks"]}
http = [u for u in urls if re.match(r"https?://\S+$", u)]
from urllib.parse import unquote
H = {unquote(h) for h in p.hrefs}
miss = [u for u in http if unquote(u) not in H]
print(f"http urls {len(http)}, missing as href {len(miss)}", miss[:5])
nonhttp = [u for u in urls if u not in http]
print(f"non-http locations {len(nonhttp)}, missing from text {sum(1 for u in nonhttp if norm(u) not in TEXT)}")

print("---- divergence detail")
for label, lo, ln, ctx in fails[:8]:
    s = dict((l, x) for l, x in items)[label]
    n = src_norm(s)
    i = TEXT.find(n[:lo])
    print(label, "\n  SRC :", repr(n[lo-10:lo+50]), "\n  HTML:", repr(TEXT[i+lo-10:i+lo+50]))
    raw = s
    k = raw.find(n[lo:lo+15].split(" ")[0]) if n[lo:lo+15] else -1
    print("  RAW :", repr(raw[max(0,k-30):k+40]))
