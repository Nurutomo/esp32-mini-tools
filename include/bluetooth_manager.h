#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>

constexpr size_t kMaxBtMessageBytes = 64;
constexpr size_t kMaxPacketBytes = 1024;

typedef void (*PacketReceivedCallback)(const char* packet, size_t len);

struct BluetoothDeviceInfo {
  char name[24];
  int rssi;
};

constexpr uint8_t kMaxNearbyBluetoothDevices = 8;

// Initialize Bluetooth subsystem (Classic BT on ESP32 Classic target, NimBLE BLE on C3/S3/others)
void configureBluetooth(const char* deviceName, PacketReceivedCallback onPacket);
void initBluetooth(const char* deviceName, PacketReceivedCallback onPacket);
void setBluetoothEnabled(bool enable);
bool isBluetoothEnabled();

// Periodic update loop (handles chunk timeouts, line flushing, and connection events)
void updateBluetooth();
void startBluetoothScan();
uint8_t getNearbyBluetoothDevices(BluetoothDeviceInfo* devices, uint8_t capacity);

// Query Bluetooth connection and status
bool isBluetoothConnected();
const char* getBluetoothStatus();
const char* getLastTextMessage();
void setLastTextMessage(const char* msg, size_t len);

// Send text response back to connected client
bool sendBluetoothResponse(const char* text);

// Insta360 X3 GPS-remote emulation (BLE builds only). The camera connects to
// this peripheral and subscribes to CE82; actions are event-driven only.
enum class X3Action : uint8_t { ScreenToggle = 0x00, Mode = 0x01, Shutter = 0x02 };
bool sendX3Action(X3Action action);
const char* getX3RemoteStatus();
