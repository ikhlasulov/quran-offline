#include "dialogs.h"

#include "localize.h"
#include "render.h"
#include "resource.h"
#include "util.h"
#include "version.h"

#include <commctrl.h>
#include <richedit.h>

#include <algorithm>
#include <cwchar>

namespace {

void fillCombo(HWND combo, const std::vector<std::wstring> &items,
               int selected) {
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const std::wstring &item : items) {
        SendMessageW(combo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(item.c_str()));
    }
    if (!items.empty()) {
        selected = std::clamp(selected, 0, static_cast<int>(items.size()) - 1);
        SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(selected), 0);
    }
}

bool parseBoundedInt(HWND dlg, int id, int low, int high, int &out) {
    BOOL ok = FALSE;
    UINT value = GetDlgItemInt(dlg, id, &ok, FALSE);
    if (!ok || value < static_cast<UINT>(low)
        || value > static_cast<UINT>(high)) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

void applyDialogIcon(HWND dlg) {
    HINSTANCE instance = reinterpret_cast<HINSTANCE>(
        GetWindowLongPtrW(dlg, GWLP_HINSTANCE));
    HICON large = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
        LR_DEFAULTCOLOR | LR_SHARED));
    HICON small = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR | LR_SHARED));
    if (large) {
        SendMessageW(dlg, WM_SETICON, ICON_BIG,
                     reinterpret_cast<LPARAM>(large));
    }
    if (small) {
        SendMessageW(dlg, WM_SETICON, ICON_SMALL,
                     reinterpret_cast<LPARAM>(small));
    }
}

std::wstring toCrLf(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size() + 16);
    for (wchar_t ch : text) {
        if (ch == L'\r') continue;
        if (ch == L'\n') out += L"\r\n";
        else out.push_back(ch);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Goto ayah dialog

struct GotoContext {
    const DialogHost *host = nullptr;
    int currentSura = 1;
    int currentAyah = 1;
    GotoRequest *result = nullptr;
};

void gotoUpdateRange(HWND dlg, GotoContext *ctx, bool clampValue) {
    HWND combo = GetDlgItem(dlg, IDC_GOTO_SURA);
    int sel = static_cast<int>(SendMessageW(combo, CB_GETCURSEL, 0, 0));
    if (sel < 0) sel = 0;
    int sura = sel + 1;
    const SuraInfo *info = ctx->host->quran
        ? ctx->host->quran->suraInfo(sura)
        : nullptr;
    int maxAyah = info ? info->ayahCount : 1;
    HWND edit = GetDlgItem(dlg, IDC_GOTO_AYAH);
    HWND spin = GetDlgItem(dlg, IDC_GOTO_AYAH_SPIN);
    (void)edit;
    SendMessageW(spin, UDM_SETRANGE32, 1, static_cast<LPARAM>(maxAyah));
    std::wstring hint = tr(L"от 1 до ", L"from 1 to ")
        + std::to_wstring(maxAyah);
    SetDlgItemTextW(dlg, IDC_GOTO_HINT, hint.c_str());
    if (clampValue) {
        BOOL ok = FALSE;
        UINT value = GetDlgItemInt(dlg, IDC_GOTO_AYAH, &ok, FALSE);
        int ayah = ok ? static_cast<int>(value) : 1;
        if (ayah < 1) ayah = 1;
        if (ayah > maxAyah) ayah = maxAyah;
        SetDlgItemInt(dlg, IDC_GOTO_AYAH, static_cast<UINT>(ayah), FALSE);
        SendMessageW(spin, UDM_SETPOS32, 0, static_cast<LPARAM>(ayah));
    }
}

INT_PTR CALLBACK gotoProc(HWND dlg, UINT message, WPARAM wParam,
                          LPARAM lParam) {
    GotoContext *ctx = reinterpret_cast<GotoContext *>(
        GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (message) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<GotoContext *>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(ctx));
        applyDialogIcon(dlg);
        SetWindowTextW(dlg, tr(L"Перейти к аяту", L"Go to Ayah").c_str());
        SetDlgItemTextW(dlg, IDC_GOTO_SURA_LABEL,
                        tr(L"&Сура:", L"&Sura:").c_str());
        SetDlgItemTextW(dlg, IDC_GOTO_AYAH_LABEL,
                        tr(L"&Аят:", L"&Ayah:").c_str());
        SetDlgItemTextW(dlg, IDOK, tr(L"ОК", L"OK").c_str());
        SetDlgItemTextW(dlg, IDCANCEL, tr(L"Отмена", L"Cancel").c_str());
        HWND combo = GetDlgItem(dlg, IDC_GOTO_SURA);
        std::vector<std::wstring> suras;
        if (ctx->host->quran) {
            for (const SuraInfo &info : ctx->host->quran->suras()) {
                std::wstring label = std::to_wstring(info.number) + L". "
                    + wide(info.nameTranslit);
                if (!info.nameRussian.empty()) {
                    label += L" — " + wide(info.nameRussian);
                }
                suras.push_back(label);
            }
        }
        fillCombo(combo, suras, ctx->currentSura - 1);
        HWND edit = GetDlgItem(dlg, IDC_GOTO_AYAH);
        HWND spin = GetDlgItem(dlg, IDC_GOTO_AYAH_SPIN);
        SendMessageW(spin, UDM_SETBUDDY,
                     reinterpret_cast<WPARAM>(edit), 0);
        gotoUpdateRange(dlg, ctx, false);
        SetDlgItemInt(dlg, IDC_GOTO_AYAH,
                      static_cast<UINT>(ctx->currentAyah), FALSE);
        SendMessageW(spin, UDM_SETPOS32, 0,
                     static_cast<LPARAM>(ctx->currentAyah));
        SendMessageW(edit, EM_SETSEL, 0, -1);
        SetFocus(edit);
        return FALSE;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);
        if (id == IDC_GOTO_SURA && code == CBN_SELCHANGE) {
            gotoUpdateRange(dlg, ctx, true);
            return TRUE;
        }
        if (id == IDOK) {
            if (!ctx) return TRUE;
            HWND combo = GetDlgItem(dlg, IDC_GOTO_SURA);
            int sel = static_cast<int>(
                SendMessageW(combo, CB_GETCURSEL, 0, 0));
            if (sel < 0) sel = 0;
            int sura = sel + 1;
            const SuraInfo *info = ctx->host->quran
                ? ctx->host->quran->suraInfo(sura)
                : nullptr;
            int maxAyah = info ? info->ayahCount : 1;
            int ayah = 0;
            if (!parseBoundedInt(dlg, IDC_GOTO_AYAH, 1, maxAyah, ayah)) {
                std::wstring text =
                    tr(L"Укажите номер аята от 1 до ",
                       L"Enter an ayah number from 1 to ")
                    + std::to_wstring(maxAyah) + L".";
                MessageBoxW(dlg, text.c_str(),
                            tr(L"Перейти к аяту", L"Go to Ayah").c_str(),
                            MB_OK | MB_ICONWARNING);
                HWND edit = GetDlgItem(dlg, IDC_GOTO_AYAH);
                SendMessageW(edit, EM_SETSEL, 0, -1);
                SetFocus(edit);
                return TRUE;
            }
            ctx->result->sura = sura;
            ctx->result->ayah = ayah;
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (id == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    case WM_CLOSE:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// Settings dialog

struct SettingsContext {
    const DialogHost *host = nullptr;
    AppSettings draft;
};

void settingsInitSpins(HWND dlg) {
    auto setup = [dlg](int editId, int spinId, int low, int high) {
        HWND edit = GetDlgItem(dlg, editId);
        HWND spin = GetDlgItem(dlg, spinId);
        SendMessageW(spin, UDM_SETBUDDY, reinterpret_cast<WPARAM>(edit), 0);
        SendMessageW(spin, UDM_SETRANGE32, static_cast<WPARAM>(low),
                     static_cast<LPARAM>(high));
    };
    setup(IDC_SET_ARABIC_SIZE, IDC_SET_ARABIC_SPIN, 18, 40);
    setup(IDC_SET_TRANS_SIZE, IDC_SET_TRANS_SPIN, 9, 16);
}

INT_PTR CALLBACK settingsProc(HWND dlg, UINT message, WPARAM wParam,
                              LPARAM lParam) {
    SettingsContext *ctx = reinterpret_cast<SettingsContext *>(
        GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (message) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<SettingsContext *>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(ctx));
        applyDialogIcon(dlg);
        SetWindowTextW(dlg, tr(L"Настройки", L"Settings").c_str());
        SetDlgItemTextW(dlg, IDC_SET_READING_GROUP,
                        tr(L"Чтение", L"Reading").c_str());
        SetDlgItemTextW(
            dlg, IDC_SET_TRANSLATION_LABEL,
            tr(L"Пере&вод по умолчанию:", L"Default &translation:")
                .c_str());
        SetDlgItemTextW(dlg, IDC_SET_LAYERS_LABEL,
                        tr(L"Пока&зывать:", L"&Show:").c_str());
        SetDlgItemTextW(dlg, IDC_SET_SHOW_ARABIC,
                        tr(L"&Арабский", L"&Arabic").c_str());
        SetDlgItemTextW(dlg, IDC_SET_SHOW_TRANSLATION,
                        tr(L"Пе&ревод", L"&Translation").c_str());
        SetDlgItemTextW(dlg, IDC_SET_SHOW_TRANSLIT,
                        tr(L"&Транслитерация", L"Trans&literation").c_str());
        SetDlgItemTextW(
            dlg, IDC_SET_FOOTNOTES,
            tr(L"Показывать &сноски ас-Саади",
               L"Show as-&Saadi footnotes")
                .c_str());
        SetDlgItemTextW(dlg, IDC_SET_LANGUAGE_LABEL,
                        tr(L"&Язык:", L"&Language:").c_str());
        SetDlgItemTextW(dlg, IDC_SET_FONTS_GROUP,
                        tr(L"Шрифты", L"Fonts").c_str());
        SetDlgItemTextW(
            dlg, IDC_SET_ARABIC_SIZE_LABEL,
            tr(L"Размер &арабского текста, пт (18–40):",
               L"&Arabic text size, pt (18–40):")
                .c_str());
        SetDlgItemTextW(
            dlg, IDC_SET_TRANS_SIZE_LABEL,
            tr(L"Размер &текста перевода, пт (9–16):",
               L"Trans&lation text size, pt (9–16):")
                .c_str());
        SetDlgItemTextW(
            dlg, IDC_SET_OPEN_LAST,
            tr(L"&Открывать последнюю сохранённую позицию",
               L"&Reopen last saved position")
                .c_str());
        SetDlgItemTextW(dlg, IDOK, tr(L"ОК", L"OK").c_str());
        SetDlgItemTextW(dlg, IDCANCEL, tr(L"Отмена", L"Cancel").c_str());
        ctx->draft = *ctx->host->settings;
        fillCombo(GetDlgItem(dlg, IDC_SET_LANGUAGE),
                  {L"Русский", L"English"},
                  ctx->draft.language == "en" ? 1 : 0);
        const std::vector<std::string> keys = ctx->host->quran
            ? ctx->host->quran->translationKeyList()
            : QuranData::translationKeys();
        int translationIndex = 0;
        for (size_t i = 0; i < keys.size(); ++i) {
            if (keys[i] == ctx->draft.translation) {
                translationIndex = static_cast<int>(i);
                break;
            }
        }
        fillCombo(GetDlgItem(dlg, IDC_SET_TRANSLATION),
                  translationTitles(*ctx->host->quran), translationIndex);
        CheckDlgButton(dlg, IDC_SET_SHOW_ARABIC,
                       ctx->draft.showArabic ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_SET_SHOW_TRANSLATION,
                       ctx->draft.showTranslation ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_SET_SHOW_TRANSLIT,
                       ctx->draft.showTranslit ? BST_CHECKED : BST_UNCHECKED);
        SetDlgItemInt(dlg, IDC_SET_ARABIC_SIZE,
                      static_cast<UINT>(ctx->draft.arabicSize), FALSE);
        SetDlgItemInt(dlg, IDC_SET_TRANS_SIZE,
                      static_cast<UINT>(ctx->draft.translationSize), FALSE);
        settingsInitSpins(dlg);
        SendMessageW(GetDlgItem(dlg, IDC_SET_ARABIC_SPIN), UDM_SETPOS32, 0,
                     static_cast<LPARAM>(ctx->draft.arabicSize));
        SendMessageW(GetDlgItem(dlg, IDC_SET_TRANS_SPIN), UDM_SETPOS32, 0,
                     static_cast<LPARAM>(ctx->draft.translationSize));
        CheckDlgButton(dlg, IDC_SET_FOOTNOTES,
                       ctx->draft.footnotes ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_SET_OPEN_LAST,
                       ctx->draft.openLastPosition ? BST_CHECKED
                                                   : BST_UNCHECKED);
        return TRUE;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        if (id == IDOK) {
            if (!ctx) return TRUE;
            int arabicSize = 0;
            int transSize = 0;
            const bool arabicOk =
                parseBoundedInt(dlg, IDC_SET_ARABIC_SIZE, 18, 40, arabicSize);
            const bool transOk =
                parseBoundedInt(dlg, IDC_SET_TRANS_SIZE, 9, 16, transSize);
            if (!arabicOk || !transOk) {
                MessageBoxW(
                    dlg,
                    tr(L"Размер арабского текста должен быть от 18 до 40 pt,\n"
                       L"размер текста перевода — от 9 до 16 pt.",
                       L"Arabic text size must be from 18 to 40 pt,\n"
                       L"translation text size must be from 9 to 16 pt.")
                        .c_str(),
                    tr(L"Настройки", L"Settings").c_str(),
                    MB_OK | MB_ICONWARNING);
                HWND focus = GetDlgItem(
                    dlg, arabicOk ? IDC_SET_TRANS_SIZE : IDC_SET_ARABIC_SIZE);
                SendMessageW(focus, EM_SETSEL, 0, -1);
                SetFocus(focus);
                return TRUE;
            }
            int transSel = static_cast<int>(SendMessageW(
                GetDlgItem(dlg, IDC_SET_TRANSLATION), CB_GETCURSEL, 0, 0));
            const std::vector<std::string> keys = ctx->host->quran
                ? ctx->host->quran->translationKeyList()
                : QuranData::translationKeys();
            if (transSel < 0
                || transSel >= static_cast<int>(keys.size())) {
                transSel = 0;
            }
            const bool showArabic =
                IsDlgButtonChecked(dlg, IDC_SET_SHOW_ARABIC) == BST_CHECKED;
            const bool showTranslation =
                IsDlgButtonChecked(dlg, IDC_SET_SHOW_TRANSLATION)
                == BST_CHECKED;
            const bool showTranslit =
                IsDlgButtonChecked(dlg, IDC_SET_SHOW_TRANSLIT) == BST_CHECKED;
            if (!showArabic && !showTranslation && !showTranslit) {
                MessageBoxW(
                    dlg,
                    tr(L"Включите хотя бы один слой отображения: "
                       L"арабский, перевод или транслитерацию.",
                       L"Enable at least one display layer: "
                       L"Arabic, translation, or transliteration.")
                        .c_str(),
                    tr(L"Настройки", L"Settings").c_str(),
                    MB_OK | MB_ICONWARNING);
                if (HWND first = GetDlgItem(dlg, IDC_SET_SHOW_ARABIC)) {
                    SetFocus(first);
                }
                return TRUE;
            }
            const int langSel = static_cast<int>(SendMessageW(
                GetDlgItem(dlg, IDC_SET_LANGUAGE), CB_GETCURSEL, 0, 0));
            AppSettings updated = ctx->draft;
            updated.language = langSel == 1 ? "en" : "ru";
            updated.translation = keys[static_cast<size_t>(transSel)];
            updated.showArabic = showArabic;
            updated.showTranslation = showTranslation;
            updated.showTranslit = showTranslit;
            updated.arabicSize = arabicSize;
            updated.translationSize = transSize;
            updated.footnotes =
                IsDlgButtonChecked(dlg, IDC_SET_FOOTNOTES) == BST_CHECKED;
            updated.openLastPosition =
                IsDlgButtonChecked(dlg, IDC_SET_OPEN_LAST) == BST_CHECKED;
            updated.clamp();
            *ctx->host->settings = updated;
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (id == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    case WM_CLOSE:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// About translations dialog

struct AboutTranslatesContext {
    const DialogHost *host = nullptr;
    HWND textEdit = nullptr;
    HFONT font = nullptr;
};

void setAboutTranslationText(HWND dlg, AboutTranslatesContext *ctx,
                             int index) {
    (void)dlg;
    if (!ctx || !ctx->textEdit || !ctx->host->quran) return;
    const std::vector<TranslationInfo> &translations =
        ctx->host->quran->translations();
    if (index < 0 || index >= static_cast<int>(translations.size())) return;
    const TranslationInfo &info = translations[static_cast<size_t>(index)];
    std::wstring text;
    if (!info.author.empty()) {
        text += wide(info.author);
        text += L"\r\n";
        if (!info.title.empty() && info.title != info.author) {
            text += wide(info.title);
            text += L"\r\n";
        }
        text += L"\r\n";
    } else if (!info.title.empty()) {
        text += wide(info.title);
        text += L"\r\n\r\n";
    }
    text += toCrLf(wide(info.description));
    SetWindowTextW(ctx->textEdit, text.c_str());
    SendMessageW(ctx->textEdit, EM_SETSEL, 0, 0);
    SendMessageW(ctx->textEdit, WM_VSCROLL, SB_TOP, 0);
}

INT_PTR CALLBACK aboutTranslatesProc(HWND dlg, UINT message, WPARAM wParam,
                                     LPARAM lParam) {
    AboutTranslatesContext *ctx = reinterpret_cast<AboutTranslatesContext *>(
        GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (message) {
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
        if (ctx && control == ctx->textEdit) {
            SetBkColor(dc, GetSysColor(COLOR_WINDOW));
            SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
            return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_WINDOW));
        }
        break;
    }
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<AboutTranslatesContext *>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(ctx));
        applyDialogIcon(dlg);
        SetWindowTextW(dlg,
                       tr(L"О переводах", L"About Translations").c_str());
        SetDlgItemTextW(dlg, IDC_ABOUT_TRANS_LABEL,
                        tr(L"&Перевод:", L"&Translation:").c_str());
        SetDlgItemTextW(dlg, IDCANCEL, tr(L"Закрыть", L"Close").c_str());
        ctx->textEdit = GetDlgItem(dlg, IDC_ABOUT_TRANS_TEXT);
        if (ctx->textEdit) {
            LONG_PTR exStyle = GetWindowLongPtrW(ctx->textEdit, GWL_EXSTYLE);
            SetWindowLongPtrW(ctx->textEdit, GWL_EXSTYLE,
                              exStyle | WS_EX_CLIENTEDGE);
            SetWindowPos(ctx->textEdit, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER
                             | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            NONCLIENTMETRICSW metrics{};
            metrics.cbSize = sizeof(metrics);
            if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS,
                                      sizeof(metrics), &metrics, 0)) {
                ctx->font = CreateFontIndirectW(&metrics.lfMessageFont);
            }
            HFONT dlgFont = ctx->font
                ? ctx->font
                : reinterpret_cast<HFONT>(SendMessageW(
                      GetDlgItem(dlg, IDCANCEL), WM_GETFONT, 0, 0));
            if (dlgFont) {
                SendMessageW(ctx->textEdit, WM_SETFONT,
                             reinterpret_cast<WPARAM>(dlgFont), TRUE);
            }
        }
        HWND combo = GetDlgItem(dlg, IDC_ABOUT_TRANS_COMBO);
        fillCombo(combo, translationTitles(*ctx->host->quran), 0);
        setAboutTranslationText(dlg, ctx, 0);
        return TRUE;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);
        if (id == IDC_ABOUT_TRANS_COMBO && code == CBN_SELCHANGE) {
            int sel = static_cast<int>(SendMessageW(
                GetDlgItem(dlg, IDC_ABOUT_TRANS_COMBO), CB_GETCURSEL, 0, 0));
            setAboutTranslationText(dlg, ctx, sel);
            return TRUE;
        }
        if (id == IDOK || id == IDCANCEL || id == IDCLOSE) {
            EndDialog(dlg, id);
            return TRUE;
        }
        break;
    }
    case WM_DESTROY:
        if (ctx && ctx->font) {
            DeleteObject(ctx->font);
            ctx->font = nullptr;
        }
        return FALSE;
    case WM_CLOSE:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// About dialog

struct AboutContext {
    HFONT boldFont = nullptr;
};

INT_PTR CALLBACK aboutProc(HWND dlg, UINT message, WPARAM wParam,
                           LPARAM lParam) {
    AboutContext *ctx = reinterpret_cast<AboutContext *>(
        GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (message) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<AboutContext *>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(ctx));
        applyDialogIcon(dlg);
        if (HWND icon = GetDlgItem(dlg, IDC_ABOUT_ICON)) {
            HINSTANCE instance = reinterpret_cast<HINSTANCE>(
                GetWindowLongPtrW(dlg, GWLP_HINSTANCE));
            HICON appIcon = static_cast<HICON>(LoadImageW(
                instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
                LR_DEFAULTCOLOR | LR_SHARED));
            if (appIcon) {
                SendMessageW(icon, STM_SETICON,
                             reinterpret_cast<WPARAM>(appIcon), 0);
            }
        }
        const std::wstring text =
            tr(L"Версия ", L"Version ") + APP_VERSION + L"\r\n\r\n"
            + tr(L"Офлайн-читалка Священного Корана на русском языке.",
                 L"Offline reader of the Noble Quran in Russian.")
            + L"\r\n\r\n"
            + tr(L"Источник текстов: quran-online.ru — арабский оригинал, "
                 L"транслитерация, переводы Эльмира Кулиева и Абу Аделя, "
                 L"толкование ас-Саади, тафсир Ибн Касира.",
                 L"Text sources: quran-online.ru — Arabic original, "
                 L"transliteration, translations by Elmir Kuliev and "
                 L"Abu Adel, as-Saadi commentary, and Ibn Kathir tafsir.")
            + L"\r\n\r\n"
            + tr(L"Шрифт арабского текста: системный Tahoma.",
                 L"Arabic text font: system Tahoma.")
            + L"\r\n\r\n"
            + tr(L"Программа работает без интернета и не собирает данные.",
                 L"The program works without the Internet and collects no data.");
        SetWindowTextW(
            dlg, tr(L"О программе The Noble Quran",
                    L"About The Noble Quran").c_str());
        SetDlgItemTextW(dlg, IDC_ABOUT_TITLE, L"The Noble Quran");
        SetDlgItemTextW(dlg, IDOK, tr(L"ОК", L"OK").c_str());
        SetDlgItemTextW(dlg, IDC_ABOUT_TEXT, text.c_str());
        HFONT baseFont = reinterpret_cast<HFONT>(SendMessageW(
            GetDlgItem(dlg, IDOK), WM_GETFONT, 0, 0));
        if (baseFont) {
            LOGFONTW log{};
            if (GetObjectW(baseFont, sizeof(log), &log)) {
                log.lfWeight = FW_BOLD;
                ctx->boldFont = CreateFontIndirectW(&log);
                if (ctx->boldFont) {
                    SendMessageW(GetDlgItem(dlg, IDC_ABOUT_TITLE),
                                 WM_SETFONT,
                                 reinterpret_cast<WPARAM>(ctx->boldFont),
                                 TRUE);
                }
            }
        }
        if (HWND ok = GetDlgItem(dlg, IDOK)) SetFocus(ok);
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL
            || LOWORD(wParam) == IDCLOSE) {
            EndDialog(dlg, LOWORD(wParam));
            return TRUE;
        }
        break;
    case WM_DESTROY:
        if (ctx && ctx->boldFont) {
            DeleteObject(ctx->boldFont);
            ctx->boldFont = nullptr;
        }
        return FALSE;
    case WM_CLOSE:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

}  // namespace

std::vector<std::wstring> translationTitles(const QuranData &quran) {
    std::vector<std::wstring> titles;
    const std::vector<TranslationInfo> &translations = quran.translations();
    if (!translations.empty()) {
        for (const TranslationInfo &info : translations) {
            titles.push_back(wide(info.title.empty() ? info.key : info.title));
        }
        return titles;
    }
    return {tr(L"Эльмир Кулиев", L"Elmir Kuliev"),
            tr(L"Абу Адель", L"Abu Adel"),
            tr(L"Толкование ас-Саади", L"As-Saadi Commentary"),
            tr(L"Ибн Касир", L"Ibn Kathir")};
}

bool showGotoDialog(const DialogHost &host, int currentSura, int currentAyah,
                    GotoRequest &out) {
    GotoContext ctx;
    ctx.host = &host;
    ctx.currentSura = std::clamp(currentSura, 1, 114);
    ctx.currentAyah = std::max(1, currentAyah);
    ctx.result = &out;
    return DialogBoxParamW(host.instance, MAKEINTRESOURCEW(IDD_GOTO_AYAH),
                           host.owner, gotoProc,
                           reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

bool showSettingsDialog(const DialogHost &host) {
    if (!host.settings || !host.quran) return false;
    SettingsContext ctx;
    ctx.host = &host;
    return DialogBoxParamW(host.instance, MAKEINTRESOURCEW(IDD_SETTINGS),
                           host.owner, settingsProc,
                           reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

void showAboutTranslatesDialog(const DialogHost &host) {
    if (!host.quran) return;
    AboutTranslatesContext ctx;
    ctx.host = &host;
    DialogBoxParamW(host.instance,
                    MAKEINTRESOURCEW(IDD_ABOUT_TRANSLATES), host.owner,
                    aboutTranslatesProc, reinterpret_cast<LPARAM>(&ctx));
}

void showAboutDialog(const DialogHost &host) {
    AboutContext ctx;
    DialogBoxParamW(host.instance, MAKEINTRESOURCEW(IDD_ABOUT), host.owner,
                    aboutProc, reinterpret_cast<LPARAM>(&ctx));
}
