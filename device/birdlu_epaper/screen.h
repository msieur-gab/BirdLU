// The e-paper (200×200, black and white): Waveshare's driver (src/display) drawn through an Adafruit GFX canvas.
#pragma once

void screenBegin();                                          // power on, first full refresh (white)
void screenBird(int volumeBars);                             // Gab's bird, white in a circle on black (bird_image.h);
                                                             // volumeBars 0-3 adds the volume sign, -1 none
void screenQr(const char* qrText, const char* caption);     // a QR code (to listen, or to join the Wi-Fi and send)
