#include <M5Cardputer.h>
#include <EspNumworksComms.h>
#include <Arduino.h>

#define DFU_SEND 0x21
#define DFU_RECEIVE 0xA1

uint8_t currentData[NW_STORAGE_SIZE];
uint8_t newData[NW_STORAGE_SIZE];

volatile bool connected = false;
volatile bool ready = false;

uint64_t lastUSBrestart = 0;
volatile bool run = true;

M5Canvas canvas;
enum Menu { MENU_MAIN = 0, MENU_Storage = 1, MENU_NUMWORKS = 2, MENU_SETTING = 3, MENU_ABOUT = 4};
Menu currentMenu = MENU_MAIN;

static std::vector<char> prevCharPressed;
static std::vector<char> charActuallyPressed;

int sel = 0;
struct Popup {String content; int color; int textSize; int duration;};
Popup currentPopup;
uint32_t popupAppeared = 0;
bool showPopup = false;

void drawPopup() {
  int charWidth = currentPopup.textSize * 6;
  int charHeight = currentPopup.textSize * 8;

  std::vector<uint8_t> lineLengths;
  uint8_t current = 0;
  uint8_t maxLength = -1;
  for (const char c : currentPopup.content) {
    if (c == '\n') {
      lineLengths.push_back(current);
      if (current > maxLength) {
        maxLength = current;
      }
      current = 0;
    } 
    else {
      current++;
    }
  }
  lineLengths.push_back(current);
  if (current > maxLength) {
    maxLength = current;
  }

  int actualPopupWidth = maxLength * charWidth <= 198 ? maxLength * charWidth : 198;
  int actualPopupHeight = charHeight * (1 + std::count(currentPopup.content.begin(), currentPopup.content.end(), '\n'));
  int popupWidth = actualPopupWidth < 120 ? 120 : actualPopupWidth + 6;
  int popupHeight = actualPopupHeight < 65 ? 65 : actualPopupHeight + 6;
  int darkenedColor = ((currentPopup.color & 0b00011111) >> 1) | (((currentPopup.color & 0b11111100000) >> 6) << 5) | (((currentPopup.color & 0b1111100000000000) >> 12) << 11);
  canvas.drawRect((240-popupWidth)/2 - 2, (135-popupHeight)/2 - 2, popupWidth + 4, popupHeight + 4, darkenedColor);
  canvas.drawRect((240-popupWidth)/2 - 1, (135-popupHeight)/2 - 1, popupWidth + 2, popupHeight + 2, darkenedColor);
  canvas.fillRect((240-popupWidth)/2, (135-popupHeight)/2, popupWidth, popupHeight, BLACK);

  canvas.setTextSize(currentPopup.textSize);
  canvas.setTextColor(currentPopup.color);
  canvas.setCursor((240-actualPopupWidth)/2, (135-actualPopupHeight)/2);
  uint8_t line = 0;
  uint8_t charId = 0;

  for (const char c : currentPopup.content) {
    canvas.setCursor((240-lineLengths[line]*charWidth)/2+charId*charWidth, (135-actualPopupHeight)/2+line*charHeight);

    if (c == '\n') {
      line++;
      charId = 0;
    } else {
      canvas.print(c);
      charId++;
      Serial.printf("%c - charId: %d | line: %d\n", c, charId, line);
    }
  }
}

void sendPopup(String content, int color, int duration) {
  currentPopup = {content, color, 2, duration};
  showPopup = true;
  popupAppeared = millis();
}

const char* mainMenuNames[] = {"Storage", "Numworks", "Settings", "About"};
const int mainMenuChoices = 4;

void drawMainMenu() {
  for (int i = 0; i < mainMenuChoices; i++) {
    if (i == 1 && !connected) {
      canvas.setTextColor(DARKGREY);
    } else {
      canvas.setTextColor(i == sel ? YELLOW : WHITE);
    }
    canvas.setCursor(8, 8 + i * 24);
    canvas.printf("%s %s", i == sel ? ">" : " ", mainMenuNames[i]);
  }
}

void handleMainMenu(const Keyboard_Class::KeysState keys) {
  bool clicked = false;
  for (char key : charActuallyPressed) {
    if (key == ';') sel = (sel + mainMenuChoices - 1) % mainMenuChoices;
    else if (key == '.') sel = (sel + 1) % mainMenuChoices;
    else if (key == 's') clicked = true;
  }

  if (clicked || keys.enter) {
    if (sel == 1 && !connected) {
      sendPopup("device isn't\nconnected", YELLOW, 1000);
    } 
    else {
      currentMenu = (Menu) (sel + 1);
    }
  }
}

void drawAllMenus() {
  canvas.fillSprite(BLACK);
  canvas.setTextSize(2);
  switch (currentMenu)
  {
  case MENU_MAIN:
    drawMainMenu();
    break;
  
  default:
    break;
  }

  if (showPopup) {
    if (popupAppeared + currentPopup.duration < millis()) {
      showPopup = false;
    } else {
      drawPopup();
    }
  }

  canvas.pushSprite(&M5Cardputer.Display, 0, 0);
}

void handleAllMenus() {
  if (M5Cardputer.Keyboard.isChange()) {
    if (M5Cardputer.Keyboard.isPressed()) {
      auto keys = M5Cardputer.Keyboard.keysState();
      charActuallyPressed.clear();
      for (char c : keys.word) {
        if (std::find(prevCharPressed.begin(), prevCharPressed.end(), c) == prevCharPressed.end()) {
          charActuallyPressed.push_back(c);
        }
      }
      switch (currentMenu)
      {
      case MENU_MAIN:
        handleMainMenu(keys);
        break;
      
      default:
        break;
      }
      prevCharPressed.clear();
      prevCharPressed = keys.word;
    }
    else {
      if (prevCharPressed.size() != 0)
      prevCharPressed.clear();
    }
  }
}

void setup() {
  /*
  usb.onDeviceConnected([](const EspUsbHostDeviceInfo &device) { 
    connected = true;
  });
  usb.onDeviceDisconnected([](const EspUsbHostDeviceInfo &device) {
    connected = false; ready = false;
  });
  */

  Serial.begin(115200);

  delay(2000);

  Serial.println("Serial begin");

  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  M5Cardputer.Display.setRotation(0);
  canvas.createSprite(M5Cardputer.Display.width(), M5Cardputer.Display.height());

  // usb.begin()
}

void loop() {
  M5Cardputer.update();
  handleAllMenus();
  drawAllMenus();
  delay(20);
  /*
  if (connected & !ready) {
    dfuSendCommand(DFU_CLEARSTATUS);
    if (!dfuWaitState(DFUSTATE_IDLE)) Serial.println("honestly idk");
    if (!dfuSetAltInterface(1)) {Serial.println("alt 1 not working"); return;}
    else {
      DFU_DEVICE_BLOCK_SIZE = dfuGetDeviceTransferSize();
      if (DFU_DEVICE_BLOCK_SIZE == 0) {
        DFU_DEVICE_BLOCK_SIZE = 240;
      }
      ready = true;
    }
  }

  if (!connected && millis() - lastUSBrestart > 3000) {
    usb.end();
    usb.begin();
    lastUSBrestart = millis();
  }
  */
}