// The numpad over Bluetooth Low Energy (blepad.cpp), in builds made with BLEPAD=1.
#pragma once
#include <Arduino.h>
void blepadStart();
String blepadText();   // for the title bar
void blepadLoop();       // from loop(): does what M1-M4 asked for
void blepadLock(bool on);   // around every call of padplay.h
