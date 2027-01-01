#!/usr/bin/env python3
"""Builds the realistic redesign-capture seed SD at /workspace/ttl-mocks/redesign-seed.

Sources (downloaded separately into /workspace/ttl-mocks/redesign-src, not committed):
  - Standard Ebooks sources from github.com/standardebooks/<repo> (master zip). The repo keeps the
    cover as SVG; images/cover.jpg is added as the cover-image so the firmware can make BMP thumbnails.
  - The Tamil book and NotoSansTamil SD fonts from /workspace/ttl-v0204/seed.
Base layout (apps, apps.tsv) comes from /workspace/ttl-v0204/seed.
"""
import html, io, json, pathlib, shutil, sys, zipfile

SRC = pathlib.Path("/workspace/ttl-mocks/redesign-src")
BASE = pathlib.Path("/workspace/ttl-v0204/seed")
OUT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "/workspace/ttl-mocks/redesign-seed")

BOOKS = [  # (repo zip stem, file name on SD)
    ("jane-austen_pride-and-prejudice", "Pride and Prejudice.epub"),
    ("arthur-conan-doyle_the-adventures-of-sherlock-holmes", "The Adventures of Sherlock Holmes.epub"),
    ("mary-shelley_frankenstein", "Frankenstein.epub"),
    ("herman-melville_moby-dick", "Moby-Dick.epub"),
    ("bram-stoker_dracula", "Dracula.epub"),
    ("mark-twain_the-adventures-of-tom-sawyer", "The Adventures of Tom Sawyer.epub"),
    ("h-g-wells_the-time-machine", "The Time Machine.epub"),
    ("charles-dickens_a-christmas-carol", "A Christmas Carol.epub"),
    ("robert-louis-stevenson_treasure-island", "Treasure Island.epub"),
]

def build_book(repo, dest):
    z = zipfile.ZipFile(SRC / f"{repo}.zip")
    root = z.namelist()[0].split("/")[0] + "/"
    cover = z.read(root + "images/cover.jpg")
    with zipfile.ZipFile(dest, "w") as out:
        out.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip")
        for name in z.namelist():
            if not name.startswith(root + "src/") or name.endswith("/"):
                continue
            rel = name[len(root + "src/"):]
            data = z.read(name)
            if rel == "epub/content.opf":
                text = data.decode("utf-8")
                if 'properties="cover-image"' in text and "images/cover.jpg" not in text:
                    text = text.replace('<item href="images/cover.svg" id="cover.svg" media-type="image/svg+xml" properties="cover-image"/>',
                                        '<item href="images/cover.svg" id="cover.svg" media-type="image/svg+xml"/>\n\t\t<item href="images/cover.jpg" id="cover.jpg" media-type="image/jpeg" properties="cover-image"/>')
                    if 'name="cover"' not in text:
                        text = text.replace("</metadata>", '\t<meta name="cover" content="cover.jpg"/>\n\t</metadata>', 1)
                data = text.encode("utf-8")
            out.writestr(rel, data, zipfile.ZIP_DEFLATED)
        out.writestr("epub/images/cover.jpg", cover, zipfile.ZIP_DEFLATED)

def article(path, title, lang, source, paras):
    body = "".join(f"<p>{html.escape(p)}</p>" for p in paras)
    files = {
        "META-INF/container.xml": '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>',
        "OEBPS/content.opf": f'<?xml version="1.0" encoding="UTF-8"?><package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>{html.escape(title)}</dc:title><dc:creator>{html.escape(source)}</dc:creator><dc:language>{lang}</dc:language><dc:identifier id="id">{path.stem}</dc:identifier></metadata><manifest><item id="c1" href="c1.xhtml" media-type="application/xhtml+xml"/><item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/></manifest><spine toc="ncx"><itemref idref="c1"/></spine></package>',
        "OEBPS/toc.ncx": f'<?xml version="1.0"?><ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1"><head/><docTitle><text>{html.escape(title)}</text></docTitle><navMap><navPoint id="n1" playOrder="1"><navLabel><text>{html.escape(title)}</text></navLabel><content src="c1.xhtml"/></navPoint></navMap></ncx>',
        "OEBPS/c1.xhtml": f'<?xml version="1.0" encoding="UTF-8"?><html xmlns="http://www.w3.org/1999/xhtml" lang="{lang}"><head><title>{html.escape(title)}</title></head><body><h1>{html.escape(title)}</h1><p><em>{html.escape(source)}</em></p>{body}</body></html>',
    }
    with zipfile.ZipFile(path, "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip")
        for name, text in files.items():
            z.writestr(name, text, zipfile.ZIP_DEFLATED)

def paras_en(title, source):
    return [
        f"{title}. This report from {source} looks at what changed this week and why it matters to readers following the story.",
        "Officials said the details would be confirmed in the coming days, and analysts expect the effects to be felt well beyond the immediate area.",
        "\"We have been preparing for this for months,\" one person involved said. \"The next step is making sure everyone affected gets clear information.\"",
        "For now, the situation remains fluid. Further updates are expected later this week, and this article will be updated as more is known.",
        "Background: similar developments in earlier years took several weeks to settle, and experts caution against drawing firm conclusions too soon.",
        "Readers who want to follow the story can check back for updates, which will be added here as they are published.",
    ]

def paras_ta(title, source):
    return [
        f"{title}. {source} செய்தியின்படி, இந்த வாரம் நடந்த மாற்றங்களையும் அவற்றின் தாக்கத்தையும் இந்த செய்தி விளக்குகிறது.",
        "அதிகாரிகள் விவரங்கள் விரைவில் உறுதி செய்யப்படும் என்று தெரிவித்துள்ளனர். அடுத்த சில நாட்களில் மேலும் தகவல்கள் வெளியாகும் என எதிர்பார்க்கப்படுகிறது.",
        "இந்த நிகழ்வு தொடர்பான புதிய தகவல்கள் கிடைக்கும்போது இந்த செய்தி புதுப்பிக்கப்படும்.",
    ]

NEWS = {
 "BBC News": ("World", "en", ["Global leaders meet for emergency climate summit in Geneva", "UK inflation falls to lowest level in three years", "Scientists find new deep-sea species off the Pacific coast", "Rail strikes called off after last-minute pay deal", "Heavy rain brings flooding warnings across southern England", "New vaccine trial shows promise against malaria", "Museum returns ancient artefacts to their country of origin", "Electric car sales overtake petrol for the first time"]),
 "Reuters": ("Top", "en", ["Central banks signal patience as growth slows", "Oil prices steady as supply concerns ease", "Chipmakers expand plants to meet AI demand", "Trade talks resume with focus on farm goods", "Airlines report record holiday bookings", "Solar power adds more capacity than any other source", "Shipping firms reroute vessels amid Red Sea delays"]),
 "The Hindu": ("India", "en", ["Tamil Nadu announces new metro line for Chennai", "Monsoon arrives early over Kerala, IMD says", "ISRO sets date for next crew module test", "Cabinet clears funds for rural road upgrades", "India wins thrilling Test series decider", "New education policy review panel submits report", "Bengaluru start-ups draw record funding in December"]),
 "BBC Tamil": ("Top", "ta", ["சென்னையில் இன்று மழை தொடரும் என எதிர்பார்ப்பு", "புதிய மின்னணு புத்தக வாசிப்பு கருவி அறிமுகம்", "தமிழ்நாட்டில் புதிய மெட்ரோ ரயில் திட்டம் அறிவிப்பு", "இந்திய அணி டெஸ்ட் தொடரை வென்றது", "பள்ளிகளுக்கு குளிர்கால விடுமுறை அறிவிப்பு"]),
 "The Guardian": ("World", "en", ["Cities redesign streets to put pedestrians first", "Libraries see surge in visitors as reading clubs grow", "Ocean treaty reaches key number of signatures", "Study links daily walks to better sleep", "Small publishers find new readers through book clubs", "Wind farm off Scotland begins generating power"]),
 "NPR": ("Culture", "en", ["A year of audiobooks: what listeners loved most", "The quiet revival of public reading rooms", "How small-town newspapers are reinventing themselves", "A new translation brings an old epic to life", "Podcast makers turn to long-form storytelling"]),
 "Al Jazeera": ("World", "en", ["Aid convoys reach flood-hit districts after road repairs", "Regional summit ends with agreement on water sharing", "Archaeologists uncover ancient port city", "Farmers turn to drought-resistant crops"]),
 "The Verge": ("Tech", "en", ["E-paper displays get faster refresh and more colours", "A tiny open-source e-reader gains a loyal following", "New USB-C rules take effect for small gadgets", "Open-source fonts project adds more Indian scripts", "Battery life gains come from smarter sleep modes"]),
}

BLOGS = {
 "Wait But Why": ("Tim Urban", ["The AI Revolution: The Road to Superintelligence", "Why Procrastinators Procrastinate", "The Fermi Paradox", "How to Pick a Career (That Actually Fits You)"]),
 "Seth's Blog": ("Seth Godin", ["The long road and the short road", "Enough", "Showing up when it matters", "The trap of perfect"]),
 "Paul Graham": ("Paul Graham", ["How to Do Great Work", "Writes and Write-Nots", "The Best Essay", "Founder Mode"]),
 "Zen Habits": ("Leo Babauta", ["A Simple Morning Practice", "Less Stuff, More Life", "How to Start When You Don't Feel Like It"]),
 "Brain Pickings": ("Maria Popova", ["Ursula K. Le Guin on Being a Man", "The Art of Stillness", "How to Live with Mystery"]),
 "Tamil Kavithai": ("கவிஞர்", ["மழை நாளின் நினைவுகள்", "புத்தகங்களோடு ஒரு மாலை", "ஊருக்குத் திரும்புதல்"]),
}

MAGS = {
 "AI - Dec 26": ("The Batch", ["Small models are getting surprisingly capable", "How retrieval helps language models stay accurate", "AI chips: the race for efficiency"]),
 "Science - Dec 26": ("Quanta Magazine", ["A new map of the brain's wiring", "The mystery of dark matter deepens", "Why birds sing at dawn"]),
 "Design - Dec 26": ("Smashing Magazine", ["Designing for e-ink: contrast, type and calm", "Accessible forms that people actually finish"]),
 "Culture - Nov 26": ("Aeon", ["What reading does to the mind", "The lost art of boredom"]),
 "AI - Nov 26": ("The Batch", ["Open models close the gap", "Evaluating AI agents in the real world"]),
 "Travel - Nov 26": ("Atlas Obscura", ["The world's oldest libraries still open to readers", "Night trains are making a comeback"]),
}

def main():
    if OUT.exists():
        shutil.rmtree(OUT)
    shutil.copytree(BASE, OUT, symlinks=True)
    books = OUT / "TTL/Books"
    shutil.rmtree(books)
    books.mkdir()
    for repo, name in BOOKS:
        build_book(repo, books / name)
    (books / "Tamil").mkdir()
    shutil.copy(BASE / "TTL/Books/Tamil/பொன்னியின் செல்வன்.epub", books / "Tamil/பொன்னியின் செல்வன்.epub")
    shutil.copy(BASE / "TTL/Books/The Cheyne Mystery.epub", books / "The Cheyne Mystery.epub")

    apps = OUT / "TTL/System/Apps"
    # News
    nd = apps / "news"
    shutil.rmtree(nd / "In"); (nd / "In").mkdir()
    shutil.rmtree(nd / "Out"); (nd / "Out").mkdir()
    rows, n = ["#ttl-news-v1"], 0
    for src, (section, lang, heads) in NEWS.items():
        for h in heads:
            n += 1
            aid = f"r{n:03d}"
            rows.append("\t".join([aid, src, section, "12000", h, lang, ""]))
            article(nd / "In" / f"news-{aid}.epub", h, lang, src, paras_ta(h, src) if lang == "ta" else paras_en(h, src))
    (nd / "In" / "feed.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8")

    # Blogs
    bd = apps / "blogs"
    shutil.rmtree(bd / "In"); (bd / "In").mkdir()
    shutil.rmtree(bd / "Out"); (bd / "Out").mkdir()
    rows, n = [], 0
    for blog, (author, posts) in BLOGS.items():
        lang = "ta" if blog == "Tamil Kavithai" else "en"
        for p in posts:
            n += 1
            pid = f"b{n:03d}"
            rows.append("\t".join([pid, blog, author, "Essays", "9000", p, lang, f"2026-12-{28 - n % 20:02d}"]))
            article(bd / "In" / f"blog-{pid}.epub", p, lang, blog, paras_ta(p, blog) if lang == "ta" else paras_en(p, blog))
    (bd / "In" / "blogs.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8")

    # Magazine
    md = apps / "magazine"
    (md / "In").mkdir(exist_ok=True)
    shutil.rmtree(md / "Out"); (md / "Out").mkdir()
    rows, n = [], 0
    for issue, (site, arts) in MAGS.items():
        for a in arts:
            n += 1
            mid = f"m{n:03d}"
            rows.append("\t".join([mid, issue, site, site, "15000", a, "en", f"2026-12-{26 - n % 20:02d}"]))
            article(md / "In" / f"mag-{mid}.epub", a, "en", site, paras_en(a, site))
    (md / "In" / "magazine.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8")

    cp = OUT / ".crosspoint"
    cp.mkdir(exist_ok=True)
    (cp / "recent.json").write_text(json.dumps({"books": [{"path": "/TTL/Books/Pride and Prejudice.epub", "title": "Pride and Prejudice", "author": "Jane Austen", "coverBmpPath": ""}]}, ensure_ascii=False))
    print("seed at", OUT)

main()
