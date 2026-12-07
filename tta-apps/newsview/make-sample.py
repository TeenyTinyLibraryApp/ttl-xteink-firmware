#!/usr/bin/env python3
"""Writes the sample In/ folder for the newsview app: news-index.tsv plus small EPUBs.

  make-sample.py <outdir>   -> <outdir>/In/{news-index.tsv, *.epub}

Two sources, three sections, one Tamil source, 4 pages worth of rows when the screen is small.
Same TSV the built-in News page reads: filename, source, section, title[, lang].
"""
import pathlib, sys, zipfile

ARTICLES = [
    ("tech-01.epub", "Ars Technica", "Tech", "A small kernel patch that quietly saved a lot of battery on laptops", "en"),
    ("tech-02.epub", "Ars Technica", "Tech", "Why e-paper readers keep getting faster without getting brighter", "en"),
    ("tech-03.epub", "Ars Technica", "Science", "Researchers map how migrating birds find the same pond every year", "en"),
    ("tech-04.epub", "Ars Technica", "Science", "A very long headline that should wrap across more than one line on the page so the row height logic is exercised properly", "en"),
    ("bbc-01.epub", "BBC News", "World", "Talks resume after a week of quiet diplomacy", "en"),
    ("bbc-02.epub", "BBC News", "World", "Floods ease as rivers fall across the region", "en"),
    ("bbc-03.epub", "BBC News", "Sport", "Late goal settles a tight match", "en"),
    ("ta-01.epub", "BBC Tamil", "Top", "சென்னையில் இன்று மழை தொடரும் என எதிர்பார்ப்பு", "ta"),
    ("ta-02.epub", "BBC Tamil", "Top", "புதிய மின்னணு புத்தக வாசிப்பு கருவி அறிமுகம்", "ta"),
]

def epub(path, title, lang):
    body = "".join(f"<p>{title} — paragraph {i + 1}. This is sample text for the News view test. "
                   "It only needs to be long enough to turn a page or two on the reader.</p>" for i in range(24))
    files = {
        "META-INF/container.xml": '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>',
        "OEBPS/content.opf": f'<?xml version="1.0" encoding="UTF-8"?><package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>{title}</dc:title><dc:language>{lang}</dc:language><dc:identifier id="id">{path.stem}</dc:identifier></metadata><manifest><item id="c1" href="c1.xhtml" media-type="application/xhtml+xml"/><item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/></manifest><spine toc="ncx"><itemref idref="c1"/></spine></package>',
        "OEBPS/toc.ncx": f'<?xml version="1.0"?><ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1"><head/><docTitle><text>{title}</text></docTitle><navMap><navPoint id="n1" playOrder="1"><navLabel><text>{title}</text></navLabel><content src="c1.xhtml"/></navPoint></navMap></ncx>',
        "OEBPS/c1.xhtml": f'<?xml version="1.0" encoding="UTF-8"?><html xmlns="http://www.w3.org/1999/xhtml"><head><title>{title}</title></head><body><h1>{title}</h1>{body}</body></html>',
    }
    with zipfile.ZipFile(path, "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip")  # stored, first
        for name, text in files.items():
            z.writestr(name, text, zipfile.ZIP_DEFLATED)

out = pathlib.Path(sys.argv[1]) / "In"
out.mkdir(parents=True, exist_ok=True)
lines = []
for filename, source, section, title, lang in ARTICLES:
    epub(out / filename, title, lang)
    lines.append("\t".join((filename, source, section, title, lang)))
(out / "news-index.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8")
print(f"{out}: {len(ARTICLES)} articles")
