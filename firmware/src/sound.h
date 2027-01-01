#pragma once
// The speaker: ES8311 codec and NS4150B amplifier on the controller board (pins.h), fed over I2S from its own task, so
// nothing else ever waits for it. What plays and when is model/sound_policy.*; the samples are model/sound_stream.*.
//
// Everything is set up when a sound starts and given back when it ends: the amplifier is off otherwise (no hiss, no
// current), and about 10 KB of internal RAM are in use only meanwhile. Any failure leaves the board silent and nothing more.
// Call from the loop task.
#include <stdint.h>

#include "model/sound_policy.h"
#include "model/team_map.h"

void soundBegin();                        // early in setup(): amplifier off, GPIO 43 taken from the boot console
Sound soundOwn(Sound s, Team t);          // the board's own sound in the place of `s` for that team, `s` if it has none
bool soundHasOwn();                       // it has one for some team
bool soundPlay(Sound s, const char *why); // replaces what plays. false: refused (an update is installing, no memory)
void soundStop();                         // fades out
void soundSetVolume(int pct);             // 10..100, every loop pass; also heard in a sound that plays
Sound soundPlaying();                     // also one that was accepted and is about to start
void soundPrintHardware();                // the second half of serial `N`: codec, last sound, free memory
