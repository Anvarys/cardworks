#include <M5Cardputer.h>
#include <EspNumworksComms.h>

#define DFU_SEND 0x21
#define DFU_RECEIVE 0xA1

uint8_t currentData[NW_STORAGE_SIZE];
uint8_t newData[NW_STORAGE_SIZE];

volatile bool connected = false;
volatile bool ready = false;

void setup() {
  delay(2000);
  usb.onDeviceConnected([](const EspUsbHostDeviceInfo &device) { 
    connected = true;
  });
  usb.onDeviceDisconnected([](const EspUsbHostDeviceInfo &device) {
    connected = false; ready = false;
  });
  delay(2000);
  usb.begin();
}

uint64_t lastUSBrestart = 0;
volatile bool run = true;

void loop() {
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
  if (ready && run) {
    run = false;

    if (!nwLocateStorage()) {
      Serial.println("Unable to locate storage");
      return;
    } 


    if (!dfuRead(NW_STORAGE_ADDR, currentData, NW_STORAGE_SIZE)) {
      Serial.println("Reading storage didn't work");
      return;
    }

    std::vector<String> scriptContents;
    std::vector<String> scriptNames;
    std::vector<uint8_t> scriptParams;
    size_t got;

    if (!decodeNwScripts(currentData, scriptContents, scriptNames, scriptParams, got)) {
      Serial.println("Couldn't decode scripts");
      return;
    }

    scriptNames.push_back("test.py");
    scriptParams.push_back(false);
    scriptContents.push_back("print('hello world, this script was uploaded using numworks-manager-headless')");

    if (!encodeNwScripts(scriptContents, scriptNames, scriptParams, newData, got)) {
      Serial.println("Couldn't encode scripts");
      return;
    }

    if (!dfuWrite(NW_STORAGE_ADDR, newData, NW_STORAGE_SIZE)) {
      Serial.println("Writing scripts didn't work");
      return;
    }

    if (!dfuRead(NW_STORAGE_ADDR, currentData, NW_STORAGE_SIZE)) {
      Serial.println("Reading scripts after writing didn't work");
      return;
    }

    std::vector<String> scriptContents2;
    std::vector<String> scriptNames2;
    std::vector<uint8_t> scriptParams2;
    size_t got2;

    if (!decodeNwScripts(currentData, scriptContents2, scriptNames2, scriptParams2, got2)) {
      Serial.println("Couldn't decode scripts after writing");
      return;
    }

    usb.end();
  }
}