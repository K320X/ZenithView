#pragma once

// Windows identity of the fork. Human-readable names are distinct from file and registry IDs.
// These literals are shared with the resource compiler and the UTF-8 mpv API.
#ifdef PACHIRI_TEST_BUILD
#define ZENITH_ID "ZenithViewPrueba"
#define ZENITH_NAME "ZenithView Prueba"
#define ZENITH_UPDATE_PRODUCT "Zenith View Prueba"
#define ZENITH_EXE "ZenithViewPrueba.exe"
#else
#define ZENITH_ID "ZenithView"
#define ZENITH_NAME "ZenithView"
// Version 1.0.3 and older verify this VERSIONINFO field before updating.
#define ZENITH_UPDATE_PRODUCT "Zenith View"
#define ZENITH_EXE "ZenithView.exe"
#endif

#ifndef RC_INVOKED
#define PACHIRI_WIDE_(s) L##s
#define PACHIRI_WIDE(s) PACHIRI_WIDE_(s)
#define PACHIRI_APP_ID PACHIRI_WIDE(ZENITH_ID)
#define ZENITH_TITLE PACHIRI_WIDE(ZENITH_NAME)
#define ZENITH_FILENAME PACHIRI_WIDE(ZENITH_EXE)
#define ZENITH_WINDOW PACHIRI_APP_ID L"Window"
#endif
