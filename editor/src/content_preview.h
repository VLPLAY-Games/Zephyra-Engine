#pragma once
#include <string>
#include "zephyra/audio.h"
void content_preview_open(const std::string &path);
void content_preview_panel();
void content_preview_shutdown();
void content_audio_toggle(const std::string &path);
bool content_audio_playing(const std::string &path);
void content_audio_controls();

void content_preview_poll();

void content_audio_preview(const std::string &path,ZAudioPlay settings);
