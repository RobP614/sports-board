#pragma once
// LAN web control page at http://sports-board.local (port 80): buttons for the serial commands, a command box and
// a live copy of the console. Starts once WiFi is connected and WiFiManager's portal (also port 80) is closed.
// Main-loop task only.

void webctlLoop();   // call every loop(); handlers run here, so commands run on the loop task like serial ones

// Defined in main.cpp: the one command entry shared by serial and the web page ("m …", "a …", "u", "u!", "D …",
// or a single-key command).
void runCommand(const char *line);
