#!/usr/bin/env python3
"""Download the raw quran-online.ru pages needed by build_data.py.

Usage:
    python3 tools/crawl.py [--ayah-workers 5] [--sura-workers 2]

Raw files are written under raw/ (ignored by git):
    raw/robots.txt
    raw/sitemap.xml
    raw/sitemaps/*.xml.gz
    raw/about-translates.html
    raw/search.html
    raw/sura/<s>/saadi.html          (114 files)
    raw/ayah/<s>_<a>.html            (6236 files)
    raw/crawl-report.json
"""
from __future__ import annotations

import argparse
import gzip
import json
import os
import re
import sys
import threading
import time
import xml.etree.ElementTree as ET
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

import requests
from requests.adapters import HTTPAdapter

BASE = "https://quran-online.ru"
ROOT = Path(__file__).resolve().parent.parent
RAW = ROOT / "raw"

USER_AGENT = (
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/120.0 Safari/537.36"
)

# Fallback ayah counts (used only if the sitemap cannot be read).
AYAH_COUNTS = [
    7, 286, 200, 176, 120, 165, 206, 75, 129, 109, 123, 111, 43, 52, 99,
    128, 111, 110, 98, 135, 112, 78, 118, 64, 77, 227, 93, 88, 69, 60, 34,
    30, 73, 54, 45, 83, 182, 88, 75, 85, 54, 53, 89, 59, 37, 35, 38, 29,
    18, 45, 60, 49, 62, 55, 78, 96, 29, 22, 24, 13, 14, 11, 11, 18, 12, 12,
    30, 52, 52, 44, 28, 28, 20, 56, 40, 31, 50, 40, 46, 42, 29, 19, 36, 25,
    22, 17, 19, 26, 30, 20, 15, 21, 11, 8, 8, 19, 5, 8, 8, 11, 11, 8, 3, 9,
    5, 4, 7, 3, 6, 3, 5, 4, 5, 6,
]

_local = threading.local()
_counter_lock = threading.Lock()
_counters = {
    "downloaded": 0,
    "skipped": 0,
    "failed": 0,
    "retries": 0,
    "ayahs_downloaded": 0,
    "ayas_downloaded": 0,
    "suras_downloaded": 0,
}


def log(*args):
    with _counter_lock:
        print(*args, flush=True)


def session() -> requests.Session:
    s = getattr(_local, "session", None)
    if s is None:
        s = requests.Session()
        adapter = HTTPAdapter(pool_connections=4, pool_maxsize=8)
        s.mount("https://", adapter)
        s.mount("http://", adapter)
        s.headers.update({
            "User-Agent": USER_AGENT,
            "Accept": "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8",
            "Accept-Language": "ru-RU,ru;q=0.9,en;q=0.8",
            "Accept-Encoding": "gzip, deflate",
        })
        _local.session = s
        _local.seq = 0
    return s


def next_cache_buster() -> str:
    s = session()
    _local.seq += 1
    return str(int(time.time() * 1000) * 1000 + _local.seq)


def looks_like_full_page(body: bytes) -> bool:
    head = body[:2048].lstrip().lower()
    return head.startswith(b"<!doctype") or head.startswith(b"<html")


def fetch_ajax(path: str, *, timeout: float, attempts: int = 6) -> bytes:
    """Fetch an ajax fragment, retrying on errors and full-page responses."""
    s = session()
    sep = "&" if "?" in path else "?"
    last_err = None
    for attempt in range(1, attempts + 1):
        url = f"{BASE}{path}{sep}ajaxload=1&_={next_cache_buster()}"
        try:
            r = s.get(
                url,
                headers={
                    "X-Requested-With": "XMLHttpRequest",
                    "Referer": f"{BASE}/",
                },
                timeout=timeout,
            )
            body = r.content
            if r.status_code != 200:
                last_err = f"HTTP {r.status_code}"
            elif not body or looks_like_full_page(body):
                last_err = f"full page or empty (len={len(body)}, x-cache={r.headers.get('x-cache')})"
            else:
                return body
        except Exception as e:  # noqa: BLE001
            last_err = f"{type(e).__name__}: {e}"
        with _counter_lock:
            _counters["retries"] += 1
        if attempt < attempts:
            time.sleep(min(30, 1.5 * attempt + (attempt - 1) ** 2))
    raise RuntimeError(f"{path}: {last_err} after {attempts} attempts")


def valid_existing(path: Path, min_size: int = 200) -> bool:
    try:
        st = path.stat()
        if st.st_size < min_size:
            return False
        with path.open("rb") as f:
            head = f.read(2048).lstrip().lower()
        return not (head.startswith(b"<!doctype") or head.startswith(b"<html"))
    except OSError:
        return False


def write_atomic(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + f".tmp.{os.getpid()}.{threading.get_ident()}")
    tmp.write_bytes(data)
    os.replace(tmp, path)


def plain_get(url: str, dest: Path, timeout: float = 60) -> bool:
    """Download a regular (non-ajax) resource if not already present."""
    if valid_existing(dest, min_size=32):
        with _counter_lock:
            _counters["skipped"] += 1
        return True
    s = session()
    last = None
    for attempt in range(1, 5):
        try:
            r = s.get(url, timeout=timeout)
            if r.status_code == 200 and r.content:
                write_atomic(dest, r.content)
                with _counter_lock:
                    _counters["downloaded"] += 1
                return True
            last = f"HTTP {r.status_code}"
        except Exception as e:  # noqa: BLE001
            last = f"{type(e).__name__}: {e}"
        with _counter_lock:
            _counters["retries"] += 1
        time.sleep(attempt * 2)
    log(f"  !! {url}: {last}")
    return False


def crawl_static() -> dict:
    res = {}
    res["robots"] = plain_get(f"{BASE}/robots.txt", RAW / "robots.txt")
    res["sitemap_index"] = plain_get(f"{BASE}/sitemap.xml", RAW / "sitemap.xml")
    res["about_translates"] = plain_get(
        f"{BASE}/about-translates", RAW / "about-translates.html"
    )
    res["search"] = plain_get(f"{BASE}/search", RAW / "search.html")
    sm_dir = RAW / "sitemaps"
    sm_dir.mkdir(parents=True, exist_ok=True)
    for name in ("sitemap_ayats.xml.gz", "sitemap_sures.xml.gz", "sitemap_pages.xml.gz"):
        res[name] = plain_get(
            f"{BASE}/sitemaps/{name}", sm_dir / name, timeout=60
        )
    return res


def load_ayah_list() -> list[tuple[int, int]]:
    sm = RAW / "sitemaps" / "sitemap_ayats.xml.gz"
    pairs: list[tuple[int, int]] = []
    if sm.exists():
        try:
            xml = gzip.decompress(sm.read_bytes()).decode("utf-8", "replace")
            for m in re.finditer(r"/sitemaps?|quran-online\.ru/(\d+):(\d+)", xml):
                if m.group(1):
                    pairs.append((int(m.group(1)), int(m.group(2))))
            # de-duplicate preserving order
            seen = set()
            uniq = []
            for p in pairs:
                if p not in seen:
                    seen.add(p)
                    uniq.append(p)
            pairs = uniq
        except Exception as e:  # noqa: BLE001
            log(f"  !! cannot parse sitemap_ayats: {e}")
    if len(pairs) != 6236:
        log(f"  !! sitemap gave {len(pairs)} ayahs, using fallback table")
        pairs = [(s, a) for s, n in enumerate(AYAH_COUNTS, 1) for a in range(1, n + 1)]
    return pairs


def crawl_sura(s: int, timeout: float) -> tuple[int, str | None]:
    dest = RAW / "sura" / str(s) / "saadi.html"
    if valid_existing(dest, min_size=500):
        with _counter_lock:
            _counters["skipped"] += 1
        return s, None
    try:
        body = fetch_ajax(f"/{s}/saadi", timeout=timeout)
        if f"data-num=".encode() not in body:
            raise RuntimeError("no ayat found in response")
        write_atomic(dest, body)
        with _counter_lock:
            _counters["downloaded"] += 1
            _counters["suras_downloaded"] += 1
            done = _counters["suras_downloaded"] + _counters["skipped"]
        return s, None
    except Exception as e:  # noqa: BLE001
        with _counter_lock:
            _counters["failed"] += 1
        return s, str(e)


def crawl_ayah(pair: tuple[int, int], timeout: float) -> tuple[tuple[int, int], str | None]:
    s, a = pair
    dest = RAW / "ayah" / f"{s}_{a}.html"
    if valid_existing(dest, min_size=500):
        with _counter_lock:
            _counters["skipped"] += 1
        return pair, None
    try:
        body = fetch_ajax(f"/{s}:{a}", timeout=timeout)
        if b"dl-horizontal" not in body and b"ayat" not in body:
            raise RuntimeError("no ayah data in response")
        write_atomic(dest, body)
        with _counter_lock:
            _counters["downloaded"] += 1
            _counters["ayahs_downloaded"] += 1
        return pair, None
    except Exception as e:  # noqa: BLE001
        with _counter_lock:
            _counters["failed"] += 1
        return pair, str(e)


def write_report(started: float, errors: dict, static_res: dict, total_ayahs: int,
                 total_suras: int, finished: bool) -> None:
    report = {
        "base": BASE,
        "started": started,
        "updated": time.time(),
        "elapsed_seconds": round(time.time() - started, 1),
        "finished": finished,
        "static": static_res,
        "totals": {
            "suras": total_suras,
            "ayahs": total_ayahs,
            **{k: _counters[k] for k in ("downloaded", "skipped", "failed", "retries",
                                         "suras_downloaded", "ayahs_downloaded")},
        },
        "errors": {f"{k[0]}:{k[1]}" if isinstance(k, tuple) else str(k): v
                   for k, v in errors.items()},
    }
    write_atomic(RAW / "crawl-report.json",
                 json.dumps(report, ensure_ascii=False, indent=2).encode("utf-8"))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--ayah-workers", type=int, default=5)
    ap.add_argument("--sura-workers", type=int, default=2)
    ap.add_argument("--ayah-timeout", type=float, default=60)
    ap.add_argument("--sura-timeout", type=float, default=120)
    args = ap.parse_args()

    RAW.mkdir(parents=True, exist_ok=True)
    started = time.time()
    errors: dict = {}

    log("== static resources ==")
    static_res = crawl_static()
    log("static:", static_res)

    pairs = load_ayah_list()
    log(f"== ayahs: {len(pairs)} ==")

    done = 0

    def report_progress(label: str):
        nonlocal done
        done += 1
        if done % 100 == 0 or done == len(pairs):
            log(f"[ayah {done}/{len(pairs)}] downloaded={_counters['downloaded']} "
                f"skipped={_counters['skipped']} failed={_counters['failed']} "
                f"retries={_counters['retries']} t={time.time()-started:.0f}s")
            write_report(started, errors, static_res, len(pairs), 114, False)

    log("== suras + ayahs (concurrent queues) ==")
    sura_done = 0

    def report_sura(s: int):
        nonlocal sura_done
        sura_done += 1
        if sura_done % 10 == 0 or sura_done == 114:
            log(f"[sura {sura_done}/114] downloaded={_counters['suras_downloaded']} "
                f"failed={_counters['failed']} t={time.time()-started:.0f}s")
            write_report(started, errors, static_res, len(pairs), 114, False)

    with ThreadPoolExecutor(max_workers=args.sura_workers) as sura_ex, \
            ThreadPoolExecutor(max_workers=args.ayah_workers) as ayah_ex:
        sura_futs = {sura_ex.submit(crawl_sura, s, args.sura_timeout): s
                     for s in range(1, 115)}
        ayah_futs = [ayah_ex.submit(crawl_ayah, p, args.ayah_timeout)
                     for p in pairs]
        for fut in as_completed(list(sura_futs.keys()) + ayah_futs):
            if fut in sura_futs:
                s, err = fut.result()
                if err:
                    errors[("sura", s)] = err
                    log(f"  !! sura {s}: {err}")
                report_sura(s)
            else:
                p, err = fut.result()
                if err:
                    errors[p] = err
                    log(f"  !! ayah {p[0]}:{p[1]}: {err}")
                report_progress("ayah")

    write_report(started, errors, static_res, len(pairs), 114, True)
    log(f"Done in {time.time()-started:.0f}s; errors={len(errors)}; "
        f"report: {RAW / 'crawl-report.json'}")
    return 0 if not errors else 1


if __name__ == "__main__":
    sys.exit(main())
