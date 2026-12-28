#pragma once
// Downloads library topics or maps to the SD card, or checks for anything new (nothing happens unless asked). Needs more memory than the mesh leaves, so it runs on its own: the Library app
// asks for it, the device restarts into fetchRun() before anything else is started, and restarts again when done.
#include <Arduino.h>

enum FetchKind : uint8_t { FETCH_LIBRARY, FETCH_UPDATES, FETCH_MAPS };
void fetchRequest(const char* ssid, const char* pass, FetchKind what);   // restarts. The Wi-Fi details live only in memory, for one try
bool fetchPending();
void libraryRecover();                                    // card mounted: finishes or undoes an update that was cut short
void mapsRecover();                                       // card mounted: the same for a map
bool ownLayout();                                         // the flash is laid out as our own image does it, no launcher
void fetchRun(bool lent);                                          // never returns
const char* fetchResult();                                // once after the restart: what happened, or ""
