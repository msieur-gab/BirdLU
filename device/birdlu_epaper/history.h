// Every message ever sent to the board, kept in its own memory (LittleFS, /messages.txt), one per line:
// "<unix time from the phone, 0 if unknown>\t<text>". Append only: nothing is ever removed (Gab, 20 Nov: "I want to
// keep the history of all the messages that were sent").
#pragma once
#include <Arduino.h>

bool historyBegin();                               // mount (format the first time), index the lines
bool historyAdd(const String& text, uint32_t when); // false when the memory is full
int historyCount();
String historyAt(int i);                           // the text of message i
size_t historyFreeBytes();
