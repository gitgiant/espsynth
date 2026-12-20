// What a 4-digit number display shows for a value, as text: up to four digits, right-aligned
// with spaces, with at most one '.' (which lights the dot of the digit before it) and a leading
// '-'. No hardware in here, so it can be checked on a PC.
#pragma once

// As many decimals as fit and mean something: 0.50, 12.5, 440, -3.25, -12.5. From 10000 up it
// counts thousands (16000 is 16.0). `whole` is for values that only take whole numbers.
// `out` needs room for 6 characters and the end mark.
void segText(float value, bool whole, char *out);

// A choice's number for a display: the label itself when it is a number ("-2", "+1", "60"),
// else its place in the list from 1. `choices` is the list split by |.
int segChoice(const char *choices, int index);
