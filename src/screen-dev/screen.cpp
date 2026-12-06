#include <M5Cardputer.h>
#include <Arduino.h>

const char* menuNames[] = {"Scripts", "Numworks", "Settings", "About"};
const int menusCount = 4;
bool connected = false;
int sel = 0;

M5Canvas canvas(&M5Cardputer.Display);

void draw() {
  canvas.fillSprite(BLACK);
  canvas.setTextSize(2);
  for (int i = 0; i < menusCount; i++) {
    if (i == 1 && !connected) {
      canvas.setTextColor(DARKGREY);
    } else {
      canvas.setTextColor(i == sel ? YELLOW : WHITE);
    }
    canvas.setCursor(8, 8 + i * 24);
    canvas.printf("%s %s", i == sel ? ">" : " ", menuNames[i]);
  }
  canvas.pushSprite(0, 0);
}

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  canvas.createSprite(M5Cardputer.Display.width(), M5Cardputer.Display.height());
  draw();
}

void loop() {
  M5Cardputer.update();
  if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
    auto keys = M5Cardputer.Keyboard.keysState();
    for (char key : keys.word) {
      if (key == ';') sel = (sel + menusCount - 1) % menusCount;
      if (key == '.') sel = (sel + 1) % menusCount;
    }
    draw();
  }
}