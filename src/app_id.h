#pragma once

// Name of the program for Windows: install folder, registry, Start menu and settings.
// Only the test build changes it (build.ps1 -Prueba), so that installing, updating and uninstalling can be tried
// without touching the Pachiri you use every day.
#ifdef PACHIRI_TEST_BUILD
#define PACHIRI_APP_ID L"PachiriPrueba"
#else
#define PACHIRI_APP_ID L"Pachiri"
#endif
