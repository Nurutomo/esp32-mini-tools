#pragma once

#include <stddef.h>
#include <stdint.h>

using AnalogPinChangeCallback = void (*)(uint8_t pin);
using AnalogValueProvider = void (*)(uint8_t* activePinOut, uint16_t* valueOut);

void setKernelCliAnalogCallbacks(AnalogPinChangeCallback onPinChange, AnalogValueProvider getAnalog);

// Executes a FlipperESP32 OS / Mini-Tools CLI command.
// Returns true if the command was recognized, false if unknown.
bool executeKernelCommand(const char* cmdLine, char* responseOut, size_t responseSize);
