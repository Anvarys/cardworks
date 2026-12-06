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

    }
    currentMenu = (Menu) (sel + 1);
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