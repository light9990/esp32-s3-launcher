#include "App.h"
#include "UsbPanel.h"

namespace {
constexpr size_t commandCapacity = 32;
char command[commandCapacity];
size_t commandLength = 0;
bool discardCommand = false;

void sendResult(bool ok, const String& message) {
  Serial.println(String("MMD {\"ok\":") + (ok ? "true" : "false") +
                 ",\"message\":" + jsonQuote(message) + "}");
}

void dispatch(const String& request) {
  if (request == "status") {
    cancelAutostart();
    Serial.println(String("MMD {\"ok\":true,\"version\":") + jsonQuote(AL_VERSION) +
                   ",\"layoutOK\":" + (layoutOK ? "true" : "false") +
                   ",\"layoutError\":" + jsonQuote(layoutError) +
                   ",\"sdMounted\":" + (mountCard() ? "true" : "false") +
                   ",\"slots\":" + firmwareJson() + "}");
  } else if (request == "run 1" || request == "run 2") {
    String error;
    const bool ok = launchSlot(request[4] - '1', error);
    sendResult(ok, ok ? "Starting application. Press RST to return." : error);
  } else if (request == "help") {
    sendResult(true, "status | run 1 | run 2 | help");
  } else {
    sendResult(false, "Unknown command. Send help.");
  }
}
}

void startUsbPanel() {
  logLine("USB panel ready. Send status.");
}

void handleUsbPanel() {
  if (rebootAt) return;
  for (size_t count = 0; count < 128 && Serial.available(); ++count) {
    const char byte = static_cast<char>(Serial.read());
    if (byte == '\r' || byte == '\n') {
      if (discardCommand) sendResult(false, "Command too long");
      else if (commandLength) {
        command[commandLength] = '\0';
        dispatch(String(command));
      }
      discardCommand = false;
      commandLength = 0;
      if (rebootAt) return;
    } else if (!discardCommand) {
      if (commandLength + 1 < commandCapacity && byte >= 32 && byte <= 126) {
        command[commandLength++] = byte;
      } else {
        discardCommand = true;
      }
    }
  }
}
