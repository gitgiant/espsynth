// Proof of concept: how fast is the CrowPanel 5.79" e-paper (792 x 272, two SSD1683), and how
// does it look after many partial updates? Prints timings on serial (115200) and on the panel.
// Pins from Elecrow's README; GPIO 7 switches the panel's power.
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>

const int PIN_SCK = 12, PIN_MOSI = 11, PIN_RES = 47, PIN_DC = 46, PIN_CS = 45, PIN_BUSY = 48;
const int PIN_PANEL_POWER = 7;

GxEPD2_BW<GxEPD2_579_GDEY0579T93, GxEPD2_579_GDEY0579T93::HEIGHT>
  display(GxEPD2_579_GDEY0579T93(PIN_CS, PIN_DC, PIN_RES, PIN_BUSY));

const int W = 792, H = 272;

void text(int x, int y, const GFXfont* f, const String& s) {
  display.setFont(f);
  display.setCursor(x, y);
  display.print(s);
}

// One update of a box, timed. The box is cleared, drawn by `draw`, and sent as a partial update.
template <typename F> uint32_t partialBox(int x, int y, int w, int h, F draw) {
  display.fillRect(x, y, w, h, GxEPD_WHITE);
  draw();
  uint32_t t = millis();
  display.displayWindow(x, y, w, h);
  return millis() - t;
}

void knobBox(int i, int value) {
  int x = 16 + i * 154, y = 150, w = 144, h = 106;
  display.drawRect(x, y, w, h, GxEPD_BLACK);
  text(x + 8, y + 22, &FreeSans9pt7b, String("Knob ") + (i + 1));
  text(x + 8, y + 72, &FreeSansBold24pt7b, String(value));
  display.fillRect(x + 8, y + 86, (w - 16) * value / 127, 10, GxEPD_BLACK);
  display.drawRect(x + 8, y + 86, w - 16, 10, GxEPD_BLACK);
}

void mockScreen(const int* v) {
  display.fillScreen(GxEPD_WHITE);
  text(16, 44, &FreeSansBold24pt7b, "Glass Pad");
  text(16, 76, &FreeSansBold12pt7b, "Ch 3   Wavetable   120.0 bpm");
  text(16, 104, &FreeSans9pt7b, "Song: Beethoven - Moonlight 1      Pattern 2      Song mode");
  display.drawFastHLine(0, 124, W, GxEPD_BLACK);
  for (int i = 0; i < 5; i++) knobBox(i, v[i]);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  pinMode(PIN_PANEL_POWER, OUTPUT);
  digitalWrite(PIN_PANEL_POWER, HIGH);
  delay(50);
  SPI.begin(PIN_SCK, -1, PIN_MOSI, PIN_CS);
  display.init(0, true, 10, false);
  display.setRotation(0);
  display.setTextColor(GxEPD_BLACK);
  Serial.printf("\nPOC start: panel %d x %d\n", display.width(), display.height());

  // A: full refresh of a test picture.
  display.fillScreen(GxEPD_WHITE);
  display.drawRect(0, 0, W, H, GxEPD_BLACK);
  display.drawRect(2, 2, W - 4, H - 4, GxEPD_BLACK);
  text(20, 60, &FreeSansBold24pt7b, "CrowPanel 5.79 test");
  for (int x = 0; x < W; x += 8) display.drawFastVLine(x, 200, (x % 64 == 0) ? 40 : 16, GxEPD_BLACK);
  for (int i = 0; i < 16; i++) for (int j = 0; j < 4; j++)
    if ((i + j) & 1) display.fillRect(20 + i * 16, 90 + j * 16, 16, 16, GxEPD_BLACK);
  display.drawLine(380, 30, 412, 30, GxEPD_BLACK);   // across the seam between the two chips
  text(420, 110, &FreeSansBold12pt7b, "seam at x = 396");
  uint32_t t = millis();
  display.display(false);
  uint32_t fullMs = millis() - t;
  Serial.printf("A full refresh: %u ms\n", fullMs);
  delay(1500);

  // B: partial update of a small box, 10 times.
  uint32_t sum = 0, worst = 0;
  for (int n = 0; n < 10; n++) {
    uint32_t ms = partialBox(560, 20, 200, 64, [&] {
      display.drawRect(560, 20, 200, 64, GxEPD_BLACK);
      text(572, 66, &FreeSansBold24pt7b, String(n * 111));
    });
    sum += ms; worst = max(worst, ms);
  }
  uint32_t smallMs = sum / 10;
  Serial.printf("B partial 200x64: avg %u ms, worst %u ms\n", smallMs, worst);

  // C: partial update of the whole screen, 3 times.
  int v[5] = {0, 32, 64, 96, 127};
  sum = 0;
  for (int n = 0; n < 3; n++) {
    for (int i = 0; i < 5; i++) v[i] = (v[i] + 17) % 128;
    mockScreen(v);
    t = millis();
    display.display(true);
    sum += millis() - t;
  }
  uint32_t wholeMs = sum / 3;
  Serial.printf("C partial whole screen: avg %u ms\n", wholeMs);

  // E: the mock synth screen, one knob box changing as fast as the panel allows, for 15 s.
  int updates = 0;
  t = millis();
  while (millis() - t < 15000) {
    int i = 2, x = 16 + i * 154;
    v[i] = (v[i] + 3) % 128;
    partialBox(x, 150, 144, 106, [&] { knobBox(i, v[i]); });
    updates++;
  }
  uint32_t knobMs = (millis() - t) / updates;
  Serial.printf("E one knob box (144x106): %d updates in 15 s, %u ms each\n", updates, knobMs);

  // Two boxes that lie on either side of the seam, updated together.
  sum = 0;
  for (int n = 0; n < 5; n++) {
    v[2] = (v[2] + 9) % 128; v[3] = (v[3] + 9) % 128;
    display.fillRect(324, 150, 298, 106, GxEPD_WHITE);
    knobBox(2, v[2]); knobBox(3, v[3]);
    t = millis();
    display.displayWindow(324, 150, 298, 106);
    sum += millis() - t;
  }
  uint32_t seamMs = sum / 5;
  Serial.printf("E two boxes across the seam (298x106): %u ms each\n", seamMs);

  // D: ghosting. 50 partial updates of a number in the title area, no full refresh after.
  for (int n = 1; n <= 50; n++)
    partialBox(0, 0, W, 122, [&] { text(16, 80, &FreeSansBold24pt7b, String("Ghost test ") + n * 173 % 1000); });
  partialBox(0, 0, W, 122, [&] {
    text(16, 28, &FreeSansBold12pt7b, String("Full ") + fullMs + " ms   small box " + smallMs + " ms   whole " + wholeMs + " ms");
    text(16, 62, &FreeSansBold12pt7b, String("Knob box ") + knobMs + " ms   two boxes " + seamMs + " ms");
    text(16, 96, &FreeSans9pt7b, "After 50 partial updates of this area with no full refresh: look for ghosts here.");
  });
  Serial.println("POC done");
  display.hibernate();
}

void loop() { delay(1000); }
