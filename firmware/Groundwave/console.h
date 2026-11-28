// USB serial console (115200 baud): chat and maintenance without a phone.
// Type text + Enter to send it; /help lists commands.
#pragma once
#include "messenger.h"

void consoleBegin();
void consoleLoop();
void consoleOnMessage(const ChatMessage& m);
void consoleOnPeer();
