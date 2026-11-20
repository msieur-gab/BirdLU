// The e-paper (200×200, black and white): Waveshare's driver (src/display) drawn through an Adafruit GFX canvas.
#pragma once

void screenBegin();                                          // power on, first full refresh (white)
void screenBird();                                           // Gab's bird, white in a circle on black (bird_image.h)
void screenQr(const char* qrText, const char* caption);     // a QR code (to listen, or to join the Wi-Fi and send)
