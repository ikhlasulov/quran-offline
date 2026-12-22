#!/usr/bin/env python3
"""Normalize raw quran-online.ru HTML into data/suras.json and data/suras/NNN.json.

Usage:
    python3 tools/build_data.py [--only 1,2,3]

Canonical sources:
    - sura metadata / arabic / translit / as-Saadi with footnotes: /{s}/saadi
    - Kuliev / Abu Adel / Ibn Kathir: /{s}:{a}
    - translation descriptions: /search (searchableTranslates)
Cross-checks between sura and ayah pages are written to data/report.json.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
import time
from collections import Counter
from pathlib import Path

from bs4 import BeautifulSoup, NavigableString, Tag

ROOT = Path(__file__).resolve().parent.parent
RAW = ROOT / "raw"
DATA = ROOT / "data"

AYAH_COUNTS = [
    7, 286, 200, 176, 120, 165, 206, 75, 129, 109, 123, 111, 43, 52, 99,
    128, 111, 110, 98, 135, 112, 78, 118, 64, 77, 227, 93, 88, 69, 60, 34,
    30, 73, 54, 45, 83, 182, 88, 75, 85, 54, 53, 89, 59, 37, 35, 38, 29,
    18, 45, 60, 49, 62, 55, 78, 96, 29, 22, 24, 13, 14, 11, 11, 18, 12, 12,
    30, 52, 52, 44, 28, 28, 20, 56, 40, 31, 50, 40, 46, 42, 29, 19, 36, 25,
    22, 17, 19, 26, 30, 20, 15, 21, 11, 8, 8, 19, 5, 8, 8, 11, 11, 8, 3, 9,
    5, 4, 7, 3, 6, 3, 5, 4, 5, 6,
]

HTML_TAG_RE = re.compile(r"</?[a-zA-Z][^>]*>")
WS_RE = re.compile(r"\s+")



_OPEN_BRACKETS = "([{\u00ab\u2039"
_CLOSE_BRACKETS = ")]}\u00bb\u203a"
_MATCH_OPEN = {")": "(", "]": "[", "}": "{", "\u00bb": "\u00ab", "\u203a": "\u2039"}
_MATCH_CLOSE = {"(": ")", "[": "]", "{": "}", "\u00ab": "\u00bb", "\u2039": "\u203a"}


def _bracket_balance_score(line: str, flip_ornate: bool) -> int:
    stack: list[str] = []
    bad = 0
    for ch in line:
        if ch == "\ufd3e":
            ch = ")" if flip_ornate else "("
        elif ch == "\ufd3f":
            ch = "(" if flip_ornate else ")"
        if ch in _OPEN_BRACKETS:
            stack.append(ch)
        elif ch in _CLOSE_BRACKETS:
            if stack and stack[-1] == _MATCH_OPEN[ch]:
                stack.pop()
            else:
                bad += 1
    return bad + len(stack)


def _normalize_bracket_line(line: str) -> str:
    flip = False
    if "\ufd3e" in line or "\ufd3f" in line:
        score_a = _bracket_balance_score(line, False)
        score_b = _bracket_balance_score(line, True)
        if score_b < score_a:
            flip = True
        elif score_a == score_b:
            pos_e = line.find("\ufd3e")
            pos_f = line.find("\ufd3f")
            first_is_e = pos_e >= 0 and (pos_f < 0 or pos_e < pos_f)
            flip = not first_is_e

    mapped: list[str] = []
    for ch in line:
        if ch == "\ufd3e":
            mapped.append(")" if flip else "(")
        elif ch == "\ufd3f":
            mapped.append("(" if flip else ")")
        else:
            mapped.append(ch)
    ascii_line = "".join(mapped)

    stack: list[tuple[str, int]] = []
    keep = [False] * len(ascii_line)
    replaced = list(ascii_line)
    for i, ch in enumerate(ascii_line):
        if ch in _OPEN_BRACKETS:
            stack.append((ch, i))
            continue
        if ch not in _CLOSE_BRACKETS:
            continue
        want = _MATCH_OPEN[ch]
        found = -1
        for k in range(len(stack) - 1, -1, -1):
            if stack[k][0] == want:
                found = k
                break
        if found >= 0:
            opener = stack[found]
            del stack[found:]
            keep[opener[1]] = True
            keep[i] = True
        elif stack:
            opener = stack.pop()
            replaced[i] = _MATCH_CLOSE[opener[0]]
            keep[opener[1]] = True
            keep[i] = True

    clean: list[str] = []
    for i, ch in enumerate(ascii_line):
        if ch in _OPEN_BRACKETS or ch in _CLOSE_BRACKETS:
            if not keep[i]:
                continue
            ch = replaced[i]
        clean.append(ch)
    return "".join(clean)


def normalize_brackets_text(text: str) -> str:
    out: list[str] = []
    start = 0
    while start <= len(text):
        end = start
        while end < len(text) and text[end] not in "\r\n":
            end += 1
        out.append(_normalize_bracket_line(text[start:end]))
        if end >= len(text):
            break
        out.append(text[end])
        start = end + 1
    return "".join(out)

def norm_text(text: str) -> str:
    """Collapse all whitespace (including NBSP) to single spaces and trim."""
    text = text.replace("\xa0", " ").replace("\u200b", "")
    return WS_RE.sub(" ", text).strip()


def inline_text(node: Tag | None) -> str:
    if node is None:
        return ""
    for br in node.find_all("br"):
        br.replace_with(" ")
    return norm_text(node.get_text(""))


def block_text(node: Tag | None) -> str:
    """Plain text preserving paragraph breaks as \\n\\n."""
    if node is None:
        return ""
    for br in node.find_all("br"):
        br.replace_with(" ")
    paragraphs = node.find_all("p")
    if paragraphs:
        blocks = [norm_text(p.get_text("")) for p in paragraphs]
    else:
        blocks = [norm_text(node.get_text(""))]
    return "\n\n".join(b for b in blocks if b)


def parse_descriptions() -> dict[str, dict]:
    path = RAW / "search.html"
    html = path.read_text(encoding="utf-8", errors="replace")
    marker = "searchableTranslates:"
    pos = html.find(marker)
    if pos < 0:
        raise RuntimeError("searchableTranslates not found in raw/search.html")
    pos += len(marker)
    while pos < len(html) and html[pos] in " \t\r\n":
        pos += 1
    try:
        entries, _ = json.JSONDecoder().raw_decode(html, pos)
    except json.JSONDecodeError as e:
        raise RuntimeError(f"cannot parse searchableTranslates: {e}") from e

    result: dict[str, dict] = {}
    for e in entries:
        key = str(e.get("descr", "")).strip()
        if not key:
            continue
        soup = BeautifulSoup(str(e.get("desc", "")), "lxml")
        desc = block_text(soup)
        result[key] = {
            "key": key,
            "title": norm_text(str(e.get("name", key))),
            "description": desc,
        }
    return result


def translation_meta() -> list[dict]:
    site = parse_descriptions()
    authors = {
        "kuliev": "Эльмир Кулиев",
        "abuadel": "Абу Адель",
        "saadi": "Абд ар-Рахман ас-Саади (перевод Эльмира Кулиева)",
        "ibn": "Исмаил ибн Умар ибн Касир",
    }
    titles = {
        "kuliev": "Эльмир Кулиев",
        "abuadel": "Абу Адель",
        "saadi": "Толкование ас-Саади",
        "ibn": "Ибн Касир",
    }
    fallback = {
        "kuliev": "Перевод смыслов Священного Корана на русский язык Эльмира Кулиева.",
        "abuadel": "Перевод смыслов Корана с толкованием Абу Аделя.",
        "saadi": "Толкование Священного Корана шейха Абд ар-Рахмана ас-Саади.",
        "ibn": (
            "Тафсир Ибн Касира («Тафсир аль-Куран аль-Азим») — классическое "
            "толкование Священного Корана, написанное известным учёным "
            "Имадуддином Абу-ль-Фида Исмаилом ибн Умаром ибн Касиром "
            "(ок. 1301–1373).\n\n"
            "Труд опирается на Коран, достоверные хадисы, высказывания "
            "сподвижников и последователей, а также на арабскую филологию."
        ),
    }
    out = []
    for key in ("kuliev", "abuadel", "saadi", "ibn"):
        entry = site.get(key, {})
        out.append({
            "key": key,
            "language": "ru",
            "title": titles[key] or entry.get("title", key),
            "author": authors[key],
            "description": entry.get("description") or fallback[key],
        })
    return out


def get_ayat_blocks(soup: BeautifulSoup) -> dict[str, Tag]:
    blocks: dict[str, Tag] = {}
    for dl in soup.select("dl.dl-horizontal"):
        dt = dl.find("dt")
        dd = dl.find("dd")
        if not dt or not dd:
            continue
        title = norm_text(dt.get_text(" "))
        blocks[title] = dd
    return blocks


def reveal_type(description: str, number: int) -> str:
    lower = description.lower()
    m_idx = lower.find("мекк")
    d_idx = max(lower.find("медин"), lower.find("в медине"))
    if m_idx >= 0 and (d_idx < 0 or m_idx < d_idx):
        return "meccan"
    if d_idx >= 0:
        return "medinan"
    # Fallback classical classification (only used if text has no clue).
    medinan = {2, 3, 4, 5, 8, 9, 13, 22, 24, 33, 47, 48, 49, 55, 57, 58,
               59, 60, 61, 62, 63, 64, 65, 66, 76, 98, 99, 110}
    return "medinan" if number in medinan else "meccan"


def saadi_parts(div_ru: Tag) -> list[dict]:
    """Extract text/footnote parts in order from a sura page ayah."""
    hint_map: dict[str, str] = {}
    for span in div_ru.select("span.hint"):
        hid = span.get("data-id")
        if hid:
            hint_map[str(hid)] = inline_text(span)
    ordered_hints = [
        inline_text(s) for s in div_ru.select("span.hint") if inline_text(s)
    ]
    parts: list[dict] = []
    buf: list[str] = []
    hint_index = 0

    def flush_text():
        nonlocal buf
        if buf:
            # The site occasionally leaves literal inline-footnote brackets
            # around a footnote that contains a nested marker (30:30). They
            # are markup rather than text and must not reach the reader.
            joined = "".join(buf).replace("[[", "").replace("]]", "")
            text = norm_text(joined)
            buf = []
            if text:
                parts.append({"text": text})

    def walk(node: Tag | NavigableString):
        nonlocal hint_index
        if isinstance(node, NavigableString):
            buf.append(str(node))
            return
        if not isinstance(node, Tag):
            return
        classes = node.get("class") or []
        if node.name == "div" and "hints" in classes:
            # Entire hints container is skipped; hints are emitted at <sup>.
            return
        if node.name == "sup":
            sid = str(node.get("data-id", ""))
            hid = ""
            if sid.startswith("sup-"):
                hid = "hint-" + sid[len("sup-"):]
            hint = hint_map.get(hid)
            if hint is None and hint_index < len(ordered_hints):
                hint = ordered_hints[hint_index]
            hint_index += 1
            if hint:
                flush_text()
                parts.append({"hint": hint})
            return
        for child in node.children:
            walk(child)

    walk(div_ru)
    flush_text()
    # Drop empty text parts.
    return [p for p in parts if (p.get("text") or p.get("hint"))]


def parse_sura_file(number: int) -> tuple[dict, dict[int, dict]]:
    path = RAW / "sura" / str(number) / "saadi.html"
    html = path.read_text(encoding="utf-8", errors="replace")
    soup = BeautifulSoup(html, "lxml")

    h1 = soup.select_one("h1")
    name_translit = ""
    name_russian = ""
    if h1:
        span_t = h1.select_one("span.sura-name-translit")
        span_r = h1.select_one("span.sura-name")
        name_translit = norm_text(span_t.get_text(" ")) if span_t else ""
        name_russian = norm_text(span_r.get_text(" ")) if span_r else ""
        if not name_translit or not name_russian:
            text = norm_text(h1.get_text(" "))
            if "|" in text:
                a, b = text.split("|", 1)
                name_translit = name_translit or a.strip()
                name_russian = name_russian or b.strip()

    init_match = re.search(r"Sura\.init\('(\d+)','(\d+)'\)", html)
    declared_count = int(init_match.group(2)) if init_match else AYAH_COUNTS[number - 1]

    desc_el = soup.select_one("p.sura-description")
    description = norm_text(desc_el.get_text(" ")) if desc_el else ""

    ayat_nodes = soup.select("div.ayat[data-num]")
    ayahs: dict[int, dict] = {}
    problems: list[str] = []
    for node in ayat_nodes:
        try:
            n = int(node.get("data-num", "0"))
        except ValueError:
            continue
        ar_el = node.select_one("div.ayat-text-type.arabic span.original-text")
        if ar_el is None:
            ar_el = node.select_one("div.ayat-text-type.arabic")
        translit_el = node.select_one("div.ayat-text-type.translit")
        ru_el = node.select_one("div.ayat-text-type.russian")

        arabic = norm_text(ar_el.get_text("")) if ar_el else ""
        # Inline spans in translit carry spaces intentionally; concatenate raw.
        translit = norm_text(translit_el.get_text("")) if translit_el else ""
        parts = saadi_parts(ru_el) if ru_el else []
        ayahs[n] = {
            "arabic": arabic,
            "translit": translit,
            "saadi_parts": parts,
        }
        if not arabic:
            problems.append(f"{number}:{n}: empty arabic")
        if not translit:
            problems.append(f"{number}:{n}: empty translit")
        if not parts:
            problems.append(f"{number}:{n}: empty saadi")

    expected_numbers = list(range(1, declared_count + 1))
    actual_numbers = sorted(ayahs.keys())
    if actual_numbers != expected_numbers:
        missing = sorted(set(expected_numbers) - set(actual_numbers))
        extra = sorted(set(actual_numbers) - set(expected_numbers))
        problems.append(
            f"sura {number}: ayah numbering mismatch "
            f"(declared={declared_count}, parsed={len(actual_numbers)}, "
            f"missing={missing[:10]}, extra={extra[:10]})"
        )

    meta = {
        "number": number,
        "nameTranslit": name_translit,
        "nameRussian": name_russian,
        "ayahCount": declared_count,
        "revelation": reveal_type(description, number),
        "description": description,
    }
    return meta, ayahs


def parse_ayah_file(s: int, a: int) -> dict:
    path = RAW / "ayah" / f"{s}_{a}.html"
    html = path.read_text(encoding="utf-8", errors="replace")
    soup = BeautifulSoup(html, "lxml")
    blocks = get_ayat_blocks(soup)
    # Titles on the site.
    ar = block_text(blocks.get("Оригинал текст"))
    tr = inline_text(blocks.get("Транслит"))
    kuliev = block_text(blocks.get("Эльмир Кулиев"))
    abuadel = block_text(blocks.get("Абу Адель"))
    saadi_raw = block_text(blocks.get("Толкование ас-Саади"))
    ibn = block_text(blocks.get("Ибн Касир"))
    return {
        "arabic": ar,
        "translit": tr,
        "kuliev": kuliev,
        "abuadel": abuadel,
        "saadi_raw": saadi_raw,
        "ibn": ibn,
    }


def saadi_raw_to_parts(raw: str) -> list[dict]:
    """Parse the ayah-page [[footnote]] representation (used for cross-check)."""
    parts: list[dict] = []
    pos = 0
    while True:
        start = raw.find("[[", pos)
        if start < 0:
            tail = norm_text(raw[pos:])
            if tail:
                parts.append({"text": tail})
            break
        before = norm_text(raw[pos:start])
        if before:
            parts.append({"text": before})
        end = raw.find("]]", start + 2)
        if end < 0:
            hint = norm_text(raw[start + 2:])
            if hint:
                parts.append({"hint": hint})
            break
        hint = norm_text(raw[start + 2:end])
        if hint:
            parts.append({"hint": hint})
        pos = end + 2
    return parts


def compare_saadi(parts: list[dict], raw: str) -> bool:
    # Footnote markers in the sura page sit between the main text and the
    # footnote block, while the ayah page renders them inline as "[[...]]".
    # Ignore whitespace at that join boundary and compare the actual text.
    a = re.sub(r"\s+", "", "".join(p.get("text", "") + p.get("hint", "") for p in parts))
    # The ayah page renders a nested footnote marker as "[text]" while the
    # sura page emits it as an ordinary hint; brackets are markup only.
    b = re.sub(r"\s+", "", raw.replace("[[", "").replace("]]", ""))
    a = a.replace("[", "").replace("]", "")
    b = b.replace("[", "").replace("]", "")
    return a == b


def text_volumes(text: str) -> tuple[int, int]:
    return len(text), len(text.encode("utf-8"))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", help="comma-separated sura numbers (debug)")
    ap.add_argument("--no-strict", action="store_true",
                    help="do not fail on missing raw files")
    args = ap.parse_args()

    only = None
    if args.only:
        only = {int(x) for x in args.only.split(",") if x.strip()}

    DATA.mkdir(parents=True, exist_ok=True)
    (DATA / "suras").mkdir(parents=True, exist_ok=True)

    translations = translation_meta()
    suras_meta: list[dict] = []

    volumes: Counter = Counter()
    utf8_bytes: Counter = Counter()
    empty_fields: Counter = Counter()
    empty_samples: dict[str, list[str]] = {}
    discrepancies: dict[str, list[str]] = {}
    discrepancy_counts: Counter = Counter()
    html_tag_hits: list[str] = []
    problems: list[str] = []
    total_ayahs = 0
    footnote_count = 0
    multiline_fields: Counter = Counter()

    def record_volume(field: str, text: str):
        c, b = text_volumes(text)
        volumes[field] += c
        utf8_bytes[field] += b

    def record_empty(field: str, ref: str):
        empty_fields[field] += 1
        samples = empty_samples.setdefault(field, [])
        if len(samples) < 20:
            samples.append(ref)

    def record_discrepancy(kind: str, ref: str, detail: str = ""):
        discrepancy_counts[kind] += 1
        samples = discrepancies.setdefault(kind, [])
        if len(samples) < 30:
            samples.append(f"{ref}: {detail}" if detail else ref)

    sura_numbers = sorted(only) if only else list(range(1, 115))
    for s in sura_numbers:
        sura_path = RAW / "sura" / str(s) / "saadi.html"
        if not sura_path.exists():
            msg = f"missing raw sura file: {sura_path}"
            if args.no_strict:
                print("WARN:", msg, file=sys.stderr)
                continue
            raise SystemExit(msg)

        meta, sura_ayahs = parse_sura_file(s)
        suras_meta.append(meta)
        if meta["ayahCount"] != AYAH_COUNTS[s - 1]:
            problems.append(
                f"sura {s}: declared ayahCount {meta['ayahCount']} != "
                f"expected {AYAH_COUNTS[s - 1]}"
            )
        if not meta["nameTranslit"] or not meta["nameRussian"]:
            problems.append(f"sura {s}: missing sura names")
        if not meta["description"]:
            record_empty("sura.description", str(s))

        ayah_list: list[dict] = []
        for a in range(1, AYAH_COUNTS[s - 1] + 1):
            ref = f"{s}:{a}"
            sura_data = sura_ayahs.get(a)
            if sura_data is None:
                problems.append(f"sura {s}: ayah {a} missing on sura page")
                sura_data = {"arabic": "", "translit": "", "saadi_parts": []}

            ayah_path = RAW / "ayah" / f"{s}_{a}.html"
            if not ayah_path.exists():
                msg = f"missing raw ayah file: {ayah_path}"
                if args.no_strict:
                    print("WARN:", msg, file=sys.stderr)
                    ayah_data = {"arabic": "", "translit": "", "kuliev": "",
                                 "abuadel": "", "saadi_raw": "", "ibn": ""}
                else:
                    raise SystemExit(msg)
            else:
                ayah_data = parse_ayah_file(s, a)

            arabic = sura_data["arabic"] or ayah_data["arabic"]
            translit = sura_data["translit"] or ayah_data["translit"]
            kuliev = ayah_data["kuliev"]
            abuadel = ayah_data["abuadel"]
            ibn = ayah_data["ibn"]
            saadi_parts = sura_data["saadi_parts"]

            # Cross-checks between sura and ayah pages.
            if ayah_data["arabic"] and arabic != ayah_data["arabic"]:
                record_discrepancy("arabic", ref,
                                   f"sura={arabic[:40]!r} ayah={ayah_data['arabic'][:40]!r}")
            if ayah_data["translit"] and translit != ayah_data["translit"]:
                record_discrepancy("translit", ref,
                                   f"sura={translit[:40]!r} ayah={ayah_data['translit'][:40]!r}")
            if ayah_data["saadi_raw"] and not compare_saadi(saadi_parts, ayah_data["saadi_raw"]):
                record_discrepancy("saadi", ref,
                                   f"sura_parts={len(saadi_parts)} raw_len={len(ayah_data['saadi_raw'])}")

            for field, value in (("arabic", arabic), ("translit", translit),
                                 ("kuliev", kuliev), ("abuadel", abuadel),
                                 ("ibn", ibn)):
                if not value:
                    record_empty(field, ref)
                record_volume(field, value)
                if HTML_TAG_RE.search(value):
                    if len(html_tag_hits) < 30:
                        html_tag_hits.append(f"{ref} {field}: {value[:120]!r}")
                if field in ("kuliev", "abuadel", "ibn") and "\n\n" in value:
                    multiline_fields[field] += 1

            if not saadi_parts:
                record_empty("saadi", ref)
            saadi_text = "".join(p.get("text", "") for p in saadi_parts)
            saadi_hint = "".join(p.get("hint", "") for p in saadi_parts)
            record_volume("saadi_text", saadi_text)
            record_volume("saadi_hint", saadi_hint)
            footnote_count += sum(1 for p in saadi_parts if "hint" in p)
            combined_saadi = saadi_text + " " + saadi_hint
            if HTML_TAG_RE.search(combined_saadi):
                if len(html_tag_hits) < 30:
                    html_tag_hits.append(f"{ref} saadi: {combined_saadi[:120]!r}")

            for part in saadi_parts:
                for key in ("text", "hint"):
                    if key in part:
                        part[key] = normalize_brackets_text(part[key])
            entry = {
                "n": a,
                "arabic": normalize_brackets_text(arabic),
                "translit": translit,
                "kuliev": normalize_brackets_text(kuliev),
                "abuadel": normalize_brackets_text(abuadel),
                "saadi": {"parts": saadi_parts},
                "ibn": normalize_brackets_text(ibn),
            }
            ayah_list.append(entry)
            total_ayahs += 1

        sura_doc = {"number": s, "ayahs": ayah_list}
        out_path = DATA / "suras" / f"{s:03d}.json"
        out_path.write_text(
            json.dumps(sura_doc, ensure_ascii=False, separators=(",", ":")),
            encoding="utf-8",
        )
        print(f"sura {s:3d}: {len(ayah_list):3d} ayahs, "
              f"{meta['nameTranslit']} / {meta['nameRussian']}")

    # Merge with previously written metadata when --only is used.
    meta_path = DATA / "suras.json"
    if only and meta_path.exists():
        try:
            previous = json.loads(meta_path.read_text(encoding="utf-8"))
            by_num = {int(m["number"]): m for m in previous.get("suras", [])}
            for m in suras_meta:
                by_num[int(m["number"])] = m
            suras_meta = [by_num[k] for k in sorted(by_num)]
        except Exception:  # noqa: BLE001
            pass

    suras_doc = {"translations": translations, "suras": suras_meta}
    meta_path.write_text(
        json.dumps(suras_doc, ensure_ascii=False, indent=1),
        encoding="utf-8",
    )

    if total_ayahs != 0 and not only and total_ayahs != 6236:
        problems.append(f"total ayahs {total_ayahs} != 6236")

    report = {
        "generated": time.strftime("%Y-%m-%d %H:%M:%S"),
        "totals": {
            "suras": len(suras_meta),
            "ayahs": total_ayahs,
            "saadi_footnotes": footnote_count,
            "multiline_fields": dict(multiline_fields),
        },
        "volumes_chars": dict(volumes),
        "volumes_utf8_bytes": dict(utf8_bytes),
        "empty_fields": dict(empty_fields),
        "empty_samples": empty_samples,
        "discrepancy_counts": dict(discrepancy_counts),
        "discrepancies": discrepancies,
        "html_tag_hits": html_tag_hits,
        "problems": problems,
    }
    (DATA / "report.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    print("Totals:", json.dumps(report["totals"], ensure_ascii=False))
    print("Empty fields:", json.dumps(dict(empty_fields)))
    print("Discrepancies:", json.dumps(dict(discrepancy_counts)))
    print("HTML tag hits:", len(html_tag_hits))
    print("Problems:", len(problems))
    for p in problems[:20]:
        print("  !", p)
    return 0 if not problems and not empty_fields else 1


if __name__ == "__main__":
    sys.exit(main())
