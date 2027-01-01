purposes = {
"home":"Home screen: Continue Reading cover card (Pride and Prejudice) plus app/menu rows or grid.",
"library-recent":"Library, Recent tab: recently opened books.",
"library-title":"Library, Title tab: books sorted by title, with Tamil title rendered.",
"library-page2-dots":"Library scrolled further down; vertical page dots on the left edge show the list position; counter 'n/11 books'.",
"library-search":"Library search with on-screen keyboard.",
"reader-page":"Book reader page (Pride and Prejudice).",
"reader-menu":"Reader menu (list style) opened while reading.",
"reader-toolbar":"Reader toolbar overlay (progress slider, chapter/text/more buttons) opened by a centre tap.",
"browse-files":"Browse Files: /TTL/Books folder with EPUB files and the Tamil folder.",
"settings":"Settings main list (System, Display, Reader, Controls, Library, Connectivity).",
"text-settings":"Settings > Reader: Text Settings, Manage Fonts, orientation, images, reader menu style, status bar.",
"ttl":"Teeny Tiny Library page: device card, Sync, Firmware, Apps, Account.",
"ttl-sync":"TTL > Sync sub-page: One Sync, Sync on sleep, Upload system files.",
"ttl-firmware":"TTL > Firmware sub-page: Check Firmware Update, Rollback Firmware.",
"ttl-apps":"TTL > Apps sub-page: installed apps, check app updates, home screen widgets.",
"ttl-account":"TTL > Account sub-page: pairing and server.",
"firmware-check":"Firmware check result: Up to date, TTL 0.20.6.",
"rollback-list":"Rollback Firmware: list of earlier versions to install.",
"pairing-code":"Pairing code screen with the code to enter at teenytinylibrary.app/pair.",
"news-home":"News app home: sources list and Sync now.",
"news-article-list":"News: article list of one source (BBC News).",
"news-article":"News article reading view.",
"blogs-home":"Blogs app home: sources list and Sync now.",
"blogs-list":"Blogs: post list of one source (Wait But Why).",
"blog-article":"Blog article reading view.",
"magazine-home":"Magazine app home: issues/sections (AI - Dec 26, Science, Design...).",
"magazine-list":"Magazine: article list of one issue (AI - Dec 26).",
"magazine-article":"Magazine article reading view.",
"sync-wifi-connecting":"Sync: connecting to saved Wi-Fi.",
"syncing-progress":"Sync progress popup (Syncing).",
"sync-download-progress":"Sync: book download progress bar at 100%.",
"sync-new-books":"Sync result: New books list (Alice's Adventures in Wonderland).",
"sync-failed":"Sync failed screen (device not paired: 'Failed - Pair with code').",
}
links={"x4":"https://cursor.com/canvas/store-f8ba7d8f-079e-4a8b-a891-7dd42c377026/64ef0335-ac58-4194-9e42-7dabc6c1b79b",
"pro":"https://cursor.com/canvas/store-f8ba7d8f-079e-4a8b-a891-7dd42c377026/af9e056d-92af-493f-9bf4-2992aeb9898d"}
import glob,os
for dev,label in (("x4","Xteink X4"),("pro","Xteink X4 Pro")):
    d=f"/workspace/ttl-mocks/redesign-{dev}"
    files=sorted(os.path.basename(f) for f in glob.glob(d+"/[0-9]*.png"))
    L=[f"# TTL firmware v0.20.6 simulator screenshots: {label}","",
       f"{len(files)} screens, 480x800 PNG, in navigation order, captured from the TTL firmware simulator with realistic sample content (Standard Ebooks books with covers, a Tamil book, News/Blogs/Magazine sources).","",
       f"Button and touch behaviour for every screen is documented in the {label} navigation Page: {links[dev]}","",
       "Overview of all screens: contact-sheet.png. Device limits for design: CONSTRAINTS.md.",""]
    for f in files:
        L.append(f"- {f}: {purposes.get(f[3:-4],'')}")
    L+=["","Notes:",
        "- Library page indicator: the page position is shown as small vertical dots on the left edge of the list plus the 'n/11 books' counter.",
        "- Account sub-page is shown in the unpaired state (Pairing: Pair with code); the TTL page itself is shown paired.",
        "- Sync screens were produced against a local mock server; the failed screen is the unpaired case.",
        "- Rollback list uses the simulator rollback fixture with earlier versions v0.20.5, v0.20.4, v0.20.2 and v0.2.0."]
    if dev=="x4":
        L.append("- Input: physical buttons only (no touch).")
    else:
        L.append("- Input: touch (tap, swipe), Home key and side keys. The Pro reader uses a bottom toolbar overlay instead of the X4 list menu.")
    open(d+"/README.md","w").write("\n".join(L)+"\n")

common = """## Display
- 480x800 portrait e-ink panel.
- 1-bit black and white only. Grey is possible only by dithering (dot patterns).
- Full refresh is slow (visible flash, about 1 s) and clears ghosting; partial refresh is faster but leaves ghosting, so a full refresh is needed every so often.
- No animation: no transitions, fades or smooth scrolling. Every change is a redraw.

## Rendering and assets
- Own C++ renderer. No web engine, no HTML/CSS; layouts are drawn with text, lines, rectangles and small icons.
- Built-in NotoSans UI fonts at a few fixed sizes, plus NotoSansTamil loaded from the SD card when Tamil text is shown.
- Icons are small 1-bit bitmaps.
- Book covers are cached 1-bit BMP thumbnails on the SD card.
- Avoid full-screen bitmaps or large images held in RAM. Prefer text, small icons and simple shapes.
- Design must stay functional: clear focus/selection, readable text sizes, consistent rows and icons, no wasted space.
"""
x4 = "# Device constraints: Xteink X4\n\n" + common + """
## Hardware
- ESP32-C3, 320 KB RAM. Static usage about 57.5 KB; free heap about 130-145 KB; largest free block about 86-102 KB.
- Physical buttons only, no touch:
  - 4 front buttons: Back, Select, Left/Up, Right/Down. Their meaning is shown by the on-screen button hints at the bottom.
  - Side Up/Down buttons (short press = item, long press = page in lists).
  - Power button.
- Every screen must be fully usable with these buttons; keep the bottom hint bar in mind.
"""
pro = "# Device constraints: Xteink X4 Pro\n\n" + common + """
## Hardware
- ESP32-S3 with 8 MB PSRAM (much more memory headroom than the X4, but the same 1-bit e-ink display rules apply).
- Capacitive touch: tap to select, swipe to scroll/turn pages, header back arrow.
- Home key: tap = Back, long press = Home, double press = frontlight toggle.
- Side keys (Up/Down, Power).
- Screens can use touch targets, but list rows should stay large enough to tap accurately.
"""
open("/workspace/ttl-mocks/redesign-x4/CONSTRAINTS.md","w").write(x4)
open("/workspace/ttl-mocks/redesign-pro/CONSTRAINTS.md","w").write(pro)
