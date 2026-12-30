#pragma once
// The board's web server at http://<name>.local (port 80). "/" is the settings page (firmware/data/, compiled into the
// app image), /api/* its API (model/settings_api.*). /dev, not linked from it, has buttons for the serial commands, a
// command box and a live copy of the console. Starts once WiFi is connected and WiFiManager's portal (also port 80) is
// closed.
// Main-loop task only.

#include "model/brightness.h"

void webctlLoop();   // call every loop(); handlers run here, so commands run on the loop task like serial ones

// Defined in main.cpp: the one command entry shared by serial and the web page ("m …", "a …", "u", "u!", "D …",
// or a single-key command).
void runCommand(const char *line);

// Defined in main.cpp: the brightness in use and why, for the API.
BrightnessNow boardBrightness();
