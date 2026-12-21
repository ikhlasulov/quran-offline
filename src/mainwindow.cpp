#include "mainwindow.h"

#include "data_ids.h"
#include "resource.h"
#include "util.h"

#include <commctrl.h>
#include <richedit.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif

namespace {

const wchar_t *const kWindowTitle = L"Священный Коран";
const UINT kLazyLoadMessage = WM_APP + 41;
const UINT kSearchDoneMessage = WM_APP + 42;
const UINT kSearchProgressMessage = WM_APP + 43;

const wchar_t *const kSearchHelpText =
    L"Несколько слов через пробел — найдутся все, в любом порядке.\r\n"
    L"Регистр и ё/е не важны. Часть слова тоже подойдёт: "
    L"«милосерд» найдёт «Милосердного».";
const wchar_t *const kSearchExamples[3] = {L"милосерд", L"прощение",
                                           L"Аллах"};

std::wstring controlText(HWND control) {
    if (!control) return {};
    int length = GetWindowTextLengthW(control);
    if (length <= 0) return {};
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(control, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

void setControlText(HWND control, const std::wstring &text) {
    if (!control) return;
    if (controlText(control) == text) return;
    SetWindowTextW(control, text.c_str());
}

void setButtonChecked(HWND control, bool checked) {
    if (!control) return;
    SendMessageW(control, BM_SETCHECK,
                 checked ? BST_CHECKED : BST_UNCHECKED, 0);
}

std::wstring layerSummary(bool arabic, bool translation, bool translit) {
    std::wstring summary;
    auto add = [&summary](const wchar_t *label) {
        if (!summary.empty()) summary += L", ";
        summary += label;
    };
    if (arabic) add(L"арабский");
    if (translation) add(L"перевод");
    if (translit) add(L"транслитерация");
    return summary;
}

int measureTextWidth(HDC dc, HFONT font, const std::wstring &text) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()),
                          &size);
    SelectObject(dc, oldFont);
    return size.cx;
}

int measureFontHeight(HDC dc, HFONT font) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, oldFont);
    return metrics.tmHeight;
}

int measureWrappedHeight(HDC dc, HFONT font, const std::wstring &text,
                         int width) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    RECT rc{0, 0, std::max(1, width), 0};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rc,
              DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, oldFont);
    return std::max(1, static_cast<int>(rc.bottom - rc.top));
}

void addListColumn(HWND list, int index, const wchar_t *title, int width) {
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
    column.pszText = const_cast<wchar_t *>(title);
    column.cx = width;
    column.fmt = LVCFMT_LEFT;
    column.iSubItem = index;
    ListView_InsertColumn(list, index, &column);
}

void addListRow(HWND list, int row, const std::vector<std::wstring> &values) {
    if (!list || values.empty()) return;
    LVITEMW item{};
    item.mask = LVIF_TEXT;
    item.iItem = row;
    item.iSubItem = 0;
    item.pszText = const_cast<wchar_t *>(values[0].c_str());
    ListView_InsertItem(list, &item);
    for (size_t i = 1; i < values.size(); ++i) {
        ListView_SetItemText(list, row, static_cast<int>(i),
                             const_cast<wchar_t *>(values[i].c_str()));
    }
}

std::wstring ayahWord(int count) {
    const int mod100 = count % 100;
    const int mod10 = count % 10;
    if (mod100 >= 11 && mod100 <= 14) return L"аятов";
    if (mod10 == 1) return L"аят";
    if (mod10 >= 2 && mod10 <= 4) return L"аята";
    return L"аятов";
}

// Posts a BN_CLICKED notification for refData when Enter is pressed in a
// single-line edit control.
LRESULT CALLBACK enterSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                   LPARAM lParam, UINT_PTR idSubClass,
                                   DWORD_PTR refData) {
    if (message == WM_KEYDOWN && wParam == VK_RETURN) {
        PostMessageW(GetParent(hwnd), WM_COMMAND,
                     MAKEWPARAM(static_cast<int>(refData), BN_CLICKED),
                     reinterpret_cast<LPARAM>(hwnd));
        return 0;
    }
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, &enterSubclassProc, idSubClass);
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

// Asks the window to check whether more ayahs should be lazily loaded when
// the reading control is scrolled or navigated with the keyboard.
LRESULT CALLBACK readerSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                    LPARAM lParam, UINT_PTR idSubClass,
                                    DWORD_PTR) {
    if (message == WM_VSCROLL || message == WM_MOUSEWHEEL
        || message == WM_KEYDOWN || message == WM_LBUTTONUP) {
        PostMessageW(GetParent(hwnd), kLazyLoadMessage, 0, 0);
    } else if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, &readerSubclassProc, idSubClass);
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

}  // namespace

struct SearchJob {
    MainWindow *window = nullptr;
    std::string query;
    std::wstring queryWide;
    int translationIndex = 0;
    std::vector<SearchResult> results;
    std::string error;
    bool ok = false;
    std::atomic<bool> cancelled{false};
};

MainWindow::MainWindow(HINSTANCE instance, AppSettings *settings,
                       QuranData *quran, std::wstring settingsPath)
    : m_instance(instance),
      m_settings(settings),
      m_quran(quran),
      m_search(quran),
      m_settingsPath(std::move(settingsPath)),
      m_rng(static_cast<unsigned>(GetTickCount())
            ^ (static_cast<unsigned>(GetCurrentProcessId()) << 16)) {}

MainWindow::~MainWindow() = default;

const wchar_t *MainWindow::className() {
    return L"HolyQuranMainWindow";
}

UINT MainWindow::showWindowMessage() {
    return RegisterWindowMessageW(L"HolyQuranShowWindow");
}

int MainWindow::sx(int px) const {
    return MulDiv(px, m_dpi, 96);
}

bool MainWindow::create(int showCommand) {
    const HICON largeIcon =
        LoadIconW(m_instance, MAKEINTRESOURCEW(IDI_APP));
    const HICON smallIcon = static_cast<HICON>(LoadImageW(
        m_instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR | LR_SHARED));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::windowProc;
    wc.hInstance = m_instance;
    wc.hIcon = largeIcon;
    wc.hIconSm = smallIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = className();
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    HMENU menu = LoadMenuW(m_instance, MAKEINTRESOURCEW(IDR_MAINMENU));

    HDC screen = GetDC(nullptr);
    int screenDpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen) ReleaseDC(nullptr, screen);
    if (screenDpi < 72 || screenDpi > 480) screenDpi = 96;
    int width = MulDiv(m_settings->windowW, screenDpi, 96);
    int height = MulDiv(m_settings->windowH, screenDpi, 96);
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;
    if (m_settings->windowSaved && m_settings->windowW >= 720
        && m_settings->windowH >= 560) {
        const int savedX = MulDiv(m_settings->windowX, screenDpi, 96);
        const int savedY = MulDiv(m_settings->windowY, screenDpi, 96);
        RECT proposed{savedX, savedY, savedX + width, savedY + height};
        HMONITOR monitor = MonitorFromRect(&proposed, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (monitor && GetMonitorInfoW(monitor, &info)) {
            RECT visible{};
            IntersectRect(&visible, &proposed, &info.rcWork);
            if ((visible.right - visible.left) >= MulDiv(200, screenDpi, 96)
                && (visible.bottom - visible.top) >= MulDiv(120, screenDpi, 96)) {
                x = savedX;
                y = savedY;
            } else {
                x = info.rcWork.left
                    + std::max(0, static_cast<int>(
                          ((info.rcWork.right - info.rcWork.left) - width)
                          / 2));
                y = info.rcWork.top
                    + std::max(0, static_cast<int>(
                          ((info.rcWork.bottom - info.rcWork.top) - height)
                          / 2));
            }
        } else {
            x = savedX;
            y = savedY;
        }
    }
    if (screen) ReleaseDC(nullptr, screen);

    m_hwnd = CreateWindowExW(
        0, className(), kWindowTitle, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x,
        y, width, height, nullptr, menu, m_instance, this);
    if (!m_hwnd) {
        if (menu) DestroyMenu(menu);
        return false;
    }
    m_menu = menu;

    if (largeIcon) {
        SendMessageW(m_hwnd, WM_SETICON, ICON_BIG,
                     reinterpret_cast<LPARAM>(largeIcon));
    }
    if (smallIcon) {
        SendMessageW(m_hwnd, WM_SETICON, ICON_SMALL,
                     reinterpret_cast<LPARAM>(smallIcon));
    }

    if (m_settings->windowMaximized && showCommand != SW_SHOWMINIMIZED
        && showCommand != SW_SHOWMINNOACTIVE) {
        showCommand = SW_SHOWMAXIMIZED;
    }
    ShowWindow(m_hwnd, showCommand);
    UpdateWindow(m_hwnd);
    return true;
}

LRESULT CALLBACK MainWindow::windowProc(HWND hwnd, UINT message, WPARAM wParam,
                                        LPARAM lParam) {
    MainWindow *self = nullptr;
    if (message == WM_NCCREATE) {
        auto *createStruct = reinterpret_cast<CREATESTRUCTW *>(lParam);
        self = static_cast<MainWindow *>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<MainWindow *>(
            GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->handleMessage(message, wParam, lParam);
}

bool MainWindow::onCreate() {
    HDC screen = GetDC(nullptr);
    int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen) ReleaseDC(nullptr, screen);
    if (dpi < 72 || dpi > 480) dpi = 96;
    m_dpi = dpi;
    m_tabIndex = std::clamp(m_settings->activeTab, 0, 1);

    if (!m_richEditReady) m_richEditReady = loadRichEditLibrary();
    createControls();
    applyFonts();
    applyTabOrder();
    populateSuraList();
    populateSearchCombo();
    updateReadingCombos();
    updateMenuChecks();
    updateTabVisibility();
    layout();

    const int startSura =
        m_settings->openLastPosition ? m_settings->lastSura : 1;
    const int startAyah =
        m_settings->openLastPosition ? m_settings->lastAyah : 1;
    openSura(startSura, startAyah, L"");
    if (m_tabIndex == 1 && m_searchEdit) {
        SetFocus(m_searchEdit);
    } else if (m_reader) {
        SetFocus(m_reader);
    }
    return true;
}

void MainWindow::onDestroy() {
    if (m_searchJob) {
        m_searchJob->cancelled.store(true);
        if (m_searchThread) {
            WaitForSingleObject(m_searchThread, INFINITE);
            CloseHandle(m_searchThread);
            m_searchThread = nullptr;
        }
        delete m_searchJob;
        m_searchJob = nullptr;
    }
    saveWindowState();
    if (m_titleFont && m_titleFont != m_font) DeleteObject(m_titleFont);
    if (m_boldFont && m_boldFont != m_font && m_boldFont != m_titleFont) {
        DeleteObject(m_boldFont);
    }
    if (m_font
        && reinterpret_cast<HGDIOBJ>(m_font)
               != GetStockObject(DEFAULT_GUI_FONT)) {
        DeleteObject(m_font);
    }
    m_font = nullptr;
    m_boldFont = nullptr;
    m_titleFont = nullptr;
    m_hwnd = nullptr;
    m_menu = nullptr;
}

void MainWindow::onSize(int width, int height) {
    (void)width;
    (void)height;
    layout();
    if (m_hasSura && m_tabIndex == 0) {
        SetTimer(m_hwnd, 1, 150, nullptr);
    }
    RedrawWindow(m_hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void MainWindow::createControls() {
    auto createButton = [this](int id, const wchar_t *text) {
        return CreateWindowExW(
            0, L"BUTTON", text,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
                | BS_PUSHBUTTON,
            0, 0, 0, 0, m_hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_instance,
            nullptr);
    };
    m_tab = CreateWindowExW(
        0, WC_TABCONTROLW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS, 0, 0, 0, 0,
        m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TAB)),
        m_instance, nullptr);
    const wchar_t *tabTitles[2] = {L"Чтение", L"Поиск"};
    for (int i = 0; i < 2; ++i) {
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<wchar_t *>(tabTitles[i]);
        TabCtrl_InsertItem(m_tab, i, &item);
    }
    TabCtrl_SetCurSel(m_tab, m_tabIndex);

    // Standard static control gives the tab pages an opaque system window
    // background without any custom painting.
    m_pagePanel = CreateWindowExW(
        0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | SS_WHITERECT, 0, 0, 0, 0,
        m_hwnd, nullptr, m_instance, nullptr);

    auto createStatic = [this](const wchar_t *text, DWORD style, int id = 0) {
        return CreateWindowExW(
            0, L"STATIC", text,
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 0, 0,
            m_hwnd,
            id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
            m_instance, nullptr);
    };

    // Sidebar sections use a bold heading and a standard etched separator
    // instead of an extra group box, so the page stays clean and nothing
    // overlaps the content inside a section.
    auto createSection = [this, &createStatic](const wchar_t *text,
                                               HWND &rule) {
        HWND heading = createStatic(
            text, SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE);
        rule = createStatic(L"", SS_ETCHEDHORZ);
        return heading;
    };

    auto createEdit = [this](int id, const wchar_t *cue, int limit,
                             bool numeric) {
        DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
            | ES_AUTOHSCROLL;
        if (numeric) style |= ES_NUMBER;
        HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", style, 0,
                                    0, 0, 0, m_hwnd,
                                    reinterpret_cast<HMENU>(
                                        static_cast<INT_PTR>(id)),
                                    m_instance, nullptr);
        if (edit) {
            if (cue) {
                SendMessageW(edit, EM_SETCUEBANNER, TRUE,
                             reinterpret_cast<LPARAM>(cue));
            }
            if (limit > 0) SendMessageW(edit, EM_LIMITTEXT, limit, 0);
        }
        return edit;
    };

    auto createCombo = [this](int id) {
        return CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | WS_VSCROLL
                | CBS_DROPDOWNLIST,
            0, 0, 0, 0, m_hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_instance,
            nullptr);
    };

    auto createCheck = [this](int id, const wchar_t *text) {
        return CreateWindowExW(
            0, L"BUTTON", text,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
                | BS_AUTOCHECKBOX,
            0, 0, 0, 0, m_hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_instance,
            nullptr);
    };

    // Reading tab: sidebar ---------------------------------------------------
    m_grpSuras = createSection(L"Суры Священного Корана", m_ruleSuras);
    m_suraFilterEdit = createEdit(IDC_SURA_FILTER,
                                  L"Фильтр: номер или название", 80, false);
    if (m_suraFilterEdit) {
        SetWindowSubclass(m_suraFilterEdit, &enterSubclassProc, 1,
                          IDC_SURA_FILTER_ACTIVATE);
    }
    m_suraCount = createStatic(L"Показано: 114 из 114",
                               SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                   | SS_ENDELLIPSIS,
                               IDC_SURA_COUNT);
    m_suraList = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT
            | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        0, 0, 0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SURA_LIST)), m_instance,
        nullptr);
    ListView_SetExtendedListViewStyle(
        m_suraList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    addListColumn(m_suraList, 0, L"№", 44);
    addListColumn(m_suraList, 1, L"Сура", 200);
    addListColumn(m_suraList, 2, L"Аятов", 60);

    m_grpQuick = createSection(L"Быстрый переход", m_ruleQuick);
    m_quickSura = createEdit(IDC_QUICK_SURA, L"сура", 3, true);
    m_quickColon =
        createStatic(L":", SS_CENTER | SS_CENTERIMAGE | SS_NOPREFIX);
    m_quickAyah = createEdit(IDC_QUICK_AYAH, L"аят", 3, true);
    if (m_quickSura) {
        SetWindowSubclass(m_quickSura, &enterSubclassProc, 1, IDC_QUICK_GO);
    }
    if (m_quickAyah) {
        SetWindowSubclass(m_quickAyah, &enterSubclassProc, 1, IDC_QUICK_GO);
    }
    m_quickGo = createButton(IDC_QUICK_GO, L"Открыть");

    // Reading tab: main area ------------------------------------------------
    m_suraTitle = createStatic(L"", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                       | SS_ENDELLIPSIS,
                               IDC_SURA_TITLE);
    m_suraMeta = createStatic(L"", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                      | SS_ENDELLIPSIS,
                              IDC_SURA_META);
    m_btnPrevSura = createButton(IDC_READ_PREV, L"‹ Сура");
    m_btnNextSura = createButton(IDC_READ_NEXT, L"Сура ›");
    m_lblTranslation = createStatic(L"Перевод:", SS_LEFT | SS_NOPREFIX
                                                  | SS_CENTERIMAGE,
                                    IDC_LABEL_TRANSLATION);
    m_comboTranslation = createCombo(IDC_COMBO_TRANSLATION);
    m_lblLayers =
        createStatic(L"Вид:", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
                     IDC_LABEL_LAYERS);
    m_chkArabic = createCheck(IDC_CHECK_ARABIC, L"Арабский");
    m_chkTranslation = createCheck(IDC_CHECK_TRANSLATION, L"Перевод");
    m_chkTranslit = createCheck(IDC_CHECK_TRANSLIT, L"Транслитерация");
    if (m_comboTranslation) {
        std::vector<std::wstring> titles;
        if (m_quran) titles = translationTitles(*m_quran);
        for (const std::wstring &title : titles) {
            SendMessageW(m_comboTranslation, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(title.c_str()));
        }
    }
    m_readSeparator = createStatic(L"", SS_ETCHEDHORZ, IDC_READ_SEPARATOR);

    const RECT emptyReaderRect{0, 0, 0, 0};
    m_reader = createReaderWindow(emptyReaderRect, true);

    // Search tab: sidebar ---------------------------------------------------
    m_grpSearchSource = createSection(L"Где искать", m_ruleSearchSource);
    m_lblSearchTranslation = createStatic(
        L"Перевод:", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
        IDC_LABEL_SEARCH_TRANSLATION);
    m_searchTranslation = createCombo(IDC_SEARCH_TRANSLATION);
    m_grpSearchHow = createSection(L"Как искать", m_ruleSearchHow);
    m_searchHelp = createStatic(kSearchHelpText, SS_LEFT | SS_NOPREFIX,
                                IDC_SEARCH_HELP);
    m_grpSearchExamples =
        createSection(L"Примеры запросов", m_ruleSearchExamples);
    for (int i = 0; i < 3; ++i) {
        m_exampleButtons[i] =
            createButton(IDC_SEARCH_EXAMPLE1 + i, kSearchExamples[i]);
    }

    // Search tab: main area -------------------------------------------------
    m_lblQuery =
        createStatic(L"Найти:", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
                     IDC_LABEL_QUERY);
    m_searchEdit =
        createEdit(IDC_SEARCH_EDIT, L"Слово или часть слова…", 200, false);
    if (m_searchEdit) {
        SetWindowSubclass(m_searchEdit, &enterSubclassProc, 1,
                          IDC_SEARCH_BUTTON);
    }
    m_searchButton = CreateWindowExW(
        0, L"BUTTON", L"Найти",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
            | BS_DEFPUSHBUTTON,
        0, 0, 0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SEARCH_BUTTON)),
        m_instance, nullptr);
    m_searchCount = createStatic(L"Введите запрос для поиска",
                                 SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                     | SS_ENDELLIPSIS,
                                 IDC_SEARCH_COUNT);
    m_searchList = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT
            | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA,
        0, 0, 0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SEARCH_LIST)),
        m_instance, nullptr);
    m_hasVirtualSearchList = m_searchList != nullptr;
    ListView_SetExtendedListViewStyle(
        m_searchList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    addListColumn(m_searchList, 0, L"Аят", 70);
    addListColumn(m_searchList, 1, L"Перевод", 160);
    addListColumn(m_searchList, 2, L"Фрагмент", 400);

    m_status = CreateWindowExW(
        0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0,
        0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS)), m_instance,
        nullptr);
}

HWND MainWindow::createReaderWindow(const RECT &rect, bool visible) {
    DWORD style = WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | WS_VSCROLL
        | ES_MULTILINE | ES_READONLY | ES_NOHIDESEL | ES_AUTOVSCROLL;
    if (visible) style |= WS_VISIBLE;
    HWND reader = CreateWindowExW(
        WS_EX_CLIENTEDGE, richEditClassName(), L"", style, rect.left, rect.top,
        rect.right - rect.left, rect.bottom - rect.top, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_READER)), m_instance,
        nullptr);
    if (!reader) return nullptr;
    SetWindowSubclass(reader, &readerSubclassProc, 2, 0);
    SendMessageW(reader, EM_EXLIMITTEXT, 0, 0x7FFFFFFE);
    SendMessageW(reader, EM_SETUNDOLIMIT, 0, 0);
    SendMessageW(reader, EM_SETEVENTMASK, 0, ENM_SELCHANGE);
    SendMessageW(reader, EM_SETREADONLY, TRUE, 0);
    if (m_font) {
        SendMessageW(reader, WM_SETFONT, reinterpret_cast<WPARAM>(m_font),
                     TRUE);
    }
    return reader;
}

void MainWindow::applyRenderDocument(const RenderDocument &doc,
                                     const RenderOptions &options) {
    if (!m_hwnd) return;
    HWND old = m_reader;
    RECT rect{0, 0, 0, 0};
    bool hadFocus = false;
    if (old) {
        RECT windowRect{};
        if (GetWindowRect(old, &windowRect)) {
            MapWindowPoints(nullptr, m_hwnd,
                            reinterpret_cast<POINT *>(&windowRect), 2);
            rect = windowRect;
        }
        hadFocus = GetFocus() == old;
    }
    // Wine's RichEdit becomes very slow when a large document is replaced via
    // WM_SETTEXT in the same control. Building each document in a fresh
    // control and swapping it in keeps sura switches fast and flicker-free.
    HWND reader = createReaderWindow(rect, false);
    if (!reader) {
        if (old) applyDocumentToRichEdit(old, doc, options);
        return;
    }
    applyDocumentToRichEdit(reader, doc, options);
    m_reader = reader;
    applyTabOrder();
    ShowWindow(reader, m_tabIndex == 0 ? SW_SHOW : SW_HIDE);
    if (old) DestroyWindow(old);
    if (hadFocus) SetFocus(reader);
}

void MainWindow::applyFonts() {
    HFONT baseFont = nullptr;
    LOGFONTW baseLog{};
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics),
                              &metrics, 0)) {
        baseFont = CreateFontIndirectW(&metrics.lfMessageFont);
        baseLog = metrics.lfMessageFont;
        if (metrics.lfMessageFont.lfFaceName[0] != L'\0') {
            m_systemFace = metrics.lfMessageFont.lfFaceName;
        }
    }
    if (!baseFont) {
        baseFont = reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        GetObjectW(baseFont, sizeof(baseLog), &baseLog);
    }
    m_font = baseFont;

    LOGFONTW boldLog = baseLog;
    boldLog.lfWeight = FW_BOLD;
    m_boldFont = CreateFontIndirectW(&boldLog);
    if (!m_boldFont) m_boldFont = m_font;

    LOGFONTW titleLog = baseLog;
    titleLog.lfWeight = FW_BOLD;
    if (titleLog.lfHeight != 0) titleLog.lfHeight = titleLog.lfHeight * 4 / 3;
    m_titleFont = CreateFontIndirectW(&titleLog);
    if (!m_titleFont) m_titleFont = m_boldFont;

    HWND controls[] = {
        m_tab, m_status, m_suraFilterEdit, m_suraCount, m_suraList,
        m_quickSura, m_quickColon, m_quickAyah, m_quickGo, m_suraTitle,
        m_suraMeta, m_btnPrevSura, m_btnNextSura, m_lblTranslation,
        m_comboTranslation, m_lblLayers, m_chkArabic, m_chkTranslation,
        m_chkTranslit, m_reader, m_lblSearchTranslation, m_searchTranslation,
        m_searchHelp, m_lblQuery, m_searchEdit, m_searchButton, m_searchCount,
        m_searchList,
    };
    for (HWND control : controls) {
        if (control) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_font),
                         TRUE);
        }
    }
    HWND boldControls[] = {
        m_grpSuras, m_grpQuick, m_grpSearchSource,
        m_grpSearchHow, m_grpSearchExamples,
    };
    for (HWND control : boldControls) {
        if (control) {
            SendMessageW(control, WM_SETFONT,
                         reinterpret_cast<WPARAM>(m_boldFont), TRUE);
        }
    }
    for (HWND control : m_exampleButtons) {
        if (control) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_font),
                         TRUE);
        }
    }
    if (m_suraTitle) {
        SendMessageW(m_suraTitle, WM_SETFONT,
                     reinterpret_cast<WPARAM>(m_titleFont), TRUE);
    }
}

void MainWindow::applyTabOrder() {
    // Rebuild the page z-order from bottom to top. The tab control window
    // covers the whole tab rectangle, so it sits at the very bottom with the
    // opaque page panel right above it; headings and labels go above the
    // panel, interactive controls on top. Keyboard traversal follows z-order
    // from top to bottom, so interactive controls are raised in reverse tab
    // order.
    std::vector<HWND> bottomToTop;
    auto add = [&bottomToTop](HWND w) {
        if (w) bottomToTop.push_back(w);
    };
    add(m_tab);
    add(m_pagePanel);
    add(m_ruleSuras);
    add(m_ruleQuick);
    add(m_ruleSearchSource);
    add(m_ruleSearchHow);
    add(m_ruleSearchExamples);
    add(m_grpSuras);
    add(m_grpQuick);
    add(m_grpSearchSource);
    add(m_grpSearchHow);
    add(m_grpSearchExamples);
    add(m_suraTitle);
    add(m_suraMeta);
    add(m_suraCount);
    add(m_quickColon);
    add(m_readSeparator);
    add(m_lblTranslation);
    add(m_lblLayers);
    add(m_lblQuery);
    add(m_lblSearchTranslation);
    add(m_searchHelp);
    add(m_searchCount);
    HWND interactive[] = {
        m_suraFilterEdit, m_suraList, m_quickSura, m_quickAyah, m_quickGo,
        m_btnPrevSura, m_btnNextSura, m_comboTranslation, m_chkArabic,
        m_chkTranslation, m_chkTranslit, m_reader,
        m_searchEdit, m_searchTranslation, m_searchButton,
        m_exampleButtons[0], m_exampleButtons[1], m_exampleButtons[2],
        m_searchList,
    };
    for (auto it = std::rbegin(interactive); it != std::rend(interactive); ++it) {
        add(*it);
    }
    for (HWND control : bottomToTop) {
        SetWindowPos(control, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void MainWindow::updateTabVisibility() {
    const bool reading = m_tabIndex == 0;
    HWND readingControls[] = {
        m_grpSuras, m_ruleSuras, m_suraFilterEdit, m_suraCount, m_suraList,
        m_grpQuick, m_ruleQuick, m_quickSura, m_quickColon, m_quickAyah,
        m_quickGo, m_suraTitle, m_suraMeta, m_btnPrevSura, m_btnNextSura,
        m_lblTranslation, m_comboTranslation, m_lblLayers, m_chkArabic,
        m_chkTranslation, m_chkTranslit, m_readSeparator, m_reader,
    };
    HWND searchControls[] = {
        m_grpSearchSource, m_ruleSearchSource, m_lblSearchTranslation,
        m_searchTranslation, m_grpSearchHow, m_ruleSearchHow, m_searchHelp,
        m_grpSearchExamples, m_ruleSearchExamples, m_exampleButtons[0],
        m_exampleButtons[1], m_exampleButtons[2], m_lblQuery, m_searchEdit,
        m_searchButton, m_searchCount, m_searchList,
    };
    for (HWND control : readingControls) {
        if (control) ShowWindow(control, reading ? SW_SHOW : SW_HIDE);
    }
    for (HWND control : searchControls) {
        if (control) ShowWindow(control, reading ? SW_HIDE : SW_SHOW);
    }
}

void MainWindow::layout() {
    if (!m_hwnd || !m_tab || !m_status) return;
    RECT client{};
    GetClientRect(m_hwnd, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return;

    RECT statusRect{};
    GetWindowRect(m_status, &statusRect);
    int statusHeight = statusRect.bottom - statusRect.top;
    if (statusHeight <= 0) statusHeight = sx(24);
    MoveWindow(m_status, 0, height - statusHeight, width, statusHeight, TRUE);

    const int tabX = sx(8);
    const int tabY = sx(4);
    const int tabW = std::max(sx(100), width - tabX * 2);
    const int tabH = std::max(sx(100), height - statusHeight - tabY - sx(4));
    MoveWindow(m_tab, tabX, tabY, tabW, tabH, TRUE);

    RECT content{0, 0, tabW, tabH};
    TabCtrl_AdjustRect(m_tab, FALSE, &content);
    POINT origin{content.left, content.top};
    MapWindowPoints(m_tab, m_hwnd, &origin, 1);
    const int cx = origin.x;
    const int cy = origin.y;
    const int cw =
        std::max(sx(50), static_cast<int>(content.right - content.left));
    const int ch =
        std::max(sx(50), static_cast<int>(content.bottom - content.top));

    if (m_pagePanel) MoveWindow(m_pagePanel, cx, cy, cw, ch, TRUE);

    layoutReading(RECT{cx, cy, cx + cw, cy + ch});
    layoutSearch(RECT{cx, cy, cx + cw, cy + ch});
    updateReadingColumns();
    updateSearchColumns();

    m_minTrackWidth = sx(720);
    m_minTrackHeight = sx(560);
}

void MainWindow::layoutReading(const RECT &inner) {
    const int x = inner.left;
    const int y = inner.top;
    const int w = inner.right - inner.left;
    const int h = inner.bottom - inner.top;
    if (w <= 0 || h <= 0) return;

    HDC dc = GetDC(m_hwnd);
    const int fontHeight = dc ? measureFontHeight(dc, m_font) : sx(15);
    const int titleFontHeight =
        dc ? measureFontHeight(dc, m_titleFont) : sx(22);
    const int headingH = dc ? measureFontHeight(dc, m_boldFont) : fontHeight;
    const int label1W =
        dc ? measureTextWidth(dc, m_font, L"Перевод:") + sx(6) : sx(66);
    const int label2W =
        dc ? measureTextWidth(dc, m_font, L"Вид:") + sx(6) : sx(38);
    const int checkGlyphW = GetSystemMetrics(SM_CXMENUCHECK) + sx(8);
    int checkW[3] = {sx(72), sx(68), sx(112)};
    if (dc) {
        checkW[0] = measureTextWidth(dc, m_font, L"Арабский") + checkGlyphW;
        checkW[1] = measureTextWidth(dc, m_font, L"Перевод") + checkGlyphW;
        checkW[2] =
            measureTextWidth(dc, m_font, L"Транслитерация") + checkGlyphW;
    }
    if (dc) ReleaseDC(m_hwnd, dc);

    const int pad = sx(8);
    const int gap = sx(8);
    const int rowH = std::max(sx(22), fontHeight + sx(6));
    const int editH = rowH;
    const int btnH = std::max(sx(24), fontHeight + sx(9));
    const int ruleH = sx(2);
    const int sectionInset = headingH + sx(3) + ruleH + sx(6);

    // Left sidebar: sura filter/list and quick goto.
    const int sideX = x + pad;
    const int sideW = std::clamp(static_cast<int>(w * 25 / 100), sx(245),
                                 sx(310));
    const int sideTop = y + pad;
    const int sideBottom = y + h - pad;
    const int innerX = sideX;
    const int innerW = sideW;

    const int quickH = sectionInset + editH;
    const int quickY = sideBottom - quickH;
    const int surasY = sideTop;
    const int surasBottom = quickY - gap;

    MoveWindow(m_grpSuras, innerX, surasY, innerW, headingH, TRUE);
    MoveWindow(m_ruleSuras, innerX, surasY + headingH + sx(3), innerW,
               ruleH, TRUE);
    const int filterY = surasY + sectionInset;
    MoveWindow(m_suraFilterEdit, innerX, filterY, innerW, editH, TRUE);
    const int countY = filterY + editH + sx(4);
    const int countH = fontHeight + sx(2);
    MoveWindow(m_suraCount, innerX, countY, innerW, countH, TRUE);
    const int listY = countY + countH + sx(4);
    const int listH = std::max(sx(60), surasBottom - listY);
    MoveWindow(m_suraList, innerX, listY, innerW, listH, TRUE);

    MoveWindow(m_grpQuick, innerX, quickY, innerW, headingH, TRUE);
    MoveWindow(m_ruleQuick, innerX, quickY + headingH + sx(3), innerW,
               ruleH, TRUE);
    const int qy = quickY + sectionInset;
    const int quickEditW = sx(50);
    int qx = innerX;
    MoveWindow(m_quickSura, qx, qy, quickEditW, editH, TRUE);
    qx += quickEditW + sx(2);
    MoveWindow(m_quickColon, qx, qy, sx(10), rowH, TRUE);
    qx += sx(10) + sx(2);
    MoveWindow(m_quickAyah, qx, qy, quickEditW, editH, TRUE);
    qx += quickEditW + sx(6);
    MoveWindow(m_quickGo, qx, qy + (editH - btnH) / 2,
               std::max(sx(52), innerX + innerW - qx), btnH, TRUE);

    // Main area: sura header with navigation, reading options, reader.
    const int mainX = sideX + sideW + sx(10);
    const int mainW = std::max(sx(200), x + w - pad - mainX);
    const int rightEdge = mainX + mainW;
    const int top = y + pad;
    const int navW = sx(98);
    const int titleH = titleFontHeight + sx(2);
    const int metaH = fontHeight + sx(2);
    const int headerH = std::max(btnH, titleH + sx(1) + metaH);
    const int btnY = top + (headerH - btnH) / 2;
    const int nextX = rightEdge - navW;
    const int prevX = nextX - gap - navW;
    const int titleW = std::max(sx(100), prevX - gap - mainX);

    MoveWindow(m_suraTitle, mainX, top, titleW, titleH, TRUE);
    MoveWindow(m_suraMeta, mainX, top + titleH + sx(1), titleW, metaH, TRUE);
    MoveWindow(m_btnPrevSura, prevX, btnY, navW, btnH, TRUE);
    MoveWindow(m_btnNextSura, nextX, btnY, navW, btnH, TRUE);

    const int optionsY = top + headerH + sx(8);
    const int combo1W =
        std::clamp(static_cast<int>(mainW * 27 / 100), sx(160), sx(240));
    MoveWindow(m_lblTranslation, mainX, optionsY, label1W, rowH, TRUE);
    MoveWindow(m_comboTranslation, mainX + label1W, optionsY, combo1W,
               sx(220), TRUE);

    const int layersY = optionsY + rowH + sx(4);
    int cursor = mainX;
    MoveWindow(m_lblLayers, cursor, layersY, label2W, rowH, TRUE);
    cursor += label2W;
    MoveWindow(m_chkArabic, cursor, layersY, checkW[0], rowH, TRUE);
    cursor += checkW[0] + gap;
    MoveWindow(m_chkTranslation, cursor, layersY, checkW[1], rowH, TRUE);
    cursor += checkW[1] + gap;
    MoveWindow(m_chkTranslit, cursor, layersY, checkW[2], rowH, TRUE);

    const int separatorY = layersY + rowH + sx(6);
    MoveWindow(m_readSeparator, mainX, separatorY, mainW, sx(2), TRUE);
    const int readerTop = separatorY + sx(2) + sx(6);
    MoveWindow(m_reader, mainX, readerTop, mainW,
               std::max(sx(120), y + h - pad - readerTop), TRUE);
}

void MainWindow::layoutSearch(const RECT &inner) {
    const int x = inner.left;
    const int y = inner.top;
    const int w = inner.right - inner.left;
    const int h = inner.bottom - inner.top;
    if (w <= 0 || h <= 0) return;

    HDC dc = GetDC(m_hwnd);
    const int fontHeight = dc ? measureFontHeight(dc, m_font) : sx(15);
    const int headingH = dc ? measureFontHeight(dc, m_boldFont) : fontHeight;
    const int labelQW =
        dc ? measureTextWidth(dc, m_font, L"Найти:") + sx(6) : sx(58);

    const int pad = sx(8);
    const int gap = sx(8);
    const int rowH = std::max(sx(22), fontHeight + sx(6));
    const int editH = rowH;
    const int btnH = std::max(sx(24), fontHeight + sx(9));
    const int ruleH = sx(2);
    const int sectionInset = headingH + sx(3) + ruleH + sx(6);

    // Left sidebar: where to search, help, examples.
    const int sideX = x + pad;
    const int sideW = std::clamp(static_cast<int>(w * 22 / 100), sx(235),
                                 sx(290));
    const int innerX = sideX;
    const int innerW = sideW;
    const int labelH = fontHeight + sx(2);
    const int sourceH = sectionInset + labelH + sx(2) + editH;
    const int helpH = dc ? measureWrappedHeight(
                               dc, m_font, std::wstring(kSearchHelpText),
                               innerW)
                         : sx(60);
    if (dc) ReleaseDC(m_hwnd, dc);
    const int howH = sectionInset + helpH;
    const int exGap = sx(4);

    int gy = y + pad;
    MoveWindow(m_grpSearchSource, innerX, gy, innerW, headingH, TRUE);
    MoveWindow(m_ruleSearchSource, innerX, gy + headingH + sx(3), innerW,
               ruleH, TRUE);
    MoveWindow(m_lblSearchTranslation, innerX, gy + sectionInset, innerW,
               labelH, TRUE);
    MoveWindow(m_searchTranslation, innerX,
               gy + sectionInset + labelH + sx(2), innerW, sx(160), TRUE);
    gy += sourceH + gap;

    MoveWindow(m_grpSearchHow, innerX, gy, innerW, headingH, TRUE);
    MoveWindow(m_ruleSearchHow, innerX, gy + headingH + sx(3), innerW,
               ruleH, TRUE);
    MoveWindow(m_searchHelp, innerX, gy + sectionInset, innerW, helpH, TRUE);
    gy += howH + gap;

    MoveWindow(m_grpSearchExamples, innerX, gy, innerW, headingH, TRUE);
    MoveWindow(m_ruleSearchExamples, innerX, gy + headingH + sx(3), innerW,
               ruleH, TRUE);
    for (int i = 0; i < 3; ++i) {
        MoveWindow(m_exampleButtons[i], innerX,
                   gy + sectionInset + i * (btnH + exGap), innerW, btnH, TRUE);
    }

    // Main area: query row, result count, results list.
    const int mainX = sideX + sideW + sx(10);
    const int mainW = std::max(sx(240), x + w - pad - mainX);
    const int rightEdge = mainX + mainW;
    const int top = y + pad;
    const int buttonW = sx(92);
    const int rowHeight = std::max(rowH, btnH);

    MoveWindow(m_lblQuery, mainX, top, labelQW, rowH, TRUE);
    const int editX = mainX + labelQW;
    const int editW = std::max(sx(140), rightEdge - buttonW - gap - editX);
    MoveWindow(m_searchEdit, editX, top + (rowHeight - editH) / 2, editW,
               editH, TRUE);
    MoveWindow(m_searchButton, rightEdge - buttonW,
               top + (rowHeight - btnH) / 2, buttonW, btnH, TRUE);

    const int countY = top + rowHeight + sx(6);
    const int countH = fontHeight + sx(2);
    MoveWindow(m_searchCount, mainX, countY, mainW, countH, TRUE);
    const int listTop = countY + countH + sx(4);
    MoveWindow(m_searchList, mainX, listTop, mainW,
               std::max(sx(100), y + h - pad - listTop), TRUE);
}

void MainWindow::updateReadingColumns() {
    if (!m_suraList) return;
    RECT rc{};
    GetClientRect(m_suraList, &rc);
    // Reserve room for the vertical scroll bar and the list border so the
    // columns always fit without a horizontal scroll bar.
    const int listW = std::max(sx(120), static_cast<int>(rc.right - rc.left)
                                            - GetSystemMetrics(SM_CXVSCROLL)
                                            - sx(4));
    const int narrow = sx(40);
    const int count = sx(58);
    ListView_SetColumnWidth(m_suraList, 0, narrow);
    ListView_SetColumnWidth(m_suraList, 1,
                            std::max(sx(60), listW - narrow - count));
    ListView_SetColumnWidth(m_suraList, 2, count);
}

void MainWindow::updateSearchColumns() {
    if (!m_searchList) return;
    RECT rc{};
    GetClientRect(m_searchList, &rc);
    const int listW = std::max(sx(240), static_cast<int>(rc.right - rc.left)
                                             - GetSystemMetrics(SM_CXVSCROLL)
                                             - sx(4));
    const int ayahW = sx(64);
    const int transW = std::min(sx(210), listW / 3);
    ListView_SetColumnWidth(m_searchList, 0, ayahW);
    ListView_SetColumnWidth(m_searchList, 1, transW);
    ListView_SetColumnWidth(m_searchList, 2,
                            std::max(sx(80), listW - ayahW - transW));
}

void MainWindow::showTab(int index, bool focusTab) {
    index = std::clamp(index, 0, 1);
    if (m_tab) TabCtrl_SetCurSel(m_tab, index);
    m_tabIndex = index;
    if (m_settings) m_settings->activeTab = index;
    updateTabVisibility();
    layout();
    if (m_pagePanel) InvalidateRect(m_pagePanel, nullptr, TRUE);
    RedrawWindow(m_hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN
                     | RDW_UPDATENOW);
    if (focusTab) {
        if (index == 0) {
            if (m_reader && m_hasSura) SetFocus(m_reader);
            else if (m_suraList) SetFocus(m_suraList);
        } else if (m_searchEdit) {
            SetFocus(m_searchEdit);
        }
    }
}

void MainWindow::updateMenuChecks() {
    if (!m_hwnd || !m_settings) return;
    HMENU menu = GetMenu(m_hwnd);
    if (!menu) return;
    UINT transId = IDM_TRANS_KULIEV;
    if (m_settings->translation == "abuadel") transId = IDM_TRANS_ABUADEL;
    else if (m_settings->translation == "saadi") transId = IDM_TRANS_SAADI;
    else if (m_settings->translation == "ibn") transId = IDM_TRANS_IBN;
    CheckMenuRadioItem(menu, IDM_TRANS_KULIEV, IDM_TRANS_IBN, transId,
                       MF_BYCOMMAND);
    CheckMenuItem(menu, IDM_VIEW_ARABIC,
                  MF_BYCOMMAND
                      | (m_settings->showArabic ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(
        menu, IDM_VIEW_TRANSLATION,
        MF_BYCOMMAND
            | (m_settings->showTranslation ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(menu, IDM_VIEW_TRANSLIT,
                  MF_BYCOMMAND
                      | (m_settings->showTranslit ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(menu, IDM_TOGGLE_FOOTNOTES,
                  MF_BYCOMMAND
                      | (m_settings->footnotes ? MF_CHECKED : MF_UNCHECKED));
}

void MainWindow::updateReadingCombos() {
    if (!m_settings) return;
    const std::vector<std::string> keys = QuranData::translationKeys();
    int transIndex = 0;
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] == m_settings->translation) {
            transIndex = static_cast<int>(i);
            break;
        }
    }
    if (m_comboTranslation) {
        SendMessageW(m_comboTranslation, CB_SETCURSEL,
                     static_cast<WPARAM>(transIndex), 0);
    }
    setButtonChecked(m_chkArabic, m_settings->showArabic);
    setButtonChecked(m_chkTranslation, m_settings->showTranslation);
    setButtonChecked(m_chkTranslit, m_settings->showTranslit);
}

void MainWindow::populateSuraList() {
    if (!m_suraList || !m_quran) return;
    const bool previous = m_suppressListEvents;
    m_suppressListEvents = true;
    ListView_DeleteAllItems(m_suraList);
    m_visibleSuras.clear();
    const std::vector<SuraInfo> &suras = m_quran->suras();
    for (const SuraInfo &info : suras) {
        if (!m_suraFilter.empty()) {
            std::wstring haystack = std::to_wstring(info.number) + L" "
                + wide(info.nameTranslit) + L" " + wide(info.nameRussian);
            haystack = lowerWide(haystack);
            if (haystack.find(m_suraFilter) == std::wstring::npos) continue;
        }
        const int row = static_cast<int>(m_visibleSuras.size());
        std::vector<std::wstring> values = {
            std::to_wstring(info.number), wide(info.nameTranslit),
            std::to_wstring(info.ayahCount),
        };
        addListRow(m_suraList, row, values);
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        item.lParam = info.number;
        ListView_SetItem(m_suraList, &item);
        m_visibleSuras.push_back(info.number);
    }
    setControlText(m_suraCount,
                   L"Показано: " + std::to_wstring(m_visibleSuras.size())
                       + L" из " + std::to_wstring(suras.size()));
    m_suppressListEvents = previous;
}

void MainWindow::applySuraFilter(const std::wstring &text, bool updateEdit) {
    const std::wstring normalized = lowerWide(trimWide(text));
    if (updateEdit && m_suraFilterEdit) {
        m_suppressFilterEvents = true;
        setControlText(m_suraFilterEdit, text);
        m_suppressFilterEvents = false;
    }
    if (normalized == m_suraFilter) return;
    m_suraFilter = normalized;
    populateSuraList();
    refreshSuraListSelection();
}

bool MainWindow::isSuraVisible(int number) const {
    return std::find(m_visibleSuras.begin(), m_visibleSuras.end(), number)
        != m_visibleSuras.end();
}

int MainWindow::suraNumberForRow(int row) const {
    if (row < 0 || row >= static_cast<int>(m_visibleSuras.size())) return 0;
    return m_visibleSuras[static_cast<size_t>(row)];
}

void MainWindow::updateSuraHeader() {
    const SuraInfo *info =
        m_quran ? m_quran->suraInfo(m_currentSuraNumber) : nullptr;
    if (!info) {
        setControlText(m_suraTitle, L"");
        setControlText(m_suraMeta, L"");
        return;
    }
    std::wstring title = std::to_wstring(info->number) + L". "
        + wide(info->nameTranslit);
    if (!info->nameRussian.empty()) {
        title += L" — " + wide(info->nameRussian);
    }
    setControlText(m_suraTitle, title);

    std::wstring meta = wide(info->nameTranslit);
    meta += L" · " + std::to_wstring(info->ayahCount) + L" "
        + ayahWord(info->ayahCount);
    if (info->revelation == "medinan") meta += L" · мединская";
    else if (info->revelation == "meccan") meta += L" · мекканская";
    setControlText(m_suraMeta, meta);
}

void MainWindow::updateSuraNavButtons() {
    if (m_btnPrevSura) {
        if (m_currentSuraNumber > 1) {
            const std::wstring text =
                L"‹ Сура " + std::to_wstring(m_currentSuraNumber - 1);
            SetWindowTextW(m_btnPrevSura, text.c_str());
            EnableWindow(m_btnPrevSura, TRUE);
        } else {
            SetWindowTextW(m_btnPrevSura, L"‹ Сура");
            EnableWindow(m_btnPrevSura, FALSE);
        }
    }
    if (m_btnNextSura) {
        if (m_currentSuraNumber > 0 && m_currentSuraNumber < 114) {
            const std::wstring text =
                L"Сура " + std::to_wstring(m_currentSuraNumber + 1) + L" ›";
            SetWindowTextW(m_btnNextSura, text.c_str());
            EnableWindow(m_btnNextSura, TRUE);
        } else {
            SetWindowTextW(m_btnNextSura, L"Сура ›");
            EnableWindow(m_btnNextSura, FALSE);
        }
    }
}

void MainWindow::populateSearchCombo() {
    if (!m_searchTranslation || !m_quran) return;
    std::vector<std::wstring> titles = translationTitles(*m_quran);
    titles.push_back(L"Все переводы");
    SendMessageW(m_searchTranslation, CB_RESETCONTENT, 0, 0);
    for (const std::wstring &title : titles) {
        SendMessageW(m_searchTranslation, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(title.c_str()));
    }
    const std::vector<std::string> keys = QuranData::translationKeys();
    int selected = 0;
    if (m_settings) {
        for (size_t i = 0; i < keys.size(); ++i) {
            if (keys[i] == m_settings->translation) {
                selected = static_cast<int>(i);
                break;
            }
        }
    }
    SendMessageW(m_searchTranslation, CB_SETCURSEL,
                 static_cast<WPARAM>(selected), 0);
}

void MainWindow::updateStatusBar() {
    if (!m_status) return;
    std::wstring text;
    if (m_hasSura) {
        text = L"Сура " + std::to_wstring(m_currentSuraNumber) + L":"
            + std::to_wstring(m_currentAyah);
        const SuraInfo *info =
            m_quran ? m_quran->suraInfo(m_currentSuraNumber) : nullptr;
        if (info) {
            text += L" · " + wide(info->nameTranslit);
            if (!info->nameRussian.empty()) {
                text += L" (" + wide(info->nameRussian) + L")";
            }
        }
        if (m_settings) {
            text += L" · " + translationTitle(m_settings->translation);
            text += L" · " + layerSummary(m_settings->showArabic,
                                           m_settings->showTranslation,
                                           m_settings->showTranslit);
        }
        if (info) {
            text += L" · аят " + std::to_wstring(m_currentAyah) + L" из "
                + std::to_wstring(info->ayahCount);
        }
    }
    SendMessageW(m_status, SB_SETTEXTW, 0,
                 reinterpret_cast<LPARAM>(text.c_str()));
}

void MainWindow::refreshWindowTitle() {
    if (!m_hwnd) return;
    std::wstring title = kWindowTitle;
    if (m_hasSura) {
        title += L" — " + std::to_wstring(m_currentSuraNumber);
        const SuraInfo *info =
            m_quran ? m_quran->suraInfo(m_currentSuraNumber) : nullptr;
        if (info && !info->nameTranslit.empty()) {
            title += L". " + wide(info->nameTranslit);
        }
    }
    SetWindowTextW(m_hwnd, title.c_str());
}

void MainWindow::refreshSuraListSelection() {
    if (!m_suraList || m_currentSuraNumber < 1) return;
    const bool previous = m_suppressListEvents;
    m_suppressListEvents = true;
    int row = -1;
    for (size_t i = 0; i < m_visibleSuras.size(); ++i) {
        if (m_visibleSuras[i] == m_currentSuraNumber) {
            row = static_cast<int>(i);
            break;
        }
    }
    if (row >= 0) {
        ListView_SetItemState(m_suraList, -1, 0,
                              LVIS_SELECTED | LVIS_FOCUSED);
        ListView_SetItemState(m_suraList, row,
                              LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(m_suraList, row, FALSE);
    } else {
        ListView_SetItemState(m_suraList, -1, 0,
                              LVIS_SELECTED | LVIS_FOCUSED);
    }
    m_suppressListEvents = previous;
}

RenderOptions MainWindow::renderOptions() const {
    RenderOptions options;
    if (m_settings) {
        options.translationKey = m_settings->translation;
        options.showArabic = m_settings->showArabic;
        options.showTranslation = m_settings->showTranslation;
        options.showTranslit = m_settings->showTranslit;
        options.arabicSize = m_settings->arabicSize;
        options.translationSize = m_settings->translationSize;
        options.footnotes = m_settings->footnotes;
    }
    options.systemFace = m_systemFace;
    options.arabicFace = L"Tahoma";
    if (m_reader) {
        RECT rc{};
        if (GetClientRect(m_reader, &rc) && rc.right > rc.left) {
            options.wrapWidth = std::max(120, static_cast<int>(rc.right - rc.left) - 4);
        }
    }
    return options;
}

std::wstring MainWindow::translationTitle(const std::string &key) const {
    if (m_quran) {
        const TranslationInfo *info = m_quran->translation(key);
        if (info && !info->title.empty()) return wide(info->title);
    }
    return wide(key);
}

int MainWindow::currentAyahFromCaret() const {
    if (!m_reader || !m_hasSura) return 0;
    CHARRANGE range{0, 0};
    SendMessageW(m_reader, EM_EXGETSEL, 0,
                 reinterpret_cast<LPARAM>(&range));
    return m_document.ayahAtPosition(range.cpMin);
}

void MainWindow::updateAyahFromCaret() {
    if (!m_hasSura || !m_reader || m_suppressSelection) return;
    const int ayah = currentAyahFromCaret();
    if (ayah > 0 && ayah != m_currentAyah) {
        m_currentAyah = ayah;
        if (m_settings && m_settings->openLastPosition) {
            m_settings->lastSura = m_currentSuraNumber;
            m_settings->lastAyah = ayah;
        }
        updateStatusBar();
    }
}

void MainWindow::openSura(int number, int targetAyah,
                          const std::wstring &queryText,
                          bool highlightBlock) {
    number = std::clamp(number, 1, 114);
    if (!m_quran) return;
    const RenderOptions options = renderOptions();
    const SuraInfo *info = m_quran->suraInfo(number);
    const int maxAyah = info && info->ayahCount > 0 ? info->ayahCount : 1;
    targetAyah = std::clamp(targetAyah, 1, maxAyah);
    const int targetChunk = m_quran->chunkForAyah(number, targetAyah);
    Sura sura;
    sura.number = number;
    for (int chunkIndex = 0; chunkIndex <= targetChunk; ++chunkIndex) {
        Sura part;
        std::string error;
        if (!m_quran->loadSuraChunk(number, chunkIndex, options.showArabic,
                                    options.showTranslit,
                                    options.showTranslation,
                                    options.translationKey, part, &error)) {
            const std::wstring message =
                L"Не удалось загрузить суру " + std::to_wstring(number)
                + L".\n"
                + (error.empty() ? std::wstring() : wide(error));
            MessageBoxW(m_hwnd, message.c_str(), kWindowTitle,
                        MB_OK | MB_ICONERROR);
            return;
        }
        sura.ayahs.insert(sura.ayahs.end(),
                          std::make_move_iterator(part.ayahs.begin()),
                          std::make_move_iterator(part.ayahs.end()));
    }
    m_currentSura = std::move(sura);
    m_viewArabic = options.showArabic;
    m_viewTranslit = options.showTranslit;
    m_viewTranslation = options.showTranslation;
    m_viewTranslationKey = options.translationKey;
    m_loadedChunks = targetChunk + 1;
    m_hasSura = true;
    m_currentSuraNumber = number;
    m_currentAyah = targetAyah;

    m_lastWrapWidth = options.wrapWidth;
    m_document = buildRenderDocument(m_currentSura, options);
    m_highlightAyah = 0;
    m_highlightQuery.clear();

    m_suppressSelection = true;
    applyRenderDocument(m_document, options);
    if (!queryText.empty()) {
        m_highlightAyah = m_currentAyah;
        m_highlightQuery = queryText;
        highlightQuery(m_reader, m_document, m_currentAyah,
                       queryWordsWide(queryText));
    } else if (highlightBlock) {
        highlightAyahBlock(m_reader, m_document, m_currentAyah);
    } else {
        focusAyah(m_reader, m_document, m_currentAyah);
    }
    m_suppressSelection = false;

    if (m_settings) {
        m_settings->lastSura = number;
        m_settings->lastAyah = m_currentAyah;
    }

    updateSuraHeader();
    updateSuraNavButtons();
    if (!m_suraFilter.empty() && !isSuraVisible(number)
        && m_suraFilterEdit) {
        applySuraFilter(L"", true);
    } else {
        refreshSuraListSelection();
    }
    refreshWindowTitle();
    updateStatusBar();
    saveSettings();
    PostMessageW(m_hwnd, kLazyLoadMessage, 0, 0);
}

void MainWindow::rerender(bool preservePosition) {
    if (!m_hasSura) return;
    const int keepAyah = preservePosition ? std::max(1, m_currentAyah) : 1;
    const RenderOptions options = renderOptions();
    if (m_quran
        && (options.showArabic != m_viewArabic
            || options.showTranslit != m_viewTranslit
            || options.showTranslation != m_viewTranslation
            || options.translationKey != m_viewTranslationKey)) {
        Sura sura;
        sura.number = m_currentSuraNumber;
        for (int chunkIndex = 0; chunkIndex < m_loadedChunks; ++chunkIndex) {
            Sura part;
            std::string error;
            if (!m_quran->loadSuraChunk(m_currentSuraNumber, chunkIndex,
                                        options.showArabic,
                                        options.showTranslit,
                                        options.showTranslation,
                                        options.translationKey, part,
                                        &error)) {
                const std::wstring message =
                    L"Не удалось загрузить суру "
                    + std::to_wstring(m_currentSuraNumber) + L".\n"
                    + (error.empty() ? std::wstring() : wide(error));
                MessageBoxW(m_hwnd, message.c_str(), kWindowTitle,
                            MB_OK | MB_ICONERROR);
                return;
            }
            sura.ayahs.insert(sura.ayahs.end(),
                              std::make_move_iterator(part.ayahs.begin()),
                              std::make_move_iterator(part.ayahs.end()));
        }
        m_currentSura = std::move(sura);
        m_viewArabic = options.showArabic;
        m_viewTranslit = options.showTranslit;
        m_viewTranslation = options.showTranslation;
        m_viewTranslationKey = options.translationKey;
    }
    m_lastWrapWidth = options.wrapWidth;
    m_document = buildRenderDocument(m_currentSura, options);
    m_currentAyah = keepAyah;
    m_suppressSelection = true;
    applyRenderDocument(m_document, options);
    if (!m_highlightQuery.empty() && m_highlightAyah == keepAyah) {
        highlightQuery(m_reader, m_document, keepAyah,
                       queryWordsWide(m_highlightQuery));
    } else {
        focusAyah(m_reader, m_document, keepAyah);
    }
    m_suppressSelection = false;
    updateStatusBar();
    saveSettings();
}

bool MainWindow::appendNextSuraChunk() {
    if (!m_quran || !m_hasSura || !m_reader) return false;
    const int totalChunks = m_quran->chunkCount(m_currentSuraNumber);
    if (m_loadedChunks >= totalChunks) return false;
    const RenderOptions options = renderOptions();
    if (options.wrapWidth != m_lastWrapWidth) {
        rerender(true);
        return false;
    }
    Sura chunk;
    std::string error;
    if (!m_quran->loadSuraChunk(m_currentSuraNumber, m_loadedChunks,
                                options.showArabic, options.showTranslit,
                                options.showTranslation,
                                options.translationKey, chunk, &error)) {
        return false;
    }
    const int oldLength = static_cast<int>(m_document.text.size());
    RenderDocument chunkDocument = buildRenderDocument(chunk, options);
    appendDocumentToRichEdit(m_reader, chunkDocument, options, oldLength);
    appendRenderDocument(m_document, chunkDocument);
    m_currentSura.ayahs.insert(
        m_currentSura.ayahs.end(),
        std::make_move_iterator(chunk.ayahs.begin()),
        std::make_move_iterator(chunk.ayahs.end()));
    ++m_loadedChunks;
    return true;
}

void MainWindow::maybeLoadMoreAyahs() {
    if (!m_quran || !m_hasSura || !m_reader || m_tabIndex != 0) return;
    const int totalChunks = m_quran->chunkCount(m_currentSuraNumber);
    if (m_loadedChunks >= totalChunks) return;
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    if (!GetScrollInfo(m_reader, SB_VERT, &info)) return;
    if (info.nPage == 0 || info.nMax <= static_cast<int>(info.nPage)) {
        if (appendNextSuraChunk()) {
            PostMessageW(m_hwnd, kLazyLoadMessage, 0, 0);
        }
        return;
    }
    if (static_cast<int>(info.nPos) + static_cast<int>(info.nPage) + 3
        >= info.nMax) {
        appendNextSuraChunk();
    }
}

void MainWindow::showGotoDialog() {
    if (!m_quran || !m_settings) return;
    DialogHost host{m_instance, m_hwnd, m_settings, m_quran};
    GotoRequest request;
    request.sura = m_currentSuraNumber > 0 ? m_currentSuraNumber : 1;
    request.ayah = m_currentAyah > 0 ? m_currentAyah : 1;
    if (::showGotoDialog(host, request.sura, request.ayah, request)) {
        openSura(request.sura, request.ayah, L"", true);
        if (m_tabIndex == 0 && m_reader) SetFocus(m_reader);
    }
}

void MainWindow::showSettingsDialog() {
    if (!m_quran || !m_settings) return;
    DialogHost host{m_instance, m_hwnd, m_settings, m_quran};
    const AppSettings before = *m_settings;
    if (!::showSettingsDialog(host)) return;
    m_settings->clamp();
    const bool translationChanged =
        before.translation != m_settings->translation;
    const bool changed = translationChanged
        || before.showArabic != m_settings->showArabic
        || before.showTranslation != m_settings->showTranslation
        || before.showTranslit != m_settings->showTranslit
        || before.arabicSize != m_settings->arabicSize
        || before.translationSize != m_settings->translationSize
        || before.footnotes != m_settings->footnotes;
    updateReadingCombos();
    updateMenuChecks();
    if (translationChanged) populateSearchCombo();
    if (changed) rerender(true);
    saveSettings();
}

void MainWindow::quickGoto() {
    if (!m_quran) return;
    auto parseNumber = [](const std::wstring &text, int &out) {
        if (text.empty()) return false;
        wchar_t *end = nullptr;
        const long value = wcstol(text.c_str(), &end, 10);
        if (!end || *end != L'\0') return false;
        out = static_cast<int>(value);
        return true;
    };
    const std::wstring suraText = trimWide(controlText(m_quickSura));
    const std::wstring ayahText = trimWide(controlText(m_quickAyah));
    int sura = 0;
    if (!parseNumber(suraText, sura) || sura < 1 || sura > 114) {
        MessageBoxW(m_hwnd, L"Укажите номер суры от 1 до 114.",
                    L"Быстрый переход", MB_OK | MB_ICONINFORMATION);
        if (m_quickSura) {
            SetFocus(m_quickSura);
            SendMessageW(m_quickSura, EM_SETSEL, 0, -1);
        }
        return;
    }
    int ayah = 1;
    if (!ayahText.empty()) {
        const SuraInfo *info = m_quran->suraInfo(sura);
        const int maxAyah = info && info->ayahCount > 0 ? info->ayahCount : 1;
        if (!parseNumber(ayahText, ayah) || ayah < 1 || ayah > maxAyah) {
            const std::wstring message = L"Аят должен быть от 1 до "
                + std::to_wstring(maxAyah) + L" для выбранной суры.";
            MessageBoxW(m_hwnd, message.c_str(), L"Быстрый переход",
                        MB_OK | MB_ICONINFORMATION);
            if (m_quickAyah) {
                SetFocus(m_quickAyah);
                SendMessageW(m_quickAyah, EM_SETSEL, 0, -1);
            }
            return;
        }
    }
    openSura(sura, ayah, L"", true);
    if (m_reader) SetFocus(m_reader);
}

void MainWindow::openRandomAyah() {
    if (!m_quran) return;
    const std::vector<SuraInfo> &suras = m_quran->suras();
    if (suras.empty()) return;
    std::uniform_int_distribution<size_t> suraDist(0, suras.size() - 1);
    const SuraInfo &info = suras[suraDist(m_rng)];
    const int maxAyah = std::max(1, info.ayahCount);
    std::uniform_int_distribution<int> ayahDist(1, maxAyah);
    const int ayah = ayahDist(m_rng);
    if (m_tabIndex != 0) showTab(0, false);
    openSura(info.number, ayah, L"", true);
    if (m_reader) SetFocus(m_reader);
}

void MainWindow::runSearchExample(const wchar_t *query) {
    if (!m_searchEdit) return;
    SetWindowTextW(m_searchEdit, query ? query : L"");
    doSearch();
    if (m_searchList) SetFocus(m_searchList);
}

DWORD WINAPI MainWindow::searchThreadProc(LPVOID param) {
    SearchJob *job = reinterpret_cast<SearchJob *>(param);
    if (!job || !job->window) return 0;
    MainWindow *window = job->window;
    job->ok = window->m_search.search(
        job->query, job->translationIndex, job->results, &job->error,
        &job->cancelled, [window](int step, int total) {
            if (window->m_hwnd) {
                PostMessageW(window->m_hwnd, kSearchProgressMessage,
                             static_cast<WPARAM>(step),
                             static_cast<LPARAM>(total));
            }
        });
    if (window->m_hwnd) {
        PostMessageW(window->m_hwnd, kSearchDoneMessage, 0,
                     reinterpret_cast<LPARAM>(job));
    }
    return 0;
}

void MainWindow::cancelSearch() {
    if (!m_searchJob) return;
    m_searchJob->cancelled.store(true);
    setControlText(m_searchCount, L"Отмена поиска…");
    if (m_searchButton) {
        EnableWindow(m_searchButton, FALSE);
    }
}

void MainWindow::finishSearch(SearchJob *job) {
    if (!job) return;
    if (m_searchThread) {
        CloseHandle(m_searchThread);
        m_searchThread = nullptr;
    }
    if (job != m_searchJob) {
        delete job;
        return;
    }
    m_searchJob = nullptr;
    if (m_searchButton) {
        EnableWindow(m_searchButton, TRUE);
        SetWindowTextW(m_searchButton, L"Найти");
    }
    const bool cancelled = job->cancelled.load();
    if (!cancelled && job->ok) {
        m_lastSearchQuery = job->queryWide;
        m_lastSearchQueryUtf8 = job->query;
        m_searchResults = std::move(job->results);
        const int total = static_cast<int>(m_searchResults.size());
        m_suppressListEvents = true;
        ListView_DeleteAllItems(m_searchList);
        if (m_hasVirtualSearchList) {
            ListView_SetItemCountEx(m_searchList, total,
                                    LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
            InvalidateRect(m_searchList, nullptr, TRUE);
        }
        m_suppressListEvents = false;
        std::wstring countText;
        if (total == 0) {
            countText = L"Ничего не найдено";
        } else {
            countText = L"Найдено: " + std::to_wstring(total);
        }
        setControlText(m_searchCount, countText);
        updateSearchColumns();
    } else {
        m_searchResults.clear();
        ListView_SetItemCountEx(m_searchList, 0, 0);
        if (cancelled) {
            setControlText(m_searchCount, L"Поиск отменён");
        } else {
            const std::wstring message = L"Не удалось выполнить поиск.\n"
                + (job->error.empty() ? std::wstring() : wide(job->error));
            MessageBoxW(m_hwnd, message.c_str(), L"Поиск",
                        MB_OK | MB_ICONWARNING);
            setControlText(m_searchCount, L"");
        }
    }
    delete job;
}

void MainWindow::doSearch() {
    if (!m_searchEdit || !m_searchList) return;
    if (m_searchJob) {
        cancelSearch();
        return;
    }
    const std::wstring query = trimWide(controlText(m_searchEdit));
    if (query.empty()) {
        m_searchResults.clear();
        ListView_SetItemCountEx(m_searchList, 0, 0);
        m_lastSearchQuery.clear();
        m_lastSearchQueryUtf8.clear();
        setControlText(m_searchCount, L"Введите запрос для поиска");
        return;
    }
    const int sel = static_cast<int>(
        SendMessageW(m_searchTranslation, CB_GETCURSEL, 0, 0));
    const int translationIndex = (sel >= 0 && sel < 4) ? sel : -1;
    SearchJob *job = new SearchJob;
    job->window = this;
    job->query = utf8(query);
    job->queryWide = query;
    job->translationIndex = translationIndex;
    m_searchJob = job;
    m_searchResults.clear();
    ListView_SetItemCountEx(m_searchList, 0, 0);
    setControlText(m_searchCount, L"Поиск…");
    if (m_searchButton) {
        SetWindowTextW(m_searchButton, L"Отмена");
        EnableWindow(m_searchButton, TRUE);
    }
    m_searchThread = CreateThread(nullptr, 0, &MainWindow::searchThreadProc,
                                  job, 0, nullptr);
    if (!m_searchThread) {
        const DWORD code = GetLastError();
        m_searchJob = nullptr;
        delete job;
        if (m_searchButton) SetWindowTextW(m_searchButton, L"Найти");
        MessageBoxW(m_hwnd,
                    (L"Не удалось запустить поток поиска (код "
                     + std::to_wstring(code) + L").").c_str(),
                    L"Поиск", MB_OK | MB_ICONERROR);
        setControlText(m_searchCount, L"");
    }
}

void MainWindow::activateSearchResult(int row) {
    if (!m_searchList || row < 0) return;
    int index = row;
    if (!m_hasVirtualSearchList) {
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (!ListView_GetItem(m_searchList, &item)) return;
        index = static_cast<int>(item.lParam);
    }
    if (index < 0
        || index >= static_cast<int>(m_searchResults.size())) {
        return;
    }
    const SearchResult result = m_searchResults[static_cast<size_t>(index)];
    const std::wstring query = m_lastSearchQuery;
    if (result.hint && m_settings && !m_settings->footnotes) {
        m_settings->footnotes = true;
        updateMenuChecks();
        saveSettings();
    }
    showTab(0, false);
    openSura(result.sura, result.ayah, query);
    if (m_reader) SetFocus(m_reader);
}

void MainWindow::executeCommand(int id) {
    if (!m_settings) return;
    switch (id) {
    case IDM_PREV_SURA:
        if (m_currentSuraNumber > 1) {
            openSura(m_currentSuraNumber - 1, 1, L"");
            if (m_tabIndex == 0 && m_reader) SetFocus(m_reader);
        }
        break;
    case IDM_NEXT_SURA:
        if (m_currentSuraNumber < 114) {
            openSura(m_currentSuraNumber + 1, 1, L"");
            if (m_tabIndex == 0 && m_reader) SetFocus(m_reader);
        }
        break;
    case IDM_RANDOM_AYAH:
        openRandomAyah();
        break;
    case IDM_GOTO_AYAH:
        showGotoDialog();
        break;
    case IDM_EXIT:
        PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        break;
    case IDM_SETTINGS:
        showSettingsDialog();
        break;
    case IDM_TRANS_KULIEV:
    case IDM_TRANS_ABUADEL:
    case IDM_TRANS_SAADI:
    case IDM_TRANS_IBN: {
        std::string key = "kuliev";
        if (id == IDM_TRANS_ABUADEL) key = "abuadel";
        else if (id == IDM_TRANS_SAADI) key = "saadi";
        else if (id == IDM_TRANS_IBN) key = "ibn";
        if (m_settings->translation != key) {
            m_settings->translation = key;
            updateReadingCombos();
            updateMenuChecks();
            populateSearchCombo();
            rerender(true);
        }
        break;
    }
    case IDM_VIEW_ARABIC:
    case IDM_VIEW_TRANSLATION:
    case IDM_VIEW_TRANSLIT: {
        bool arabic = m_settings->showArabic;
        bool translation = m_settings->showTranslation;
        bool translit = m_settings->showTranslit;
        if (id == IDM_VIEW_ARABIC) arabic = !arabic;
        else if (id == IDM_VIEW_TRANSLATION) translation = !translation;
        else if (id == IDM_VIEW_TRANSLIT) translit = !translit;
        if (!arabic && !translation && !translit) {
            MessageBeep(MB_OK);
            updateMenuChecks();
            break;
        }
        if (arabic != m_settings->showArabic
            || translation != m_settings->showTranslation
            || translit != m_settings->showTranslit) {
            m_settings->showArabic = arabic;
            m_settings->showTranslation = translation;
            m_settings->showTranslit = translit;
            updateReadingCombos();
            updateMenuChecks();
            rerender(true);
        }
        break;
    }
    case IDM_TOGGLE_FOOTNOTES:
        m_settings->footnotes = !m_settings->footnotes;
        updateMenuChecks();
        rerender(true);
        break;
    case IDM_FOCUS_SEARCH:
        showTab(1, true);
        if (m_searchEdit) {
            SetFocus(m_searchEdit);
            SendMessageW(m_searchEdit, EM_SETSEL, 0, -1);
        }
        break;
    case IDM_ABOUT_TRANSLATES: {
        DialogHost host{m_instance, m_hwnd, m_settings, m_quran};
        showAboutTranslatesDialog(host);
        break;
    }
    case IDM_ABOUT: {
        DialogHost host{m_instance, m_hwnd, m_settings, m_quran};
        showAboutDialog(host);
        break;
    }
    default:
        break;
    }
}

void MainWindow::saveSettings() {
    if (!m_settings || m_settingsPath.empty()) return;
    std::wstring error;
    if (m_settings->save(m_settingsPath, &error)) return;
    const std::wstring message =
        L"Не удалось сохранить параметры:\n" + m_settingsPath + L"\n\n"
        + error;
    MessageBoxW(m_hwnd, message.c_str(), kWindowTitle,
                MB_OK | MB_ICONERROR);
}

void MainWindow::saveWindowState() {
    if (!m_hwnd || !m_settings) return;
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    RECT rect{};
    bool maximized = false;
    if (GetWindowPlacement(m_hwnd, &placement)) {
        maximized = placement.showCmd == SW_SHOWMAXIMIZED;
        if (placement.showCmd == SW_SHOWMINIMIZED
            || placement.showCmd == SW_SHOWMAXIMIZED) {
            rect = placement.rcNormalPosition;
        } else if (!GetWindowRect(m_hwnd, &rect)) {
            rect = placement.rcNormalPosition;
        }
    } else if (!GetWindowRect(m_hwnd, &rect)) {
        return;
    }
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    const int dpi = m_dpi > 0 ? m_dpi : 96;
    if (MulDiv(width, 96, dpi) >= 720 && MulDiv(height, 96, dpi) >= 560) {
        m_settings->windowSaved = true;
        m_settings->windowX = MulDiv(rect.left, 96, dpi);
        m_settings->windowY = MulDiv(rect.top, 96, dpi);
        m_settings->windowW = MulDiv(width, 96, dpi);
        m_settings->windowH = MulDiv(height, 96, dpi);
        m_settings->windowMaximized = maximized;
    }
    m_settings->activeTab = m_tabIndex;
    saveSettings();
}

LRESULT MainWindow::handleNotify(LPARAM lParam) {
    NMHDR *header = reinterpret_cast<NMHDR *>(lParam);
    if (!header) return 0;
    if (header->hwndFrom == m_tab && header->code == TCN_SELCHANGE) {
        showTab(TabCtrl_GetCurSel(m_tab), true);
        return 0;
    }
    if (header->hwndFrom == m_suraList) {
        if (header->code == LVN_ITEMCHANGED) {
            if (m_suppressListEvents) return 0;
            auto *changed = reinterpret_cast<NMLISTVIEW *>(lParam);
            if ((changed->uChanged & LVIF_STATE)
                && (changed->uNewState & LVIS_SELECTED)
                && !(changed->uOldState & LVIS_SELECTED)) {
                const int sura = suraNumberForRow(changed->iItem);
                if (sura > 0 && sura != m_currentSuraNumber) {
                    openSura(sura, 1, L"");
                }
            }
            return 0;
        }
        if (header->code == NM_DBLCLK) {
            const int row =
                ListView_GetNextItem(m_suraList, -1, LVNI_SELECTED);
            const int sura = suraNumberForRow(row);
            if (sura > 0) {
                openSura(sura, 1, L"");
                if (m_reader) SetFocus(m_reader);
            }
            return 0;
        }
        return 0;
    }
    if (header->hwndFrom == m_searchList) {
        if (header->code == LVN_GETDISPINFOW) {
            auto *disp = reinterpret_cast<NMLVDISPINFOW *>(lParam);
            const int row = disp ? disp->item.iItem : -1;
            if (!disp || row < 0
                || row >= static_cast<int>(m_searchResults.size())) {
                return 0;
            }
            if (disp->item.mask & LVIF_TEXT) {
                const SearchResult &result =
                    m_searchResults[static_cast<size_t>(row)];
                const int col = disp->item.iSubItem;
                std::wstring text;
                if (col == 0) {
                    text = std::to_wstring(result.sura) + L":"
                        + std::to_wstring(result.ayah);
                } else if (col == 1) {
                    text = translationTitle(result.translationKey);
                    if (result.hint) text += L" (сноска)";
                } else {
                    text = sanitizeDisplayText(wide(result.snippet));
                }
                if (col >= 0 && col < 4) {
                    m_searchDispText[col] = std::move(text);
                    disp->item.pszText =
                        const_cast<wchar_t *>(m_searchDispText[col].c_str());
                }
            }
            return 0;
        }
        if (header->code == NM_DBLCLK) {
            const int row =
                ListView_GetNextItem(m_searchList, -1, LVNI_SELECTED);
            if (row >= 0) activateSearchResult(row);
            return 0;
        }
        if (header->code == LVN_KEYDOWN) {
            auto *key = reinterpret_cast<NMLVKEYDOWN *>(lParam);
            if (key->wVKey == VK_RETURN) {
                const int row =
                    ListView_GetNextItem(m_searchList, -1, LVNI_SELECTED);
                if (row >= 0) activateSearchResult(row);
            }
            return 0;
        }
        return 0;
    }
    if (header->hwndFrom == m_reader) {
        if (header->code == EN_SELCHANGE) {
            updateAyahFromCaret();
            return 0;
        }
        return 0;
    }
    return 0;
}

LRESULT MainWindow::handleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        return onCreate() ? 0 : -1;
    case WM_ERASEBKGND: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        RECT rc{};
        GetClientRect(m_hwnd, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
        const bool onPage = control == m_pagePanel
            || control == m_grpSuras || control == m_grpQuick
            || control == m_grpSearchSource || control == m_grpSearchHow
            || control == m_grpSearchExamples || control == m_ruleSuras
            || control == m_ruleQuick || control == m_ruleSearchSource
            || control == m_ruleSearchHow || control == m_ruleSearchExamples
            || control == m_suraCount || control == m_quickColon
            || control == m_readSeparator || control == m_suraTitle
            || control == m_suraMeta || control == m_lblTranslation
            || control == m_lblLayers || control == m_chkArabic
            || control == m_chkTranslation || control == m_chkTranslit
            || control == m_lblQuery || control == m_lblSearchTranslation
            || control == m_searchHelp || control == m_searchCount;
        const int background = onPage ? COLOR_WINDOW : COLOR_BTNFACE;
        SetBkColor(dc, GetSysColor(background));
        SetTextColor(dc, GetSysColor(
            control && !IsWindowEnabled(control)
                ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(GetSysColorBrush(background));
    }
    case WM_SIZE:
        onSize(LOWORD(lParam), HIWORD(lParam));
        return 0;
    case kLazyLoadMessage:
        maybeLoadMoreAyahs();
        return 0;
    case kSearchProgressMessage:
        if (m_searchJob && !m_searchJob->cancelled.load()) {
            setControlText(m_searchCount,
                           L"Поиск… (" + std::to_wstring(wParam) + L" из "
                               + std::to_wstring(lParam) + L")");
        }
        return 0;
    case kSearchDoneMessage:
        finishSearch(reinterpret_cast<SearchJob *>(lParam));
        return 0;
    case WM_TIMER:
        if (wParam == 1) {
            KillTimer(m_hwnd, 1);
            if (m_hasSura && m_tabIndex == 0) {
                const RenderOptions options = renderOptions();
                if (options.wrapWidth != m_lastWrapWidth) rerender(true);
            }
            return 0;
        }
        break;
    case WM_GETMINMAXINFO: {
        auto *info = reinterpret_cast<MINMAXINFO *>(lParam);
        info->ptMinTrackSize.x = m_minTrackWidth;
        info->ptMinTrackSize.y = m_minTrackHeight;
        return 0;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int notification = HIWORD(wParam);
        if (id == IDC_SURA_FILTER && notification == EN_CHANGE) {
            if (!m_suppressFilterEvents && m_suraFilterEdit) {
                applySuraFilter(controlText(m_suraFilterEdit), false);
            }
            return 0;
        }
        if (id == IDC_SURA_FILTER_ACTIVATE) {
            if (!m_visibleSuras.empty()) {
                openSura(m_visibleSuras.front(), 1, L"");
                if (m_reader) SetFocus(m_reader);
            }
            return 0;
        }
        if (id == IDC_QUICK_GO && notification == BN_CLICKED) {
            quickGoto();
            return 0;
        }
        if (id == IDC_READ_PREV && notification == BN_CLICKED) {
            executeCommand(IDM_PREV_SURA);
            return 0;
        }
        if (id == IDC_READ_NEXT && notification == BN_CLICKED) {
            executeCommand(IDM_NEXT_SURA);
            return 0;
        }
        if (id >= IDC_SEARCH_EXAMPLE1 && id <= IDC_SEARCH_EXAMPLE3
            && notification == BN_CLICKED) {
            runSearchExample(kSearchExamples[id - IDC_SEARCH_EXAMPLE1]);
            return 0;
        }
        if (id == IDC_COMBO_TRANSLATION && notification == CBN_SELCHANGE) {
            const int sel = static_cast<int>(
                SendMessageW(m_comboTranslation, CB_GETCURSEL, 0, 0));
            const std::vector<std::string> keys =
                QuranData::translationKeys();
            if (sel >= 0 && sel < static_cast<int>(keys.size())
                && m_settings->translation != keys[static_cast<size_t>(sel)]) {
                m_settings->translation = keys[static_cast<size_t>(sel)];
                updateMenuChecks();
                populateSearchCombo();
                rerender(true);
            }
            return 0;
        }
        if ((id == IDC_CHECK_ARABIC || id == IDC_CHECK_TRANSLATION
             || id == IDC_CHECK_TRANSLIT) && notification == BN_CLICKED) {
            bool arabic = m_settings->showArabic;
            bool translation = m_settings->showTranslation;
            bool translit = m_settings->showTranslit;
            if (id == IDC_CHECK_ARABIC) arabic = !arabic;
            else if (id == IDC_CHECK_TRANSLATION) translation = !translation;
            else if (id == IDC_CHECK_TRANSLIT) translit = !translit;
            if (!arabic && !translation && !translit) {
                MessageBeep(MB_OK);
                updateReadingCombos();
                return 0;
            }
            m_settings->showArabic = arabic;
            m_settings->showTranslation = translation;
            m_settings->showTranslit = translit;
            updateReadingCombos();
            updateMenuChecks();
            rerender(true);
            return 0;
        }
        if (id == IDC_SEARCH_TRANSLATION
            && notification == CBN_SELCHANGE) {
            if (!m_lastSearchQuery.empty()
                && trimWide(controlText(m_searchEdit)) == m_lastSearchQuery
                && !m_searchJob) {
                doSearch();
            }
            return 0;
        }
        if (id == IDC_SEARCH_BUTTON && notification == BN_CLICKED) {
            if (m_searchJob) cancelSearch();
            else doSearch();
            return 0;
        }
        if (id >= IDM_PREV_SURA && id <= IDM_ABOUT) {
            executeCommand(id);
            return 0;
        }
        break;
    }
    case WM_NOTIFY:
        return handleNotify(lParam);
    case WM_CLOSE:
        DestroyWindow(m_hwnd);
        return 0;
    case WM_DESTROY:
        onDestroy();
        PostQuitMessage(0);
        return 0;
    default:
        if (message == showWindowMessage() && message != 0) {
            if (IsIconic(m_hwnd)) ShowWindow(m_hwnd, SW_RESTORE);
            else ShowWindow(m_hwnd, SW_SHOW);
            SetForegroundWindow(m_hwnd);
            return 0;
        }
        break;
    }
    return DefWindowProcW(m_hwnd, message, wParam, lParam);
}
