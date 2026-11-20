// The board's own Wi-Fi: an access point named after the board, a captive portal (every address answers with the
// Send page, so phones open it on joining), and POST /say to sing a message.
#pragma once
#include <Arduino.h>

// onSay gets the text, the phone's clock (unix seconds, 0 if not sent) and fills the reply shown on the page
void netBegin(const char* ssid, const char* password, void (*onSay)(const String& text, uint32_t when, String& reply));
void netLoop();
