// The e-paper (200×200, black and white): Waveshare's driver (src/display) drawn through an Adafruit GFX canvas.
#pragma once

void screenBegin();                                          // power on, first full refresh (white)
// Gab's bird, white in a circle on black (bird_image.h); volumeBars 0-3 adds the volume sign (top left, -1 none),
// batteryBars 0-4 the battery (top right, -1 none)
void screenBird(int volumeBars, int batteryBars);
void screenQr(const char* qrText, const char* caption);     // a QR code (to listen, or to join the Wi-Fi and send)
