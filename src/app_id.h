#pragma once

// ZenithView Windows identity. Human-readable names are distinct from file and registry IDs.
// These literals are shared with the resource compiler and the UTF-8 mpv API.
#ifdef ZENITH_TEST_BUILD
#define ZENITH_ID "ZenithViewPrueba"
#define ZENITH_NAME "ZenithView Prueba"
#define ZENITH_UPDATE_PRODUCT "Zenith View Prueba"
#define ZENITH_EXE "ZenithViewPrueba.exe"
#else
#define ZENITH_ID "ZenithView"
#define ZENITH_NAME "ZenithView"
// Keep this VERSIONINFO value. The updater verifies it before replacing an installation.
#define ZENITH_UPDATE_PRODUCT "Zenith View"
#define ZENITH_EXE "ZenithView.exe"
#endif

#define ZENITH_DESCRIPTION "Visor de fotos y reproductor de vídeo y música para Windows."

#ifndef RC_INVOKED
#define ZENITH_WIDE_(s) L##s
#define ZENITH_WIDE(s) ZENITH_WIDE_(s)
#define ZENITH_APP_ID ZENITH_WIDE(ZENITH_ID)
#define ZENITH_TITLE ZENITH_WIDE(ZENITH_NAME)
#define ZENITH_FILENAME ZENITH_WIDE(ZENITH_EXE)
#define ZENITH_WINDOW ZENITH_APP_ID L"Window"
#endif
