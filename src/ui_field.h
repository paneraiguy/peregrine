#pragma once
// Screens of Check-in, Trail, Library, Stores, Tools and the lock. ui_screens.cpp dispatches here.
#include "ui.h"
#include "fetch.h"

bool fieldScreen(Screen s);                  // is it one of these?
void fieldChange(Screen from, Screen to);    // opens and closes the card, the GPS and memory around an app
void fieldPrepare(Screen s);
void fieldDraw(Screen s);
void fieldKey(Screen s, const Key& k);
bool fieldStale(Screen s);                   // twice a second: draw again?
bool fieldFast(Screen s);                    // every loop: draw again?
Screen fieldBack(Screen s);                  // where Back goes; S_HOME from an app's first page
hall::App fieldApp(Screen s);
void fieldHome(hall::App a, char* headline, int hs, char* detail, int ds, bool& alert);
uint8_t fieldBadges();

// from ui_screens.cpp
void askText(const char* title, const char* prompt, const char* help, int max_len, const char* initial, Screen back, void (*done)(const char*));
void uiLock();                               // shows the lock screen, if there is a PIN
void uiUnlocked();
int  unreadCount();
void askDownload(FetchKind what);                 // Wi-Fi details, then a restart into fetchRun()
void askWifi();                                  // saves a network
void dlClear();                                  // forgets a Wi-Fi password that was typed but not used
bool fieldTyping();                               // a word is in the library's search box
bool radioReady();                                // or says why not (ui_screens.cpp)
bool fieldFullLight();                            // an SOS is flashing: no red filter over it
