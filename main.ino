#include <M5Unified.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

static const char* SERVICE_UUID = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
static const char* RX_UUID      = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
static const char* TX_UUID      = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";

BLECharacteristic* txChar = nullptr;
bool connected = false;

int focusSec = 25 * 60;
int breakSec = 5 * 60;
int remainSec = 25 * 60;
bool isFocus = true;
bool running = false;
uint32_t lastTick = 0;
uint32_t lastNotify = 0;

// BLE 指令暫存（避免在 callback 裡直接處理）
String pendingCmd = "";
bool hasPendingCmd = false;

void notifyState() {
  if (!connected || !txChar) return;
  char buf[48];
  snprintf(buf, sizeof(buf), "STATE:%s:%d:%s",
           isFocus ? "FOCUS" : "BREAK",
           remainSec,
           running ? "RUNNING" : "PAUSED");
  txChar->setValue((uint8_t*)buf, strlen(buf));
  txChar->notify();
}

void drawUI() {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextColor(isFocus ? TFT_RED : TFT_GREEN, TFT_BLACK);
  M5.Display.setTextSize(3);
  M5.Display.setCursor(20, 20);
  M5.Display.printf("%s  [%s]", isFocus ? "FOCUS" : "BREAK", running ? "RUN" : "PAUSE");

  int m = remainSec / 60;
  int s = remainSec % 60;
  M5.Display.setTextColor(TFT_WHITE, TFT_BLACK);
  M5.Display.setTextSize(7);
  M5.Display.setCursor(45, 85);
  M5.Display.printf("%02d:%02d", m, s);

  M5.Display.setTextSize(2);
  M5.Display.setTextColor(connected ? TFT_CYAN : TFT_DARKGREY, TFT_BLACK);
  M5.Display.setCursor(20, 175);
  M5.Display.printf("BLE: %s", connected ? "Connected" : "Advertising");

  M5.Display.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  M5.Display.setCursor(20, 212);
  M5.Display.print("A:Run/Pause  B:Skip  C:Reset");
}

void switchPhase() {
  isFocus = !isFocus;
  remainSec = isFocus ? focusSec : breakSec;
  running = false;
  M5.Speaker.tone(isFocus ? 1200 : 800, 180);
  drawUI();
  notifyState();
}

void handleCmd(const String& raw) {
  String cmd = raw;
  cmd.trim();
  if (cmd == "START") {
    running = true;
  } else if (cmd == "PAUSE") {
    running = false;
  } else if (cmd == "RESET") {
    running = false;
    remainSec = isFocus ? focusSec : breakSec;
  } else if (cmd.startsWith("SET:")) {
    int comma = cmd.indexOf(',');
    if (comma > 4) {
      int fMin = cmd.substring(4, comma).toInt();
      int bMin = cmd.substring(comma + 1).toInt();
      if (fMin > 0 && fMin <= 120) focusSec = fMin * 60;
      if (bMin > 0 && bMin <= 60)  breakSec = bMin * 60;
      running = false;
      remainSec = isFocus ? focusSec : breakSec;
    }
  }
  drawUI();
  notifyState();
}

class ServerCB : public BLEServerCallbacks {
  void onConnect(BLEServer*) override {
    connected = true;
    drawUI();
    notifyState();
  }
  void onDisconnect(BLEServer* s) override {
    connected = false;
    drawUI();
    s->getAdvertising()->start();
  }
};

class RxCB : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String v = c->getValue();
    if (v.length() > 0) {
      pendingCmd = v;          // 只暫存，不直接處理
      hasPendingCmd = true;
    }
  }
};

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  drawUI();

  BLEDevice::init("M5-Pomo");
  BLEServer* server = BLEDevice::createServer();
  server->setCallbacks(new ServerCB());

  BLEService* svc = server->createService(SERVICE_UUID);
  txChar = svc->createCharacteristic(TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  txChar->addDescriptor(new BLE2902());

  BLECharacteristic* rxChar = svc->createCharacteristic(
    RX_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rxChar->setCallbacks(new RxCB());

  svc->start();
  BLEDevice::getAdvertising()->addServiceUUID(SERVICE_UUID);
  BLEDevice::getAdvertising()->start();
}

void loop() {
  M5.update();

  // 在主迴圈安全處理 BLE 指令
  if (hasPendingCmd) {
    hasPendingCmd = false;
    handleCmd(pendingCmd);
  }

  // 實體按鈕
  if (M5.BtnA.wasPressed()) {
    running = !running;
    drawUI();
    notifyState();
  }
  if (M5.BtnB.wasPressed()) {
    switchPhase();
  }
  if (M5.BtnC.wasPressed()) {
    running = false;
    remainSec = isFocus ? focusSec : breakSec;
    drawUI();
    notifyState();
  }

  // 計時
  uint32_t now = millis();
  if (running && now - lastTick >= 1000) {
    lastTick = now;
    if (remainSec > 0) {
      remainSec--;
      drawUI();
      if (now - lastNotify >= 1000) {
        lastNotify = now;
        notifyState();
      }
    } else {
      switchPhase();
    }
  }
  delay(20);
}
