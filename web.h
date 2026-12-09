// The web page (port 80), its WebSocket (port 81) and firmware updates over Wi-Fi.
#pragma once
#include <stdint.h>

void webStart();
void webLoop();
// Tell open pages that a parameter changed. `exceptClient` is the page that made the change.
void webSendParam(int channel, int id, float value, int exceptClient = -1);
