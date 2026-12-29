#include <string>
#pragma once
void content_browser_poll();
void content_browser_shutdown();

bool content_browser_working();

void content_browser_cancel();

// Read-only indexing does not lock editing; mutations retain transaction isolation.
bool content_browser_editing_locked();

// Explicit GUI regression mode; no effect during ordinary editor sessions.
void content_browser_smoke_input();
void content_browser_smoke_frame();
void content_browser_reindex();

bool content_browser_owns_keyboard();

void content_browser_request_move(const std::string &source,const std::string &destination);
