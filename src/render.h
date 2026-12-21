#pragma once

#include <string>
#include <utility>
#include <vector>

#include "quran.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

enum class RunKind {
    Number,
    Arabic,
    TranslitGray,
    TranslitNormal,
    Translation,
    Footnote,
};

enum class ParagraphKind {
    Number,
    Arabic,
    ArabicWrap,
    Translit,
    Translation,
    Footnote,
};

struct FormatRun {
    int start = 0;
    int end = 0;
    RunKind kind = RunKind::Translation;
};

struct ParagraphRange {
    int start = 0;
    int end = 0;
    ParagraphKind kind = ParagraphKind::Translation;
    bool lastInAyah = false;
};

struct AyahRange {
    int number = 0;
    int start = 0;
    int end = 0;
};

struct RenderOptions {
    std::string translationKey = "kuliev";
    bool showArabic = true;
    bool showTranslation = true;
    bool showTranslit = true;
    int arabicSize = 28;
    int translationSize = 11;
    int wrapWidth = 0;
    bool footnotes = true;
    std::wstring systemFace = L"Segoe UI";
    std::wstring arabicFace = L"Tahoma";
};

struct RenderDocument {
    std::wstring text;
    std::vector<FormatRun> runs;
    std::vector<ParagraphRange> paragraphs;
    std::vector<AyahRange> ayahs;

    const AyahRange *rangeForAyah(int number) const;
    int ayahAtPosition(int position) const;
};

// Loads Msftedit.dll (RICHEDIT50W) with fallback to Riched20.dll
// (RichEdit20W). The returned class name stays valid for the process lifetime.
bool loadRichEditLibrary();
const wchar_t *richEditClassName();

// Replaces characters that Tahoma cannot render with readable text.
std::wstring sanitizeDisplayText(const std::wstring &text);
// Cleans Latin transliteration: omits Quranic pause marks and normalizes
// spacing so no Arabic characters appear in the transliteration line.
std::wstring sanitizeTranslitText(const std::wstring &text);

RenderDocument buildRenderDocument(const Sura &sura, const RenderOptions &options);
void applyDocumentToRichEdit(HWND richEdit, const RenderDocument &doc,
                             const RenderOptions &options);
// Appends a chunk render document (with offsets starting at zero) to an
// already accumulated document and to the existing RichEdit control.
void appendRenderDocument(RenderDocument &doc, const RenderDocument &chunk);
void appendDocumentToRichEdit(HWND richEdit, const RenderDocument &doc,
                              const RenderOptions &options, int offset);

// Centers the ayah block vertically in the visible RichEdit area.
void scrollToAyah(HWND richEdit, const RenderDocument &doc, int ayah);
// Collapses the caret at the start of the ayah and centers it.
void focusAyah(HWND richEdit, const RenderDocument &doc, int ayah);
// Selects the whole ayah block (system highlight colours) and centers it.
void highlightAyahBlock(HWND richEdit, const RenderDocument &doc, int ayah);

std::vector<std::pair<int, int>> findQueryRangesWide(
    const std::wstring &text, int start, int end,
    const std::vector<std::wstring> &words);
// Colours query matches inside the ayah and centers the ayah.
void highlightQuery(HWND richEdit, const RenderDocument &doc, int ayah,
                    const std::vector<std::wstring> &words);
