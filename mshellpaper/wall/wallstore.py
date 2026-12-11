#!/usr/bin/env python3
"""Find and download wallpapers for the picker's Discover page. No accounts or API keys.

  wallstore.py search SOURCE PAGE SORT DESTDIR [QUERY]   prints one JSON object {items, more, error}
  wallstore.py get DESTDIR ITEM_JSON                     prints "P <percent>", then "D <path>" or "E <reason>"

SOURCE: wallhaven (stills, SFW only) · live (video loops from Wikimedia Commons) · bing (daily photos)
Only the search words are sent to the services. Everything that comes back is treated as untrusted: https only,
size limits, the file type is read from its first bytes, and file names are built here.
"""
import concurrent.futures as futures
import hashlib, html, json, os, re, sys, time, urllib.parse, urllib.request

AGENT = "mshellpaper/1.0"
THUMBS = os.path.expanduser("~/.cache/macshell/store")
LIMIT = {"image": 40 * 2**20, "video": 300 * 2**20}


def fetch(url, timeout=25):
    if not url.startswith("https://"):
        raise ValueError("only https links are allowed")
    res = urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": AGENT}), timeout=timeout)
    if not res.geturl().startswith("https://"):
        raise ValueError("redirected away from https")
    return res


def fetch_json(url):
    with fetch(url) as res:
        return json.loads(res.read(8 * 2**20))


def kind_of(head):
    """(extension, 'image' | 'video') from the first bytes, or None."""
    if head.startswith(b"\xff\xd8\xff"):
        return "jpg", "image"
    if head.startswith(b"\x89PNG\r\n\x1a\n"):
        return "png", "image"
    if head[:4] == b"RIFF" and head[8:12] == b"WEBP":
        return "webp", "image"
    if head.startswith(b"\x1a\x45\xdf\xa3"):
        return "webm", "video"
    if head[4:8] == b"ftyp":
        brand = head[8:12]
        if brand in (b"avif", b"heic", b"heix", b"mif1"):
            return None
        return ("mov", "video") if brand == b"qt  " else ("mp4", "video")
    return None


def safe_name(text):
    text = re.sub(r"[^\w\- ]+", " ", text, flags=re.UNICODE)
    return re.sub(r"\s+", " ", text).strip()[:80] or "wallpaper"


def plain(text):
    return html.unescape(re.sub(r"<[^>]+>", "", text or "")).strip()[:120]


# ── sources: each returns (items, more) ──
def wallhaven(query, page, sort):
    sorting = {"top": "toplist", "hot": "hot", "new": "date_added", "random": "random"}.get(sort, "toplist")
    if query and sorting == "toplist":
        sorting = "relevance"
    params = {"purity": "100", "categories": "111", "atleast": "1920x1080", "ratios": "landscape",
              "sorting": sorting, "topRange": "1M", "page": page}
    if query:
        params["q"] = query
    data = fetch_json("https://wallhaven.cc/api/v1/search?" + urllib.parse.urlencode(params))
    items = [{"id": "wh-" + d["id"], "name": "wallhaven-" + d["id"], "thumbUrl": d["thumbs"]["large"],
              "url": d["path"], "w": d["dimension_x"], "h": d["dimension_y"], "size": d["file_size"],
              "video": False, "title": d["resolution"], "credit": "Wallhaven", "page": d["url"]} for d in data["data"]]
    return items, data["meta"]["current_page"] < data["meta"]["last_page"]


def live(query, page, sort):
    params = {"action": "query", "format": "json", "generator": "search", "gsrnamespace": "6", "gsrlimit": "40",
              "gsroffset": (int(page) - 1) * 40, "gsrsearch": "filetype:video " + (query or "timelapse nature"),
              "prop": "videoinfo", "viprop": "url|size|mime|derivatives|extmetadata", "viurlwidth": "480"}
    data = fetch_json("https://commons.wikimedia.org/w/api.php?" + urllib.parse.urlencode(params))
    items = []
    for entry in sorted(data.get("query", {}).get("pages", {}).values(), key=lambda p: p.get("index", 0)):
        info = (entry.get("videoinfo") or [{}])[0]
        w, h, dur = info.get("width", 0), info.get("height", 0), info.get("duration", 0)
        # a wallpaper loop: landscape, at least 720p, short enough to prepare and keep
        if not (w >= 1280 and h >= 720 and 1.4 <= w / h <= 2.5 and 3 <= dur <= 90 and info.get("thumburl")):
            continue
        copies = [d for d in info.get("derivatives", []) if 720 <= d.get("height", 0) <= 1080 and "webm" in d.get("type", "")]
        if copies:
            best = max(copies, key=lambda d: d["height"])
            url, size, w, h = best["src"], 0, best.get("width", w), best["height"]
        elif info.get("mime") in ("video/webm", "video/mp4", "video/quicktime") and info.get("size", 0) <= LIMIT["video"]:
            url, size = info["url"], info["size"]
        else:
            continue
        meta = info.get("extmetadata", {})
        title = re.sub(r"^File:|\.\w+$", "", entry["title"])
        who = plain(meta.get("Artist", {}).get("value"))
        licence = plain(meta.get("LicenseShortName", {}).get("value"))
        items.append({"id": "wm-%s" % entry["pageid"], "name": "%s %s" % (safe_name(title), entry["pageid"]),
                      "thumbUrl": info["thumburl"], "url": url, "w": w, "h": h, "size": size, "video": True,
                      "title": "%s · %ds" % (safe_name(title)[:34], round(dur)),
                      "credit": " · ".join(x for x in (who, licence, "Wikimedia Commons") if x),
                      "page": info.get("descriptionurl", "")})
    return items, "continue" in data


def bing(query, page, sort):
    items, seen = [], set()
    for start in (0, 8):
        data = fetch_json("https://www.bing.com/HPImageArchive.aspx?format=js&n=8&mkt=en-US&idx=%d" % start)
        for d in data.get("images", []):
            base = d["urlbase"]
            name = re.sub(r"^.*OHR\.", "", base).split("_")[0]
            if name in seen or (query and query.lower() not in (d.get("title", "") + d.get("copyright", "")).lower()):
                continue
            seen.add(name)
            items.append({"id": "bing-" + safe_name(name), "name": "bing-" + safe_name(name),
                          "thumbUrl": "https://www.bing.com" + base + "_640x360.jpg",
                          "url": "https://www.bing.com" + base + "_UHD.jpg", "w": 3840, "h": 2160, "size": 0,
                          "video": False, "title": plain(d.get("title")), "credit": plain(d.get("copyright")),
                          "page": "https://www.bing.com"})
    return items, False


def thumb(item):
    out = os.path.join(THUMBS, hashlib.md5(item["thumbUrl"].encode()).hexdigest()[:16])
    if not os.path.exists(out):
        with fetch(item["thumbUrl"]) as res:
            body = res.read(4 * 2**20)
        if not kind_of(body[:16]):
            raise ValueError("not a picture")
        with open(out + ".part", "wb") as fh:
            fh.write(body)
        os.replace(out + ".part", out)
    item["thumb"] = out
    return item


def existing(dest, name):
    for ext in ("jpg", "png", "webp", "webm", "mp4", "mov"):
        path = os.path.join(dest, name + "." + ext)
        if os.path.exists(path):
            return path
    return ""


def search(source, page, sort, dest, query=""):
    os.makedirs(THUMBS, exist_ok=True)
    for entry in os.scandir(THUMBS):  # thumbnails are only a week's worth of scratch
        if time.time() - entry.stat().st_mtime > 7 * 86400:
            os.remove(entry.path)
    found, more = {"wallhaven": wallhaven, "live": live, "bing": bing}[source](query.strip(), page, sort)
    with futures.ThreadPoolExecutor(8) as pool:
        jobs = [pool.submit(thumb, item) for item in found]
        items = [job.result() for job in jobs if not job.exception()]
    for item in items:
        item["have"] = existing(dest, item["name"])
    return {"items": items, "more": more, "error": ""}


def get(dest, item):
    url = item["url"]
    # a pasted link has no name of its own
    name = safe_name(item.get("name") or "link-" + hashlib.md5(url.encode()).hexdigest()[:10])
    have = existing(dest, name)
    if have:
        return have
    os.makedirs(dest, exist_ok=True)
    part = os.path.join(dest, "." + name + ".part")
    try:
        with fetch(url, 40) as res:
            head = res.read(64 * 1024)
            kind = kind_of(head[:16])
            if not kind:
                raise ValueError("that link is not a JPG, PNG, WebP, MP4, MOV or WebM file")
            ext, family = kind
            total = int(res.headers.get("Content-Length") or item.get("size") or 0)
            if total > LIMIT[family]:
                raise ValueError("file is too large (%d MB)" % (total // 2**20))
            done, last = 0, -1
            with open(part, "wb") as fh:
                chunk = head
                while chunk:
                    fh.write(chunk)
                    done += len(chunk)
                    if done > LIMIT[family]:
                        raise ValueError("file is too large")
                    percent = min(99, done * 100 // total) if total else 0
                    if percent != last:
                        print("P", percent, flush=True)
                        last = percent
                    chunk = res.read(256 * 1024)
            if total and res.headers.get("Content-Length") and done < total:
                raise ValueError("download was cut off")
        path = os.path.join(dest, name + "." + ext)
        os.replace(part, path)
    finally:
        if os.path.exists(part):
            os.remove(part)
    with open(os.path.join(dest, "CREDITS.txt"), "a") as fh:
        fh.write("%s | %s | %s\n" % (os.path.basename(path), plain(item.get("credit")), item.get("page") or url))
    return path


def main(argv):
    if argv[0] == "search":
        try:
            result = search(*argv[1:])
        except Exception as err:
            result = {"items": [], "more": False, "error": str(err)}
        print(json.dumps(dict(result, key="|".join(argv[1:]))))
    elif argv[0] == "get":
        try:
            print("D", get(argv[1], json.loads(argv[2])), flush=True)
        except Exception as err:
            print("E", str(err).replace("\n", " "), flush=True)


if __name__ == "__main__":
    main(sys.argv[1:])
