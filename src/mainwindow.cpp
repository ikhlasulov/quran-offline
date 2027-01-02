#include "mainwindow.h"

#include "data_ids.h"
#include "localize.h"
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

const wchar_t *const kAppName = L"The Noble Quran";
const UINT kLazyLoadMessage = WM_APP + 41;
const UINT kSearchDoneMessage = WM_APP + 42;
const UINT kSearchProgressMessage = WM_APP + 43;

std::wstring searchHintText() {
    return tr(L"Несколько слов через пробел — должны встретиться все. "
              L"Регистр и «ё/е» не важны.",
              L"Separate words with spaces; all must match. "
              L"Case and ё/е are ignored.");
}

std::wstring searchPromptText() {
    return tr(L"Введите слово или фразу и нажмите „Найти“.",
              L"Enter a word or phrase and click “Search”.");
}

std::wstring searchBusyText() {
    return tr(L"Поиск…", L"Searching…");
}

std::wstring searchNotFoundText() {
    return tr(L"Ничего не найдено. Измените запрос или выберите другой перевод.",
              L"Nothing found. Change the query or choose another translation.");
}

const wchar_t *searchExamplesLinkText() {
    return uiEnglish()
        ? L"Examples: <a href=\"#0\">милосерд</a> · "
          L"<a href=\"#1\">прощение</a> · "
          L"<a href=\"#2\">Аллах</a>"
        : L"Например: <a href=\"#0\">милосерд</a> · "
          L"<a href=\"#1\">прощение</a> · "
          L"<a href=\"#2\">Аллах</a>";
}

const wchar_t *searchExampleQuery(int index) {
    // The embedded translations are Russian, so examples must search the
    // Russian corpus even when the interface language is English.
    static const wchar_t *const queries[3] = {
        L"милосерд", L"прощение", L"Аллах"};
    if (index < 0 || index >= 3) return L"";
    return queries[index];
}

#ifndef WC_LINK
#define WC_LINK L"SysLink"
#endif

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
    if ((GetWindowLongPtrW(control, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0) {
        HWND parent = GetParent(control);
        RECT rect{};
        if (parent && GetWindowRect(control, &rect)) {
            MapWindowPoints(nullptr, parent,
                            reinterpret_cast<POINT *>(&rect), 2);
            RedrawWindow(parent, &rect, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN
                             | RDW_UPDATENOW);
        }
    }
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

void addListColumn(HWND list, int index, const wchar_t *title, int width,
                   int fmt = LVCFMT_LEFT) {
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
    column.pszText = const_cast<wchar_t *>(title);
    column.cx = width;
    column.fmt = fmt;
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
    if (uiEnglish()) return count == 1 ? L"ayah" : L"ayahs";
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

struct ReaderScrollState {
    int wheelAccum = 0;
};

int readerVisibleLines(HWND hwnd) {
    const int lineCount =
        static_cast<int>(SendMessageW(hwnd, EM_GETLINECOUNT, 0, 0));
    if (lineCount <= 1) return 1;
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE;
    if (GetScrollInfo(hwnd, SB_VERT, &info) && info.nPage > 0
        && info.nMax > 0) {
        const double averageLineHeight =
            static_cast<double>(info.nMax) / static_cast<double>(lineCount);
        if (averageLineHeight > 0.0) {
            const int lines = static_cast<int>(
                static_cast<double>(info.nPage) / averageLineHeight);
            if (lines > 0) return lines;
        }
    }
    RECT rc{};
    GetClientRect(hwnd, &rc);
    return std::max(1, static_cast<int>(rc.bottom - rc.top) / 20);
}

// Handles wheel scrolling by whole lines so RichEdit's built-in smooth-scroll
// animation is not used (it stays enabled even when Windows animations are
// turned off).
void scrollReaderByWheel(HWND hwnd, WPARAM wParam, ReaderScrollState *state) {
    const int delta = static_cast<short>(HIWORD(wParam));
    if (delta == 0) return;
    UINT linesPerNotch = 3;
    if (!SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &linesPerNotch, 0)
        || linesPerNotch == 0) {
        linesPerNotch = 3;
    }
    const int linesPerStep = linesPerNotch == WHEEL_PAGESCROLL
        ? readerVisibleLines(hwnd)
        : static_cast<int>(linesPerNotch);
    int accum = (state ? state->wheelAccum : 0)
        + delta * std::max(1, linesPerStep);
    const int lines = accum / WHEEL_DELTA;
    if (state) state->wheelAccum = accum % WHEEL_DELTA;
    if (lines != 0) SendMessageW(hwnd, EM_LINESCROLL, 0, -lines);
}

// Asks the window to check whether more ayahs should be lazily loaded when
// the reading control is scrolled or navigated with the keyboard.
LRESULT CALLBACK readerSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                    LPARAM lParam, UINT_PTR idSubClass,
                                    DWORD_PTR refData) {
    if (message == WM_MOUSEWHEEL) {
        scrollReaderByWheel(hwnd, wParam,
                            reinterpret_cast<ReaderScrollState *>(refData));
        PostMessageW(GetParent(hwnd), kLazyLoadMessage, 0, 0);
        return 0;
    }
    if (message == WM_VSCROLL || message == WM_KEYDOWN
        || message == WM_LBUTTONUP) {
        PostMessageW(GetParent(hwnd), kLazyLoadMessage, 0, 0);
    } else if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, &readerSubclassProc, idSubClass);
        delete reinterpret_cast<ReaderScrollState *>(refData);
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

// Paints the SysLink background with the parent's system button face colour
// instead of the default white window background.
LRESULT CALLBACK linkSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                  LPARAM lParam, UINT_PTR idSubClass,
                                  DWORD_PTR) {
    if (message == WM_ERASEBKGND) {
        HDC dc = reinterpret_cast<HDC>(wParam);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        return 1;
    }
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, &linkSubclassProc, idSubClass);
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
    return L"TheNobleQuranMainWindow";
}

UINT MainWindow::showWindowMessage() {
    return RegisterWindowMessageW(L"TheNobleQuranShowWindow");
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
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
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
        0, className(), kAppName, WS_OVERLAPPEDWINDOW, x,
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
    updateMenuTexts();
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
    if (m_boldFont && m_boldFont != m_font) {
        DeleteObject(m_boldFont);
    }
    if (m_font
        && reinterpret_cast<HGDIOBJ>(m_font)
               != GetStockObject(DEFAULT_GUI_FONT)) {
        DeleteObject(m_font);
    }
    m_font = nullptr;
    m_boldFont = nullptr;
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
    auto createButton = [this](int id, const wchar_t *text,
                               bool defaultButton = false) {
        return CreateWindowExW(
            0, L"BUTTON", text,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
                | (defaultButton ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
            0, 0, 0, 0, m_hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_instance,
            nullptr);
    };
    m_tab = CreateWindowExW(
        0, WC_TABCONTROLW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0,
        m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TAB)),
        m_instance, nullptr);
    std::wstring tabTitles[2] = {tr(L"Чтение", L"Reading"),
                                 tr(L"Поиск", L"Search")};
    for (int i = 0; i < 2; ++i) {
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<wchar_t *>(tabTitles[i].c_str());
        TabCtrl_InsertItem(m_tab, i, &item);
    }
    TabCtrl_SetCurSel(m_tab, m_tabIndex);

    auto createStatic = [this](const wchar_t *text, DWORD style, int id = 0) {
        return CreateWindowExW(
            WS_EX_TRANSPARENT, L"STATIC", text,
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 0, 0,
            m_hwnd,
            id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
            m_instance, nullptr);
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

    // Reading tab: sidebar ---------------------------------------------------
    m_suraHeading = createStatic(
        tr(L"Суры", L"Suras").c_str(),
        SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, IDC_SURA_HEADING);
    m_filterLabel = createStatic(
        tr(L"Фильтр:", L"Filter:").c_str(),
        SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, IDC_FILTER_LABEL);
    m_suraFilterEdit = createEdit(
        IDC_SURA_FILTER,
        tr(L"номер или название", L"number or name").c_str(), 80, false);
    if (m_suraFilterEdit) {
        SetWindowSubclass(m_suraFilterEdit, &enterSubclassProc, 1,
                          IDC_SURA_FILTER_ACTIVATE);
    }
    m_suraCount = createStatic(L"",
                               SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                   | SS_ENDELLIPSIS,
                               IDC_SURA_COUNT);
    m_suraList = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT
            | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        0, 0, 0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SURA_LIST)),
        m_instance, nullptr);
    ListView_SetExtendedListViewStyle(
        m_suraList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    {
        const std::wstring numberTitle = tr(L"№", L"No.");
        const std::wstring suraTitle = tr(L"Сура", L"Sura");
        addListColumn(m_suraList, 0, numberTitle.c_str(), 36, LVCFMT_RIGHT);
        addListColumn(m_suraList, 1, suraTitle.c_str(), 180);
    }

    // Reading tab: main area ------------------------------------------------
    m_suraTitle = createStatic(L"", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                       | SS_ENDELLIPSIS,
                               IDC_SURA_TITLE);
    m_suraMeta = createStatic(L"", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                      | SS_ENDELLIPSIS,
                              IDC_SURA_META);
    m_btnPrevSura = createButton(
        IDC_READ_PREV, tr(L"‹ Сура", L"‹ Sura").c_str());
    m_btnNextSura = createButton(
        IDC_READ_NEXT, tr(L"Сура ›", L"Sura ›").c_str());
    m_lblTranslation = createStatic(
        tr(L"Перевод:", L"Translation:").c_str(),
        SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, IDC_LABEL_TRANSLATION);
    m_comboTranslation = createCombo(IDC_COMBO_TRANSLATION);
    if (m_comboTranslation) {
        std::vector<std::wstring> titles;
        if (m_quran) titles = translationTitles(*m_quran);
        for (const std::wstring &title : titles) {
            SendMessageW(m_comboTranslation, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(title.c_str()));
        }
    }

    const RECT emptyReaderRect{0, 0, 0, 0};
    m_reader = createReaderWindow(emptyReaderRect, true);

    // Search tab: one full-width column -------------------------------------
    m_lblQuery = createStatic(
        tr(L"Найти:", L"Find:").c_str(),
        SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, IDC_LABEL_QUERY);
    m_searchEdit = createEdit(
        IDC_SEARCH_EDIT,
        tr(L"Слово или часть слова…", L"Word or part of a word…").c_str(),
        200, false);
    if (m_searchEdit) {
        SetWindowSubclass(m_searchEdit, &enterSubclassProc, 1,
                          IDC_SEARCH_BUTTON);
    }
    m_searchButton = createButton(
        IDC_SEARCH_BUTTON, tr(L"Найти", L"Search").c_str(), true);
    m_searchScopeLabel = createStatic(
        tr(L"Перевод:", L"Translation:").c_str(),
        SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
        IDC_LABEL_SEARCH_TRANSLATION);
    m_searchTranslation = createCombo(IDC_SEARCH_TRANSLATION);
    m_searchHint = createStatic(searchHintText().c_str(),
                                SS_LEFT | SS_NOPREFIX, IDC_SEARCH_HINT);
    m_searchEmpty = createStatic(searchPromptText().c_str(),
                                 SS_LEFT | SS_NOPREFIX, IDC_SEARCH_EMPTY);
    m_searchExamplesLink = CreateWindowExW(
        0, WC_LINK, searchExamplesLinkText(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS, 0, 0, 0, 0,
        m_hwnd,
        reinterpret_cast<HMENU>(
            static_cast<INT_PTR>(IDC_SEARCH_EXAMPLES_LINK)),
        m_instance, nullptr);
    if (m_searchExamplesLink) {
        SetWindowSubclass(m_searchExamplesLink, &linkSubclassProc, 3, 0);
    }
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
    {
        const std::wstring ayahTitle = tr(L"Аят", L"Ayah");
        const std::wstring transTitle = tr(L"Перевод", L"Translation");
        const std::wstring snippetTitle = tr(L"Фрагмент", L"Snippet");
        addListColumn(m_searchList, 0, ayahTitle.c_str(), 70);
        addListColumn(m_searchList, 1, transTitle.c_str(), 160);
        addListColumn(m_searchList, 2, snippetTitle.c_str(), 400);
    }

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
    auto *scrollState = new ReaderScrollState();
    if (!SetWindowSubclass(reader, &readerSubclassProc, 2,
                           reinterpret_cast<DWORD_PTR>(scrollState))) {
        delete scrollState;
    }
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

    HWND controls[] = {
        m_tab, m_status, m_filterLabel, m_suraFilterEdit, m_suraCount,
        m_suraList, m_suraMeta, m_btnPrevSura, m_btnNextSura,
        m_lblTranslation, m_comboTranslation, m_reader, m_lblQuery,
        m_searchEdit, m_searchButton, m_searchScopeLabel, m_searchTranslation,
        m_searchHint, m_searchEmpty, m_searchExamplesLink, m_searchList,
    };
    for (HWND control : controls) {
        if (control) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_font),
                         TRUE);
        }
    }
    HWND boldControls[] = {m_suraHeading, m_suraTitle};
    for (HWND control : boldControls) {
        if (control) {
            SendMessageW(control, WM_SETFONT,
                         reinterpret_cast<WPARAM>(m_boldFont), TRUE);
        }
    }
}

void MainWindow::applyTabOrder() {
    // Rebuild the page z-order from bottom to top. The tab control window
    // covers the whole tab rectangle, so it sits at the very bottom; headings
    // and labels go above it, interactive controls on top. Keyboard traversal
    // follows z-order from top to bottom, so interactive controls are raised
    // in reverse tab order.
    std::vector<HWND> bottomToTop;
    auto add = [&bottomToTop](HWND w) {
        if (w) bottomToTop.push_back(w);
    };
    add(m_tab);
    add(m_suraHeading);
    add(m_filterLabel);
    add(m_suraCount);
    add(m_suraTitle);
    add(m_suraMeta);
    add(m_lblTranslation);
    add(m_lblQuery);
    add(m_searchScopeLabel);
    add(m_searchHint);
    add(m_searchEmpty);
    HWND interactive[] = {
        m_suraFilterEdit, m_suraList, m_btnPrevSura, m_btnNextSura,
        m_comboTranslation, m_reader, m_searchEdit, m_searchTranslation,
        m_searchButton, m_searchExamplesLink, m_searchList,
    };
    for (auto it = std::rbegin(interactive); it != std::rend(interactive);
         ++it) {
        add(*it);
    }
    for (HWND control : bottomToTop) {
        SetWindowPos(control, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void MainWindow::updateSearchVisibility() {
    const bool search = m_tabIndex == 1;
    const bool showList = search && m_searchState == SearchState::Found;
    const bool showEmpty = search && m_searchState != SearchState::Found;
    const bool showLink = search && m_searchState == SearchState::Idle;
    if (m_searchList) {
        ShowWindow(m_searchList, showList ? SW_SHOW : SW_HIDE);
    }
    if (m_searchEmpty) {
        ShowWindow(m_searchEmpty, showEmpty ? SW_SHOW : SW_HIDE);
    }
    if (m_searchExamplesLink) {
        ShowWindow(m_searchExamplesLink, showLink ? SW_SHOW : SW_HIDE);
    }
}

void MainWindow::setSearchState(SearchState state) {
    m_searchState = state;
    if (m_searchEmpty) {
        std::wstring text = searchPromptText();
        if (state == SearchState::Running) text = searchBusyText();
        else if (state == SearchState::Empty) text = searchNotFoundText();
        setControlText(m_searchEmpty, text);
    }
    updateSearchVisibility();
    layout();
    updateStatusBar();
}

void MainWindow::updateTabVisibility() {
    const bool reading = m_tabIndex == 0;
    HWND readingControls[] = {
        m_suraHeading, m_filterLabel, m_suraFilterEdit, m_suraCount,
        m_suraList, m_suraTitle, m_suraMeta, m_btnPrevSura, m_btnNextSura,
        m_lblTranslation, m_comboTranslation, m_reader,
    };
    HWND searchControls[] = {
        m_lblQuery, m_searchEdit, m_searchButton, m_searchScopeLabel,
        m_searchTranslation, m_searchHint,
    };
    for (HWND control : readingControls) {
        if (control) ShowWindow(control, reading ? SW_SHOW : SW_HIDE);
    }
    for (HWND control : searchControls) {
        if (control) ShowWindow(control, reading ? SW_HIDE : SW_SHOW);
    }
    updateSearchVisibility();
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
    const int tabY = sx(6);
    const int tabW = std::max(sx(100), width - tabX * 2);
    const int tabH = std::max(sx(100), height - statusHeight - tabY - sx(6));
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

    layoutReading(RECT{cx, cy, cx + cw, cy + ch});
    layoutSearch(RECT{cx, cy, cx + cw, cy + ch});
    updateReadingColumns();
    updateSearchColumns();

    m_minTrackWidth = sx(720);
    m_minTrackHeight = sx(500);
}

void MainWindow::layoutReading(const RECT &inner) {
    const int x = inner.left;
    const int y = inner.top;
    const int w = inner.right - inner.left;
    const int h = inner.bottom - inner.top;
    if (w <= 0 || h <= 0) return;

    HDC dc = GetDC(m_hwnd);
    const std::wstring filterLabelText = tr(L"Фильтр:", L"Filter:");
    const std::wstring transLabelText = tr(L"Перевод:", L"Translation:");
    const std::wstring prevMeasureText = tr(L"‹ Сура 114", L"‹ Sura 114");
    const std::wstring nextMeasureText = tr(L"Сура 114 ›", L"Sura 114 ›");
    const int fontHeight = dc ? measureFontHeight(dc, m_font) : sx(15);
    const int headingH = dc ? measureFontHeight(dc, m_boldFont) : sx(17);
    const int filterLabelW =
        dc ? measureTextWidth(dc, m_font, filterLabelText) + sx(6) : sx(58);
    const int transLabelW =
        dc ? measureTextWidth(dc, m_font, transLabelText) + sx(6) : sx(64);
    int maxTransW = sx(140);
    if (dc && m_quran) {
        for (const std::wstring &title : translationTitles(*m_quran)) {
            maxTransW = std::max(maxTransW,
                                 measureTextWidth(dc, m_font, title));
        }
    }
    const int transComboW =
        std::clamp(static_cast<int>(maxTransW * 130 / 100), sx(180),
                   sx(280));
    int prevTextW = sx(70);
    int nextTextW = sx(70);
    if (dc) {
        prevTextW = measureTextWidth(dc, m_font, prevMeasureText);
        nextTextW = measureTextWidth(dc, m_font, nextMeasureText);
    }
    if (dc) ReleaseDC(m_hwnd, dc);

    const int pad = sx(11);
    const int gap = sx(7);
    const int gapSide = sx(11);
    const int controlH = std::max(sx(23), fontHeight + sx(8));

    // Left sidebar: heading, filter row, counter, sura list.
    const int sideX = x + pad;
    const int sideW = std::clamp(static_cast<int>(w * 28 / 100), sx(240),
                                 sx(320));
    const int sideTop = y + pad;
    const int sideBottom = y + h - pad;
    MoveWindow(m_suraHeading, sideX, sideTop, sideW, headingH, TRUE);

    const int filterY = sideTop + headingH + gap;
    MoveWindow(m_filterLabel, sideX, filterY, filterLabelW, controlH, TRUE);
    MoveWindow(m_suraFilterEdit, sideX + filterLabelW, filterY,
               std::max(sx(60), sideW - filterLabelW), controlH, TRUE);

    const int countY = filterY + controlH + sx(4);
    const int countH = fontHeight + sx(2);
    MoveWindow(m_suraCount, sideX, countY, sideW, countH, TRUE);

    const int listY = countY + countH + gap;
    const int listH = std::max(sx(60), sideBottom - listY);
    MoveWindow(m_suraList, sideX, listY, sideW, listH, TRUE);

    // Main area: sura header, translation row, reader.
    const int mainX = sideX + sideW + gapSide;
    const int mainW = std::max(sx(200), x + w - pad - mainX);
    const int rightEdge = mainX + mainW;
    const int top = y + pad;
    const int titleH = headingH + sx(2);
    const int metaH = fontHeight + sx(2);
    const int headerH = std::max(controlH, titleH + sx(1) + metaH);
    const int navW =
        std::max(sx(75),
                 std::max(prevTextW, nextTextW) + sx(24));
    const int btnY = top + (headerH - controlH) / 2;
    const int nextX = rightEdge - navW;
    const int prevX = nextX - gap - navW;
    const int titleW = std::max(sx(100), prevX - gap - mainX);

    MoveWindow(m_suraTitle, mainX, top, titleW, titleH, TRUE);
    MoveWindow(m_suraMeta, mainX, top + titleH + sx(1), titleW, metaH, TRUE);
    MoveWindow(m_btnPrevSura, prevX, btnY, navW, controlH, TRUE);
    MoveWindow(m_btnNextSura, nextX, btnY, navW, controlH, TRUE);

    const int transY = top + headerH + gapSide;
    MoveWindow(m_lblTranslation, mainX, transY, transLabelW, controlH, TRUE);
    MoveWindow(m_comboTranslation, mainX + transLabelW, transY, transComboW,
               sx(160), TRUE);

    const int readerY = transY + controlH + gapSide;
    MoveWindow(m_reader, mainX, readerY, mainW,
               std::max(sx(120), y + h - pad - readerY), TRUE);
}

void MainWindow::layoutSearch(const RECT &inner) {
    const int x = inner.left;
    const int y = inner.top;
    const int w = inner.right - inner.left;
    const int h = inner.bottom - inner.top;
    if (w <= 0 || h <= 0) return;

    HDC dc = GetDC(m_hwnd);
    const std::wstring queryLabelText = tr(L"Найти:", L"Find:");
    const std::wstring scopeLabelText = tr(L"Перевод:", L"Translation:");
    const std::wstring allTranslationsText =
        tr(L"Все переводы", L"All translations");
    const std::wstring searchButtonText = tr(L"Найти", L"Search");
    const std::wstring cancelButtonText = tr(L"Отмена", L"Cancel");
    const std::wstring hintText = searchHintText();
    const int fontHeight = dc ? measureFontHeight(dc, m_font) : sx(15);
    const int queryLabelW =
        dc ? measureTextWidth(dc, m_font, queryLabelText) + sx(7) : sx(53);
    const int scopeLabelW =
        dc ? measureTextWidth(dc, m_font, scopeLabelText) + sx(7) : sx(65);
    int maxScopeW = sx(120);
    if (dc) {
        maxScopeW = std::max(
            maxScopeW, measureTextWidth(dc, m_font, allTranslationsText));
        if (m_quran) {
            for (const std::wstring &title : translationTitles(*m_quran)) {
                maxScopeW = std::max(maxScopeW,
                                     measureTextWidth(dc, m_font, title));
            }
        }
    }
    const int buttonTextW = dc
        ? std::max(measureTextWidth(dc, m_font, searchButtonText),
                   measureTextWidth(dc, m_font, cancelButtonText))
        : sx(60);
    const int hintH = dc ? std::max(fontHeight + sx(2),
                                    measureWrappedHeight(dc, m_font,
                                                         hintText, w - sx(22)))
                         : sx(20);
    int emptyH = fontHeight + sx(2);
    if (dc && m_searchEmpty) {
        emptyH = std::max(fontHeight + sx(2),
                          measureWrappedHeight(dc, m_font,
                                               controlText(m_searchEmpty),
                                               w - sx(22)));
    }
    if (dc) ReleaseDC(m_hwnd, dc);

    const int pad = sx(11);
    const int gap = sx(7);
    const int controlH = std::max(sx(23), fontHeight + sx(8));
    const int cx = x + pad;
    const int contentW = std::max(sx(200), w - pad * 2);
    const int rightEdge = cx + contentW;
    const int top = y + pad;

    // 1. Query row.
    const int buttonW =
        std::max(sx(75), buttonTextW + sx(24));
    MoveWindow(m_lblQuery, cx, top, queryLabelW, controlH, TRUE);
    const int editX = cx + queryLabelW;
    const int editW =
        std::max(sx(140), rightEdge - buttonW - gap - editX);
    MoveWindow(m_searchEdit, editX, top, editW, controlH, TRUE);
    MoveWindow(m_searchButton, rightEdge - buttonW, top, buttonW, controlH,
               TRUE);

    // 2. Scope row.
    const int scopeY = top + controlH + gap;
    const int scopeComboW =
        std::max(sx(180),
                 static_cast<int>(maxScopeW * 130 / 100));
    MoveWindow(m_searchScopeLabel, cx, scopeY, scopeLabelW, controlH, TRUE);
    MoveWindow(m_searchTranslation, cx + scopeLabelW, scopeY,
               std::min(scopeComboW, contentW - scopeLabelW), sx(160), TRUE);

    // 3. Short hint.
    const int hintY = scopeY + controlH + sx(4);
    MoveWindow(m_searchHint, cx, hintY, contentW, hintH, TRUE);

    // 4. Results area: list or empty state with SysLink examples.
    const int resultsY = hintY + hintH + gap;
    const int resultsH = std::max(sx(80), y + h - pad - resultsY);
    MoveWindow(m_searchList, cx, resultsY, contentW, resultsH, TRUE);
    MoveWindow(m_searchEmpty, cx, resultsY + sx(2), contentW, emptyH, TRUE);
    const int linkH = fontHeight + sx(8);
    MoveWindow(m_searchExamplesLink, cx, resultsY + sx(2) + emptyH + gap,
               contentW, linkH, TRUE);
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
    const int numberW = sx(36);
    ListView_SetColumnWidth(m_suraList, 0, numberW);
    ListView_SetColumnWidth(m_suraList, 1,
                            std::max(sx(80), listW - numberW));
}

void MainWindow::updateSearchColumns() {
    if (!m_searchList) return;
    RECT rc{};
    GetClientRect(m_searchList, &rc);
    const int listW = std::max(sx(240), static_cast<int>(rc.right - rc.left)
                                             - GetSystemMetrics(SM_CXVSCROLL)
                                             - sx(4));
    HDC dc = GetDC(m_hwnd);
    int maxTitleW = sx(110);
    if (dc && m_quran) {
        for (const std::wstring &title : translationTitles(*m_quran)) {
            maxTitleW = std::max(
                maxTitleW,
                measureTextWidth(dc, m_font,
                                 title + tr(L" (сноска)", L" (footnote)")));
        }
    }
    if (dc) ReleaseDC(m_hwnd, dc);
    const int ayahW = sx(70);
    const int transW =
        std::clamp(static_cast<int>(maxTitleW * 130 / 100), sx(120),
                   sx(280));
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
    updateStatusBar();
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

std::vector<std::string> MainWindow::uiTranslationKeys() const {
    if (m_quran) {
        std::vector<std::string> keys = m_quran->translationKeyList();
        if (!keys.empty()) return keys;
    }
    return QuranData::translationKeys();
}

void MainWindow::updateMenuTexts() {
    if (!m_hwnd) return;
    HMENU menu = GetMenu(m_hwnd);
    if (!menu) return;
    auto setText = [](HMENU parent, UINT item, BOOL byPosition,
                      const std::wstring &text) {
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_STRING;
        info.dwTypeData = const_cast<wchar_t *>(text.c_str());
        SetMenuItemInfoW(parent, item, byPosition, &info);
    };
    auto setPopup = [&](int pos, const wchar_t *ru, const wchar_t *en) {
        setText(menu, static_cast<UINT>(pos), TRUE, tr(ru, en));
    };
    auto setItem = [&](int popupPos, UINT id, const wchar_t *ru,
                       const wchar_t *en) {
        HMENU sub = GetSubMenu(menu, popupPos);
        if (!sub) return;
        setText(sub, id, FALSE, tr(ru, en));
    };

    setPopup(0, L"&Сура", L"&Sura");
    setItem(0, IDM_PREV_SURA, L"&Предыдущая", L"&Previous");
    setItem(0, IDM_NEXT_SURA, L"С&ледующая", L"&Next");
    setItem(0, IDM_RANDOM_AYAH, L"Случайный &аят", L"Random &Ayah");
    setItem(0, IDM_EXIT, L"В&ыход", L"E&xit");

    setPopup(1, L"П&равка", L"&Edit");
    setItem(1, IDM_FOCUS_SEARCH, L"&Найти\tCtrl+F", L"&Find\tCtrl+F");
    setItem(1, IDM_GOTO_AYAH, L"Перейти &к аяту…\tCtrl+G",
            L"&Go to Ayah…\tCtrl+G");

    setPopup(2, L"П&еревод", L"&Translation");
    HMENU transMenu = GetSubMenu(menu, 2);
    if (transMenu) {
        while (GetMenuItemCount(transMenu) > 0) {
            DeleteMenu(transMenu, 0, MF_BYPOSITION);
        }
        const std::vector<std::string> keys = uiTranslationKeys();
        const size_t maxItems = 100;
        for (size_t i = 0; i < keys.size() && i < maxItems; ++i) {
            const std::string &key = keys[i];
            std::wstring label;
            if (key == "kuliev") {
                label = tr(L"Эльмир &Кулиев", L"Elmir &Kuliev");
            } else if (key == "abuadel") {
                label = tr(L"&Абу Адель", L"&Abu Adel");
            } else if (key == "saadi") {
                label = tr(L"&Толкование ас-Саади",
                           L"As-&Saadi Commentary");
            } else if (key == "ibn") {
                label = tr(L"&Ибн Касир", L"&Ibn Kathir");
            } else {
                const TranslationInfo *info =
                    m_quran ? m_quran->translation(key) : nullptr;
                label = info && !info->title.empty() ? wide(info->title)
                                                     : wide(key);
            }
            AppendMenuW(transMenu, MF_STRING,
                        IDM_TRANS_BASE + static_cast<UINT>(i),
                        label.c_str());
        }
    }

    setPopup(3, L"&Вид", L"&View");
    setItem(3, IDM_VIEW_ARABIC, L"&Арабский", L"&Arabic");
    setItem(3, IDM_VIEW_TRANSLATION, L"&Перевод", L"&Translation");
    setItem(3, IDM_VIEW_TRANSLIT, L"&Транслитерация",
            L"&Transliteration");
    setItem(3, IDM_TOGGLE_FOOTNOTES, L"С&носки ас-Саади",
            L"&As-Saadi Footnotes");
    setItem(3, IDM_SETTINGS, L"&Настройки…", L"&Settings…");

    setPopup(4, L"С&правка", L"&Help");
    setItem(4, IDM_ABOUT_TRANSLATES, L"О &переводах",
            L"About &Translations");
    setItem(4, IDM_ABOUT, L"&О программе\tF1", L"&About\tF1");

    DrawMenuBar(m_hwnd);
    updateMenuChecks();
}

void MainWindow::updateColumnTitles() {
    auto setColumn = [](HWND list, int index, const std::wstring &text) {
        if (!list) return;
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT;
        column.iSubItem = index;
        column.pszText = const_cast<wchar_t *>(text.c_str());
        ListView_SetColumn(list, index, &column);
    };
    setColumn(m_suraList, 0, tr(L"№", L"No."));
    setColumn(m_suraList, 1, tr(L"Сура", L"Sura"));
    setColumn(m_searchList, 0, tr(L"Аят", L"Ayah"));
    setColumn(m_searchList, 1, tr(L"Перевод", L"Translation"));
    setColumn(m_searchList, 2, tr(L"Фрагмент", L"Snippet"));
}

void MainWindow::retranslateUi() {
    if (!m_hwnd) return;
    updateMenuTexts();

    if (m_tab) {
        std::wstring titles[2] = {tr(L"Чтение", L"Reading"),
                                  tr(L"Поиск", L"Search")};
        for (int i = 0; i < 2; ++i) {
            TCITEMW item{};
            item.mask = TCIF_TEXT;
            item.pszText = const_cast<wchar_t *>(titles[i].c_str());
            TabCtrl_SetItem(m_tab, i, &item);
        }
    }
    setControlText(m_suraHeading, tr(L"Суры", L"Suras"));
    setControlText(m_filterLabel, tr(L"Фильтр:", L"Filter:"));
    if (m_suraFilterEdit) {
        const std::wstring cue = tr(L"номер или название",
                                    L"number or name");
        SendMessageW(m_suraFilterEdit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(cue.c_str()));
    }
    setControlText(m_lblTranslation, tr(L"Перевод:", L"Translation:"));
    setControlText(m_lblQuery, tr(L"Найти:", L"Find:"));
    if (m_searchEdit) {
        const std::wstring cue = tr(L"Слово или часть слова…",
                                    L"Word or part of a word…");
        SendMessageW(m_searchEdit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(cue.c_str()));
    }
    setControlText(m_searchScopeLabel, tr(L"Перевод:", L"Translation:"));
    setControlText(m_searchHint, searchHintText());
    setControlText(m_searchExamplesLink, searchExamplesLinkText());
    setControlText(m_searchButton,
                   m_searchJob ? tr(L"Отмена", L"Cancel")
                               : tr(L"Найти", L"Search"));
    if (m_searchEmpty) {
        std::wstring text = searchPromptText();
        if (m_searchState == SearchState::Running) text = searchBusyText();
        else if (m_searchState == SearchState::Empty) {
            text = searchNotFoundText();
        }
        setControlText(m_searchEmpty, text);
    }
    updateColumnTitles();

    if (m_searchTranslation) {
        const int selected = static_cast<int>(
            SendMessageW(m_searchTranslation, CB_GETCURSEL, 0, 0));
        populateSearchCombo();
        if (selected >= 0) {
            SendMessageW(m_searchTranslation, CB_SETCURSEL,
                         static_cast<WPARAM>(selected), 0);
        }
    }

    updateSuraHeader();
    updateSuraNavButtons();
    populateSuraList();
    refreshSuraListSelection();
    refreshWindowTitle();
    updateStatusBar();
    updateMenuChecks();
    layout();
    RedrawWindow(m_hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void MainWindow::updateMenuChecks() {
    if (!m_hwnd || !m_settings) return;
    HMENU menu = GetMenu(m_hwnd);
    if (!menu) return;
    const std::vector<std::string> keys = uiTranslationKeys();
    size_t transIndex = 0;
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] == m_settings->translation) {
            transIndex = i;
            break;
        }
    }
    const UINT firstTransId = IDM_TRANS_BASE;
    const UINT lastTransId = firstTransId
        + static_cast<UINT>(std::max<size_t>(1, keys.size()) - 1);
    const UINT transId = firstTransId + static_cast<UINT>(transIndex);
    CheckMenuRadioItem(menu, firstTransId, lastTransId, transId,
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
    updateMenuState();
}

void MainWindow::updateMenuState() {
    if (!m_hwnd) return;
    HMENU menu = GetMenu(m_hwnd);
    if (!menu) return;
    const bool hasSura = m_hasSura && m_currentSuraNumber > 0;
    const UINT prevFlags = MF_BYCOMMAND
        | ((hasSura && m_currentSuraNumber > 1) ? MF_ENABLED : MF_GRAYED);
    const UINT nextFlags = MF_BYCOMMAND
        | ((hasSura && m_currentSuraNumber < 114) ? MF_ENABLED : MF_GRAYED);
    EnableMenuItem(menu, IDM_PREV_SURA, prevFlags);
    EnableMenuItem(menu, IDM_NEXT_SURA, nextFlags);
}

void MainWindow::updateReadingCombos() {
    if (!m_settings) return;
    const std::vector<std::string> keys = uiTranslationKeys();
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
                   tr(L"Показано: ", L"Shown: ")
                       + std::to_wstring(m_visibleSuras.size())
                       + tr(L" из ", L" of ")
                       + std::to_wstring(suras.size()));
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

    std::wstring meta = std::to_wstring(info->ayahCount) + L" "
        + ayahWord(info->ayahCount);
    if (info->revelation == "medinan") {
        meta += tr(L" · мединская", L" · Medinan");
    } else if (info->revelation == "meccan") {
        meta += tr(L" · мекканская", L" · Meccan");
    }
    setControlText(m_suraMeta, meta);
}

void MainWindow::updateSuraNavButtons() {
    if (m_btnPrevSura) {
        if (m_currentSuraNumber > 1) {
            const std::wstring text = tr(L"‹ Сура ", L"‹ Sura ")
                + std::to_wstring(m_currentSuraNumber - 1);
            SetWindowTextW(m_btnPrevSura, text.c_str());
            EnableWindow(m_btnPrevSura, TRUE);
        } else {
            const std::wstring text = tr(L"‹ Сура", L"‹ Sura");
            SetWindowTextW(m_btnPrevSura, text.c_str());
            EnableWindow(m_btnPrevSura, FALSE);
        }
    }
    if (m_btnNextSura) {
        if (m_currentSuraNumber > 0 && m_currentSuraNumber < 114) {
            const std::wstring text = tr(L"Сура ", L"Sura ")
                + std::to_wstring(m_currentSuraNumber + 1) + L" ›";
            SetWindowTextW(m_btnNextSura, text.c_str());
            EnableWindow(m_btnNextSura, TRUE);
        } else {
            const std::wstring text = tr(L"Сура ›", L"Sura ›");
            SetWindowTextW(m_btnNextSura, text.c_str());
            EnableWindow(m_btnNextSura, FALSE);
        }
    }
    updateMenuState();
}

void MainWindow::populateSearchCombo() {
    if (!m_searchTranslation || !m_quran) return;
    std::vector<std::wstring> titles = translationTitles(*m_quran);
    titles.push_back(tr(L"Все переводы", L"All translations"));
    SendMessageW(m_searchTranslation, CB_RESETCONTENT, 0, 0);
    for (const std::wstring &title : titles) {
        SendMessageW(m_searchTranslation, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(title.c_str()));
    }
    const std::vector<std::string> keys = uiTranslationKeys();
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
    if (m_tabIndex == 0) {
        if (m_hasSura) {
            const SuraInfo *info =
                m_quran ? m_quran->suraInfo(m_currentSuraNumber) : nullptr;
            const int total = info && info->ayahCount > 0 ? info->ayahCount : 0;
            text = tr(L"Аят ", L"Ayah ") + std::to_wstring(m_currentAyah)
                + tr(L" из ", L" of ") + std::to_wstring(total);
        }
    } else {
        switch (m_searchState) {
        case SearchState::Idle:
            text = tr(L"Введите запрос", L"Enter a query");
            break;
        case SearchState::Running:
            text = tr(L"Поиск…", L"Searching…");
            break;
        case SearchState::Found:
            text = tr(L"Найдено: ", L"Found: ")
                + std::to_wstring(m_searchResults.size());
            break;
        case SearchState::Empty:
            text = tr(L"Ничего не найдено", L"Nothing found");
            break;
        }
    }
    SendMessageW(m_status, SB_SETTEXTW, 0,
                 reinterpret_cast<LPARAM>(text.c_str()));
}

void MainWindow::refreshWindowTitle() {
    if (!m_hwnd) return;
    std::wstring title = kAppName;
    if (m_hasSura) {
        const SuraInfo *info =
            m_quran ? m_quran->suraInfo(m_currentSuraNumber) : nullptr;
        std::wstring name;
        if (info && !info->nameTranslit.empty()) name = wide(info->nameTranslit);
        else if (info && !info->nameRussian.empty()) name = wide(info->nameRussian);
        else name = tr(L"Сура ", L"Sura ")
            + std::to_wstring(m_currentSuraNumber);
        title = name + L" — " + kAppName;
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
                tr(L"Не удалось загрузить суру ",
                   L"Could not load sura ")
                + std::to_wstring(number) + L".\n"
                + (error.empty() ? std::wstring() : wide(error));
            MessageBoxW(m_hwnd, message.c_str(), kAppName,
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
                    tr(L"Не удалось загрузить суру ",
                       L"Could not load sura ")
                    + std::to_wstring(m_currentSuraNumber) + L".\n"
                    + (error.empty() ? std::wstring() : wide(error));
                MessageBoxW(m_hwnd, message.c_str(), kAppName,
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
    const bool languageChanged =
        before.language != m_settings->language;
    const bool translationChanged =
        before.translation != m_settings->translation;
    const bool changed = translationChanged
        || before.showArabic != m_settings->showArabic
        || before.showTranslation != m_settings->showTranslation
        || before.showTranslit != m_settings->showTranslit
        || before.arabicSize != m_settings->arabicSize
        || before.translationSize != m_settings->translationSize
        || before.footnotes != m_settings->footnotes;
    if (languageChanged) setUiLanguage(m_settings->language);
    updateReadingCombos();
    updateMenuChecks();
    if (translationChanged) populateSearchCombo();
    if (changed) rerender(true);
    saveSettings();
    if (languageChanged) retranslateUi();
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
        SetWindowTextW(m_searchButton,
                       tr(L"Найти", L"Search").c_str());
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
        updateSearchColumns();
        setSearchState(total == 0 ? SearchState::Empty
                                  : SearchState::Found);
    } else if (cancelled) {
        m_searchResults.clear();
        ListView_SetItemCountEx(m_searchList, 0, 0);
        m_lastSearchQuery.clear();
        m_lastSearchQueryUtf8.clear();
        setSearchState(SearchState::Idle);
    } else {
        m_searchResults.clear();
        ListView_SetItemCountEx(m_searchList, 0, 0);
        setSearchState(SearchState::Idle);
        const std::wstring message = tr(L"Не удалось выполнить поиск.\n",
                                        L"Search failed.\n")
            + (job->error.empty() ? std::wstring() : wide(job->error));
        MessageBoxW(m_hwnd, message.c_str(), kAppName,
                    MB_OK | MB_ICONERROR);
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
        setSearchState(SearchState::Idle);
        SetFocus(m_searchEdit);
        return;
    }
    const int sel = static_cast<int>(
        SendMessageW(m_searchTranslation, CB_GETCURSEL, 0, 0));
    const int keyCount = static_cast<int>(uiTranslationKeys().size());
    const int translationIndex =
        (sel >= 0 && sel < keyCount) ? sel : -1;
    SearchJob *job = new SearchJob;
    job->window = this;
    job->query = utf8(query);
    job->queryWide = query;
    job->translationIndex = translationIndex;
    m_searchJob = job;
    m_searchResults.clear();
    ListView_SetItemCountEx(m_searchList, 0, 0);
    setSearchState(SearchState::Running);
    if (m_searchButton) {
        SetWindowTextW(m_searchButton, tr(L"Отмена", L"Cancel").c_str());
        EnableWindow(m_searchButton, TRUE);
    }
    m_searchThread = CreateThread(nullptr, 0, &MainWindow::searchThreadProc,
                                  job, 0, nullptr);
    if (!m_searchThread) {
        m_searchJob = nullptr;
        delete job;
        if (m_searchButton) {
            SetWindowTextW(m_searchButton, tr(L"Найти", L"Search").c_str());
        }
        setSearchState(SearchState::Idle);
        MessageBoxW(
            m_hwnd,
            tr(L"Не удалось запустить поиск.\n"
               L"Закройте программу и запустите её снова.",
               L"Could not start the search.\n"
               L"Close the program and start it again.")
                .c_str(),
            kAppName, MB_OK | MB_ICONERROR);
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
    const std::vector<std::string> transKeys = uiTranslationKeys();
    if (id >= IDM_TRANS_BASE) {
        const size_t index =
            static_cast<size_t>(id - IDM_TRANS_BASE);
        if (index < transKeys.size() && index < 100) {
            const std::string &key = transKeys[index];
            if (m_settings->translation != key) {
                m_settings->translation = key;
                updateReadingCombos();
                updateMenuChecks();
                populateSearchCombo();
                rerender(true);
            }
            return;
        }
    }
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
        tr(L"Не удалось сохранить параметры:\n",
           L"Could not save settings:\n")
        + m_settingsPath + L"\n\n" + error;
    MessageBoxW(m_hwnd, message.c_str(), kAppName,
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
                    if (result.hint) {
                        text += tr(L" (сноска)", L" (footnote)");
                    }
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
    if (header->hwndFrom == m_searchExamplesLink
        && (header->code == NM_CLICK || header->code == NM_RETURN)) {
        auto *link = reinterpret_cast<NMLINK *>(lParam);
        if (link) {
            const int index = link->item.iLink;
            if (index >= 0 && index < 3) {
                runSearchExample(searchExampleQuery(index));
            }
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
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
        wchar_t className[64] = L"";
        if (control) GetClassNameW(control, className, 64);
        const bool windowBackground =
            message == WM_CTLCOLOREDIT
            || _wcsnicmp(className, L"RICHEDIT", 8) == 0
            || _wcsicmp(className, L"EDIT") == 0;
        if (windowBackground) {
            SetBkMode(dc, OPAQUE);
            SetBkColor(dc, GetSysColor(COLOR_WINDOW));
            SetTextColor(dc, GetSysColor(
                control && !IsWindowEnabled(control)
                    ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
            return reinterpret_cast<LRESULT>(
                GetSysColorBrush(COLOR_WINDOW));
        }
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(
            control && !IsWindowEnabled(control)
                ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
    }
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(
            control && !IsWindowEnabled(control)
                ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
    }
    case WM_SIZE:
        onSize(LOWORD(lParam), HIWORD(lParam));
        return 0;
    case kLazyLoadMessage:
        maybeLoadMoreAyahs();
        return 0;
    case kSearchProgressMessage:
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
        if (id == IDC_READ_PREV && notification == BN_CLICKED) {
            executeCommand(IDM_PREV_SURA);
            return 0;
        }
        if (id == IDC_READ_NEXT && notification == BN_CLICKED) {
            executeCommand(IDM_NEXT_SURA);
            return 0;
        }
        if (id == IDC_COMBO_TRANSLATION && notification == CBN_SELCHANGE) {
            const int sel = static_cast<int>(
                SendMessageW(m_comboTranslation, CB_GETCURSEL, 0, 0));
            const std::vector<std::string> keys = uiTranslationKeys();
            if (sel >= 0 && sel < static_cast<int>(keys.size())
                && m_settings->translation != keys[static_cast<size_t>(sel)]) {
                m_settings->translation = keys[static_cast<size_t>(sel)];
                updateMenuChecks();
                populateSearchCombo();
                rerender(true);
            }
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
        if ((id >= IDM_PREV_SURA && id <= IDM_ABOUT)
            || (id >= IDM_TRANS_BASE
                && id < IDM_TRANS_BASE + 100)) {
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
