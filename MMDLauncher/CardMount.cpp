#include "App.h"
#include <SD.h>
#include <SPI.h>

namespace {
SPIClass cardSPI(FSPI);
bool mounted = false;
bool spiReady = false;
const char* lastError = "کارت هنوز بررسی نشده است.";

void releaseCard() {
    SD.end();
    mounted = false;
}

bool rootReadable() {
    File root = SD.open("/");
    const bool readable = root && root.isDirectory();
    root.close();
    return readable;
}

bool tryCard(uint32_t hz) {
    const char* stage = nullptr;
    if (!spiReady) {
        spiReady = cardSPI.begin(MMD_SD_SCK, MMD_SD_MISO, MMD_SD_MOSI, MMD_SD_CS);
        if (!spiReady) cardSPI.end();  // Clear a partially initialized bus before retrying.
    }
    if (!spiReady) {
        stage = "SPI.begin";
        lastError = "راه‌اندازی گذرگاه کارت (SPI.begin) ناموفق بود. جزئیات در تب گزارش‌هاست.";
    } else if (!SD.begin(MMD_SD_CS, cardSPI, hz)) {
        // Same mount point, file-handle limit and format policy as the card test sketch.
        stage = "SD.begin";
        lastError = "اتصال به کارت یا باز کردن فایل‌سیستم (SD.begin) ناموفق بود. جزئیات در Serial Monitor (۱۱۵۲۰۰) نمایش داده می‌شود.";
    } else if (SD.cardType() == CARD_NONE) {
        stage = "cardType";
        lastError = "درایور پس از اتصال، نوع کارت را تشخیص نداد (cardType). جزئیات در تب گزارش‌هاست.";
    } else if (!rootReadable()) {
        stage = "open-root";
        lastError = "کارت شناسایی شد، اما پوشهٔ اصلی آن باز نشد (open-root). جزئیات در تب گزارش‌هاست.";
    } else {
        mounted = true;
        lastError = "";
        char line[120];
        snprintf(line, sizeof(line), "[SD] ready at %lu Hz, %llu MiB, root OK",
                 (unsigned long)hz, (unsigned long long)(SD.cardSize() / (1024 * 1024)));
        logLine(line);
        return true;
    }
    char line[144];
    snprintf(line, sizeof(line), "[SD] %s failed at %lu Hz, free heap %lu, largest block %lu",
             stage, (unsigned long)hz, (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMaxAllocHeap());
    logLine(line);
    releaseCard();
    return false;
}
}

void startCard() {
    const unsigned long now = millis();
    if (now < 1500) delay(1500 - now);
    char line[96];
    snprintf(line, sizeof(line), "[SD] FSPI CS=%d SCK=%d MOSI=%d MISO=%d",
             MMD_SD_CS, MMD_SD_SCK, MMD_SD_MOSI, MMD_SD_MISO);
    logLine(line);
    // Match the standalone sketch on the first attempt.
    tryCard(MMD_SD_HZ);
}

bool mountCard(bool reconnect) {
    if (mounted && !reconnect) {
        if (rootReadable()) return true;
        logLine("[SD] root open failed during access; remounting filesystem");
    }
    releaseCard();
    for (uint32_t hz : {MMD_SD_HZ, 4000000U, 1000000U}) {
        delay(20);  // Give the card time between mount attempts.
        if (tryCard(hz)) return true;
    }
    return false;
}

const char* cardMountError() {
    return lastError;
}
