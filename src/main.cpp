#include <M5Cardputer.h>
#include <EspNumworksComms.h>
#include <Arduino.h>
#include <SD.h>
#include <Preferences.h>

Preferences prefs;

#define VERSION "v0.0.1"
#define NAME "Cardworks"

//////////////// NumworksComms init ////////////////

uint8_t currentData[NW_STORAGE_SIZE];
uint8_t newData[NW_STORAGE_SIZE];

volatile bool connected = false;
volatile bool ready = false;

int64_t lastUSBrestart = -10000;
volatile bool run = true;

//////////////// SD Card init ////////////////

#define SD_SPI_SCK_PIN  40
#define SD_SPI_MISO_PIN 39
#define SD_SPI_MOSI_PIN 14
#define SD_SPI_CS_PIN   12
#define SD_SPI_FREQ     25000000

struct Script {
  String name;
  String path;
  size_t size;
  bool isDir;
  bool onDevice;
};

volatile bool sdCardConnected;
std::vector<Script> scriptsFolder;
const String rootDir = "/cardworks";
String currentFolder = "/scripts";
File currentFile;

//////////////// Display init ////////////////

#define DARKENED_GREEN 0x0640
#define DARKENED_RED 0x9800

M5Canvas canvas;
enum Menu { MENU_MAIN = 0, 

            MENU_STORAGE = 1,
            MENU_STORED_SCRIPTS = 0x10, 
            MENU_STORED_SCRIPT = 0x100, MENU_NEW_DIR = 0x101,

            MENU_NUMWORKS = 2, MENU_SETTING = 3, MENU_ABOUT = 4,

            MENU_CONFIRMATION = 0xF0, MENU_INPUT = 0xF1
          };
Menu currentMenu = MENU_MAIN;

std::vector<char> prevCharPressed;
std::vector<char> charActuallyPressed;

int sel = 0;
int location = 0;

struct Popup {String content; int color; float textSize; int duration;};
Popup currentPopup;
uint32_t popupAppeared = 0;
bool showPopup = false;

struct Confirmation {String action; Menu returnsToOnCancel; std::function<void()> onConfirmed; int color;};
Confirmation confirmation;

struct InputMenu {String name; String placeholder; String value; Menu returnsToOnCancel; std::function<void()> onConfirmed; std::function<bool(String)> verification; int color;};
InputMenu inputMenu;

void sendPopup(String content, int color, float textSize = 2, int duration = 0);
void askForConfirmation(String action, Menu returnsTo, std::function<void()> onConfirmed, int color = RED);
void setMenu(Menu newMenu);

//////////////// SD card ////////////////

File createFile(const char *path) {
  return SD.open(path, FILE_WRITE);
}

std::vector<File> getFolderContents(const String path) {
  File root = SD.open(path);
  if (!root || !root.isDirectory()) return {};

  std::vector<File> files;

  File file = root.openNextFile();
  while (file) {
    files.push_back(file);
    file = root.openNextFile();
  }

  return files;
}

void fetchStoredScripts() {
  File root = SD.open(rootDir + currentFolder);
  if (!root || !root.isDirectory()) return;

  scriptsFolder.clear();

  File file = root.openNextFile();
  while (file) {
    if (file.name()[0] != '.') {
      scriptsFolder.push_back({
        name: file.name(),
        path: file.path(),
        size: (size_t) (file.size() + sizeof(file.name()) + 3),
        isDir: file.isDirectory(),
        onDevice: false
      });
    }
    file = root.openNextFile();
  }
}

void sdCardInitialize() {
  SD.mkdir(rootDir);
  SD.mkdir(rootDir + "/scripts");
  SD.mkdir(rootDir + "/backups");
  SD.mkdir(rootDir + "/presets");
}

String prettySize(size_t size) {
  if (size < 1000) {
    return String(size) + "B";
  } 
  else {
    return String(size/1000) + "KB";
  }
}

//////////////// Numworks comms ////////////////

int find(const std::vector<String>& vec, const String& value) {
    for (int i = 0; i < vec.size(); i++) {
      if (value == vec[i]) return i;
    }
    return -1;
}

bool uploadScriptFile(File file, bool overwrite = false) {
  std::vector<String> scriptContents;
  std::vector<String> scriptNames;
  std::vector<uint8_t> scriptParams;
  size_t got;

  const char* filename = file.name();

  if (!dfuRead(NW_STORAGE_ADDR, currentData, NW_STORAGE_SIZE)) {
    sendPopup("Error: Reading\ndata failed", RED);
    return true;
  }

  if (!decodeNwScripts(currentData, scriptContents, scriptNames, scriptParams, got)) {
    sendPopup("Error: Decoding\nscripts failed", RED);
    return true;
  }

  int scriptId = find(scriptNames, filename);
  if (scriptId != -1) {

    if (!overwrite) {
      askForConfirmation("Script already\nexists, overwrite?", MENU_STORED_SCRIPTS, [file]() mutable {
        uploadScriptFile(file, true);
        setMenu(MENU_STORED_SCRIPTS);
      }, YELLOW);
      return false;
    } 
    else if (!deleteScript(scriptContents, scriptNames, scriptParams, scriptId)) {
      sendPopup("Error: Can't\nreplace script", RED);
      return true;
    }
  }

  if (!file.seek(0)) {
    sendPopup("Error: Reading\nfile failed", RED);
    return true;
  }

  scriptNames.push_back(filename);
  scriptContents.push_back(file.readString());
  scriptParams.push_back(0x00);

  size_t need;

  if (!encodeNwScripts(scriptContents, scriptNames, scriptParams, newData, need)) {
    sendPopup("Error: Encoding\nscripts failed", RED);
    return true;
  }

  if (need > NW_STORAGE_SIZE) {
    sendPopup("Need "+prettySize(need-NW_STORAGE_SIZE)+"\nmore storage", RED);
    return true;
  }

  if (!dfuWrite(NW_STORAGE_ADDR, newData, NW_STORAGE_SIZE)) {
    sendPopup("Error: Writing\ndata failed", RED);
    return true;
  }

  sendPopup("Uploaded\n"+String(filename), GREEN);
  return true;
}

//////////////// Rendering ////////////////

int centeredTextGetX(String text) {
  int charWidth = canvas.getTextSizeX() * 6;
  return (240-text.length()*charWidth)/2;
}

int rightTextGetX(String text) {
  int charWidth = canvas.getTextSizeX() * 6;
  return (240-text.length()*charWidth);
}

void setMenu(Menu newMenu) {
  currentMenu = newMenu;
  sel = 0;
  location = 0;
}

void setMenuSoft(Menu newMenu) {
  currentMenu = newMenu;
}

void handleMenuNavigation(const Keyboard_Class::KeysState keys, bool &selectClicked, uint16_t choiceCount) {
  selectClicked = false;
  for (char key : charActuallyPressed) {
    if (key == ';') {
      if (keys.fn)
      sel = 0;
      else
      sel = (sel + choiceCount - 1) % choiceCount;
    }
    else if (key == '.') {
      if (keys.fn)
      sel = choiceCount - 1;
      else
      sel = (sel + 1) % choiceCount;
    }
    else if (key == 's' || key == '/') selectClicked = true;
  }


  if (keys.enter) {
    selectClicked = true;
  }
}

void handleMenuNavigation(const Keyboard_Class::KeysState keys, bool &selectClicked, bool &returnClicked, uint16_t choiceCount) {
  handleMenuNavigation(keys, selectClicked, choiceCount);
  returnClicked = false;

  for (char key : charActuallyPressed) {
    if (key == 'r' || key == ',') returnClicked = true;
  }
}

void handleMenuNavigationWithScrolling(const Keyboard_Class::KeysState keys, bool &selectClicked, bool &returnClicked, uint16_t choiceCount, int visibility) {
  handleMenuNavigation(keys, selectClicked, returnClicked, choiceCount);

  if (location > sel) {
    location = sel;
  } else if (location + visibility <= sel) {
    location = sel - visibility + 1;
  }
}

//////////////// Popup ////////////////

void sendPopup(String content, int color, float textSize, int duration) {
  if (duration == 0) {
    duration = content.length() * 75;
  }
  currentPopup = {content, color, textSize, duration};
  showPopup = true;
  popupAppeared = millis();
}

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
    }
  }
}

//////////////// Confirmation menu ////////////////

const char* confirmationMenuNames[] = {"No", "Yes"};
const int confirmationMenuChoices = 2;

void askForConfirmation(String action, Menu returnsTo, std::function<void()> onConfirmed, int color) {
  confirmation = {action, returnsTo, onConfirmed, color};
  setMenu(MENU_CONFIRMATION);
}

void drawConfirmationMenu() {
  int charWidth = canvas.getTextSizeX() * 6;
  int charHeight = canvas.getTextSizeY() * 8;

  std::vector<uint8_t> lineLengths;
  uint8_t current = 0;
  uint8_t lines = 0;
  for (const char c : confirmation.action) {
    if (c == '\n') {
      lineLengths.push_back(current);
      lines ++;
      current = 0;
    } 
    else {
      current++;
    }
  }
  lineLengths.push_back(current);

  uint8_t line = 0;
  uint8_t charId = 0;

  canvas.setTextColor(confirmation.color);

  for (const char c : confirmation.action) {
    canvas.setCursor((240-lineLengths[line]*charWidth)/2+charId*charWidth, 8+line*(charHeight+4));

    if (c == '\n') {
      line++;
      charId = 0;
    } else {
      canvas.print(c);
      charId++;
    }
  }


  for (int i = 0; i < confirmationMenuChoices; i++) {
    canvas.setCursor(80, 70+i*(charHeight+12));
    canvas.setTextColor(sel == i ? CYAN : WHITE);
    canvas.printf("%s %s", sel == i ? ">" : " ", confirmationMenuNames[i]);
  }
}


void handleConfirmationMenu(const Keyboard_Class::KeysState keys) {
  bool selectClicked;
  handleMenuNavigation(keys, selectClicked, confirmationMenuChoices);

  if (selectClicked) {
    if (sel == 0) {
      setMenu(confirmation.returnsToOnCancel);
    } else {
      confirmation.onConfirmed();
    }
  }
}

//////////////// Input menu ////////////////

const char* inputMenuNames[] = {"[enter] Confirm", "  [esc] Cancel "};
const int inputMenuChoices = 2;

bool inputAny(String name) {
  return true;
}

bool inputPythonScript(String name) {
  return name.endsWith(".py");
}

void askForInput(String name, String placeholder, String value, Menu returnsToOnCancel, std::function<void()> onConfirmed, std::function<bool(String)> verification = inputAny, int color = CYAN) {
  inputMenu = {name, placeholder, value, returnsToOnCancel, onConfirmed, verification, color};
  setMenu(MENU_INPUT);
}

void drawInputMenu() {
  int charWidth = canvas.getTextSizeX() * 6;
  int charHeight = canvas.getTextSizeY() * 8;

  std::vector<uint8_t> lineLengths;
  uint8_t current = 0;
  uint8_t lines = 0;
  for (const char c : inputMenu.name) {
    if (c == '\n') {
      lineLengths.push_back(current);
      lines ++;
      current = 0;
    } 
    else {
      current++;
    }
  }
  lineLengths.push_back(current);

  uint8_t line = 0;
  uint8_t charId = 0;

  canvas.setTextColor(WHITE);

  for (const char c : inputMenu.name) {
    canvas.setCursor((240-lineLengths[line]*charWidth)/2+charId*charWidth, 8+line*(charHeight+4));

    if (c == '\n') {
      line++;
      charId = 0;
    } else {
      canvas.print(c);
      charId++;
    }
  }

  canvas.drawRect(16, (135-charHeight)/2-2, 208, charHeight + 4, inputMenu.color);
  canvas.setTextColor(inputMenu.color);
  canvas.setCursor(18, (135-charHeight)/2);
  canvas.print(inputMenu.value);

  canvas.setTextColor(DARKGREY);
  for (int i = 0; i < confirmationMenuChoices; i++) {
    canvas.setCursor(centeredTextGetX(inputMenuNames[i]), 90+i*(charHeight+8));
    canvas.printf(inputMenuNames[i]);
  }
}

//////////////// Main menu ////////////////

const char* mainMenuNames[] = {"Storage", "Numworks", "Settings"};
const int mainMenuChoices = 3;

void drawMainMenu() {
  for (int i = 0; i < mainMenuChoices; i++) {
    if ((i == 1 && !ready) || (i == 0 && !sdCardConnected)) {
      canvas.setTextColor(DARKGREY);
    } else {
      canvas.setTextColor(i == sel ? CYAN : WHITE);
    }
    canvas.setCursor(8, 48 + i * 24);
    canvas.printf("%s %s", i == sel ? ">" : " ", mainMenuNames[i]);
  }

  canvas.setCursor(centeredTextGetX(NAME), 4);
  canvas.setTextColor(GREEN);
  canvas.print(NAME);

  canvas.setTextSize(1);
  canvas.setCursor(rightTextGetX(VERSION)-6, 12);
  canvas.print(VERSION);

  canvas.setCursor(centeredTextGetX("by Anvar"), 22);
  canvas.setTextColor(VIOLET);
  canvas.print("by Anvar");
}

void handleMainMenu(const Keyboard_Class::KeysState keys) {
  bool selectClicked;
  handleMenuNavigation(keys, selectClicked, mainMenuChoices);

  if (selectClicked) {
    if (sel == 0 && !sdCardConnected) {
      sendPopup("microSD card is\nnot connected", YELLOW);
    }
    else if (sel == 1 && !ready) {
      sendPopup("device is not\nconnected", YELLOW);
    } 
    else {
      setMenu((Menu) (sel + 1));
    }
  }
}

//////////////// Storage Menu ////////////////

const char* storageMenuNames[] = {"Saved scripts", "Presets", "Backups"};
const int storageMenuChoices = 3;

void drawStorageMenu() {
  for (int i = 0; i < storageMenuChoices; i++) {
    canvas.setTextColor(i == sel ? CYAN : WHITE);
    canvas.setCursor(8, 52 + i * 24);
    canvas.printf("%s %s", i == sel ? ">" : " ", storageMenuNames[i]);
  }

  canvas.setTextSize(2);
  canvas.setCursor(centeredTextGetX("Storage"), 18);
  canvas.setTextColor(VIOLET);
  canvas.print("Storage");
}

void handleStorageMenu(const Keyboard_Class::KeysState keys) {
  bool selectClicked, returnClicked;
  handleMenuNavigation(keys, selectClicked, returnClicked, storageMenuChoices);

  if (returnClicked) {
    setMenu(MENU_MAIN);
  }
  else if (selectClicked) {
    if (sel == 3) {
      setMenu(MENU_MAIN);
    }
    else {
      setMenu((Menu) (0x10 + sel));
    }
  }
}

const char* storedScriptsStaticMenuNames[] = {"New directory"};
const int storedScriptsStaticMenuChoices = 1;
const int storedScriptsMenuVisibility = 6;

void drawStoredScriptsMenu() {
  int scriptsFolderAmount = scriptsFolder.size();
  int menuChoices = scriptsFolderAmount + storedScriptsStaticMenuChoices;
  int showUntil = (location + storedScriptsMenuVisibility) < menuChoices ? location + storedScriptsMenuVisibility : menuChoices;
  int screenLocation;
  int charWidth = canvas.getTextSizeX() * 6;
  int charHeight = canvas.getTextSizeY() * 8;

  int spacing = 5;

  for (int i = location; i < showUntil; i++) {
    screenLocation = i - location;
    canvas.setTextSize(2);
    canvas.setCursor(8, 8 + screenLocation * (charHeight + spacing));
    if (i < scriptsFolderAmount) {
      canvas.setTextColor(sel == i ? CYAN : (scriptsFolder[i].isDir ? ORANGE : GREEN));
      canvas.printf("%s %s", sel == i ? ">" : " ", scriptsFolder[i].name.c_str());
      if (!scriptsFolder[i].isDir) {
        canvas.setTextSize(1);
        canvas.setCursor(210,  8 + screenLocation * (charHeight + spacing) + (charHeight-8)/2);
        canvas.setTextColor(YELLOW);
        canvas.print(prettySize(scriptsFolder[i].size));
      }
    }
    else {
      canvas.setTextColor(sel == i ? CYAN : WHITE);
      canvas.printf("%s %s", sel == i ? ">" : " ", storedScriptsStaticMenuNames[i-scriptsFolderAmount]);
    }
  }
}

void handleStoredScriptsMenu(const Keyboard_Class::KeysState keys) {
  bool selectClicked, returnClicked;
  int scriptsFolderAmount = scriptsFolder.size();
  int menuChoices = scriptsFolderAmount + storedScriptsStaticMenuChoices;
  handleMenuNavigationWithScrolling(keys, selectClicked, returnClicked, menuChoices, storedScriptsMenuVisibility);
  
  if (returnClicked) {
    if (currentFolder == "/scripts") {
      setMenu(MENU_STORAGE);
    } else {
      currentFolder = currentFolder.substring(0, currentFolder.lastIndexOf("/"));
      fetchStoredScripts();
      setMenu(MENU_STORED_SCRIPTS);
    }
  }

  else if (selectClicked) {
    if (sel < scriptsFolderAmount) {
      if (scriptsFolder[sel].isDir) {
        currentFolder += "/" + scriptsFolder[sel].name;
        fetchStoredScripts();
      } else {
        currentFile = SD.open(rootDir + currentFolder + "/" + scriptsFolder[sel].name);
        setMenu(MENU_STORED_SCRIPT);
      }
    }
    else if ((sel - scriptsFolderAmount) == 0) setMenu(MENU_NEW_DIR);
    else if ((sel - scriptsFolderAmount) == 1) setMenu(MENU_STORAGE);
  }
}

const char* storedScriptMenuNames[] = {"Upload", "Add to preset", "Rename", "Delete"};
const int storedScriptMenuChoices = 4;

void drawStoredScriptMenu() {
  if (!currentFile) {
    if (!showPopup)
    sendPopup("File not found", RED, 2, -1);
    return;
  }

  canvas.setTextColor(GREEN);
  canvas.setCursor(centeredTextGetX(currentFile.name()), 4);
  canvas.print(currentFile.name());

  for (int i = 0; i < storedScriptMenuChoices; i++) {
    if (i == 0) {
      canvas.setTextColor(ready ? (i == sel ? CYAN : WHITE) : DARKGREY);
    } else if (i == 3) {
      canvas.setTextColor(i == sel ? RED : DARKENED_RED);
    } else {
      canvas.setTextColor(i == sel ? CYAN : WHITE);
    }
    canvas.setCursor(8, 32 + i * 24);
    canvas.printf("%s %s", i == sel ? ">" : " ", storedScriptMenuNames[i]);
  }
}

void handleStoredScriptMenu(const Keyboard_Class::KeysState keys) {
  bool selectClicked, returnClicked;
  handleMenuNavigation(keys, selectClicked, returnClicked, storedScriptMenuChoices);

  if (returnClicked) {
    setMenu(MENU_STORED_SCRIPTS);
  }
  else if (selectClicked) {
    switch (sel)
    {
    case 0:
      if (!ready) {
        sendPopup("device is not\nconnected", YELLOW);
      } else {
        if (uploadScriptFile(currentFile)) {
          setMenu(MENU_STORED_SCRIPTS);
        }
      }
      break;

    case 1:
      // add preset
      break;
    
    case 2:
      askForInput("Enter a new\nname for the file", "script.py", currentFile.name(), MENU_STORED_SCRIPTS, []() {

      }, inputPythonScript, GREEN);
      break;

    case 3:
      askForConfirmation(String() + "Delete\n" + currentFile.name() + "?", MENU_STORED_SCRIPT, []() {
        SD.remove(currentFile.path());
        sendPopup(String() + currentFile.name() + "\n" + "was deleted", GREEN);
        fetchStoredScripts();
        setMenu(MENU_STORED_SCRIPTS);
      });
      break;
    
    default:
      break;
    }
  }

  String s = (currentFile.readString()).c_str();
  Serial.printf("%c (%d) %c (%d)", s[s.length()-2], s[s.length()-2], s[s.length()-1], s[s.length()-1]);
}

//////////////// Numworks Menu ////////////////

const char* numworksMenuNames[] = {"Scripts", "Save preset", "Backup", "About"};
const int numworksMenuChoices = 4;

void drawNumworksMenu() {
  for (int i = 0; i < numworksMenuChoices; i++) {
    canvas.setTextColor(i == sel ? CYAN : WHITE);
    canvas.setCursor(8, 32 + i * 24);
    canvas.printf("%s %s", i == sel ? ">" : " ", numworksMenuNames[i]);
  }

  canvas.setTextColor(VIOLET);
  canvas.setCursor(centeredTextGetX("Numworks"), 4);
  canvas.print("Numworks");
}

void handleNumworksMenu(const Keyboard_Class::KeysState keys) {
  bool selectClicked, returnClicked;
  handleMenuNavigation(keys, selectClicked, returnClicked, numworksMenuChoices);

  if (returnClicked) {
    setMenu(MENU_MAIN);
  }
  else if (selectClicked) {
    if (sel == 4) {
      setMenu(MENU_MAIN);
    }
    else {
      setMenu((Menu) (0x20 + sel));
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

  case MENU_STORAGE:
    drawStorageMenu();
    break;

  case MENU_NUMWORKS:
    drawNumworksMenu();
    break;

  case MENU_STORED_SCRIPTS:
    drawStoredScriptsMenu();
    break;

  case MENU_STORED_SCRIPT:
    drawStoredScriptMenu();
    break;

  case MENU_CONFIRMATION:
    drawConfirmationMenu();
    break;
  
  case MENU_INPUT:
    drawInputMenu();
    break;
  
  default:
    sendPopup("Menu does\nnot exist", RED, 2, 100);
    break;
  }

  if (showPopup) {
    if (currentPopup.duration != -1 && popupAppeared + currentPopup.duration < millis()) {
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

      case MENU_STORAGE:
        handleStorageMenu(keys);
        break;

      case MENU_NUMWORKS:
        handleNumworksMenu(keys);
        break;

      case MENU_STORED_SCRIPTS:
        handleStoredScriptsMenu(keys);
        break;

      case MENU_STORED_SCRIPT:
        handleStoredScriptMenu(keys);
        break;

      case MENU_CONFIRMATION:
        handleConfirmationMenu(keys);
        break;
      
      default:
        currentMenu = MENU_MAIN;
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
  usb.onDeviceConnected([](const EspUsbHostDeviceInfo &device) {
    connected = true; ready = false;
  });
  usb.onDeviceDisconnected([](const EspUsbHostDeviceInfo &device) {
    connected = false; ready = false;
  });
  //usb.begin();

  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  M5Cardputer.Display.setRotation(0);
  M5Cardputer.Display.setBrightness(64);
  canvas.createSprite(M5Cardputer.Display.width(), M5Cardputer.Display.height());
  
  SPI.begin(SD_SPI_SCK_PIN, SD_SPI_MISO_PIN, SD_SPI_MOSI_PIN, SD_SPI_CS_PIN);
  if (!SD.begin(SD_SPI_CS_PIN, SPI, SD_SPI_FREQ)) {
    sdCardConnected = false;
  } else {
    if (SD.cardType() == CARD_NONE) sdCardConnected = false;
    else {
      sdCardConnected = true;
      File root = SD.open(rootDir);
      if (!root) sdCardInitialize();
      fetchStoredScripts();
    }
  }
}

void loop() {
  M5Cardputer.update();
  handleAllMenus();
  drawAllMenus();
  delay(20);

  if (connected && !ready) {
    dfuSendCommand(DFU_CLEARSTATUS);
    if (!dfuWaitState(DFUSTATE_IDLE) || !dfuSetAltInterface(1)) {
      connected = false;
      sendPopup("Error: Numworks\nconnection failed", RED, 2);
    }
    else {
      DFU_DEVICE_BLOCK_SIZE = dfuGetDeviceTransferSize();
      if (DFU_DEVICE_BLOCK_SIZE == 0) {
        DFU_DEVICE_BLOCK_SIZE = 240;
        sendPopup("Error: Transfer\nsize unclear", RED);
      }
      if (!nwLocateStorage()) {
        connected = false;
        sendPopup("Error: Numworks\nstorage failed", RED, 2);
        return;
      }

      if (!dfuRead(NW_STORAGE_ADDR, currentData, NW_STORAGE_SIZE)) {
        sendPopup("Reading storage\ndidn't work", RED);
        return;
      }

      std::vector<String> scriptContents;
      std::vector<String> scriptNames;
      std::vector<uint8_t> scriptParams;
      size_t got;

      if (!decodeNwScripts(currentData, scriptContents, scriptNames, scriptParams, got)) {
        sendPopup("Couldn't decode scripts", RED);
        return;
      }

      if (!encodeNwScripts(scriptContents, scriptNames, scriptParams, newData, got)) {
        sendPopup("Couldn't encode scripts", RED);
        return;
      }

      if (!dfuWrite(NW_STORAGE_ADDR, newData, NW_STORAGE_SIZE)) {
        sendPopup("Writing scripts didn't work", RED);
        return;
      }

      sendPopup("connected", GREEN, 3, 400);
      ready = true;
    }
  }

  if (false && !connected && millis() - lastUSBrestart > 1000) {
    usb.end();
    usb.begin();
    lastUSBrestart = millis();
  }
}