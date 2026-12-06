#include <M5Cardputer.h>
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>

#define SD_SPI_SCK_PIN  40
#define SD_SPI_MISO_PIN 39
#define SD_SPI_MOSI_PIN 14
#define SD_SPI_CS_PIN   12
#define SD_SPI_FREQ     25000000

void setup() {
  M5Cardputer.begin();
  Serial.begin(115200);

  delay(3000);

  Serial.println("Serial begun");

  SPI.begin(SD_SPI_SCK_PIN, SD_SPI_MISO_PIN, SD_SPI_MOSI_PIN, SD_SPI_CS_PIN);
  if (!SD.begin(SD_SPI_CS_PIN, SPI, SD_SPI_FREQ)) {
    Serial.println("Card failed to initialise");
    while (true) {}
  }

  uint8_t cardType = SD.cardType();

  if (cardType == CARD_NONE) {
    Serial.println("No card found");
  }

  Serial.print("Card type: ");

  if (cardType == CARD_MMC) {
    Serial.println("MMC");
  } else if (cardType == CARD_SD) {
    Serial.println("SD");
  } else if (cardType == CARD_SDHC) {
    Serial.println("SDHC");
  } else {
    Serial.println("Unknown");
  }

  uint64_t cardSize = SD.cardSize() >> 20;
  Serial.printf("Card size: %d MiB", cardSize);
}

void loop() {
  delay(1000);
}