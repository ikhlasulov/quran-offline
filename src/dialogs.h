#pragma once

#include <string>
#include <vector>

#include "quran.h"
#include "settings.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

struct DialogHost {
    HINSTANCE instance = nullptr;
    HWND owner = nullptr;
    AppSettings *settings = nullptr;
    const QuranData *quran = nullptr;
};

struct GotoRequest {
    int sura = 1;
    int ayah = 1;
};

std::vector<std::wstring> translationTitles(const QuranData &quran);

bool showGotoDialog(const DialogHost &host, int currentSura, int currentAyah,
                    GotoRequest &out);
bool showSettingsDialog(const DialogHost &host);
void showAboutTranslatesDialog(const DialogHost &host);
void showAboutDialog(const DialogHost &host);
