#include <ESP32Servo.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>

// ==================================================
// SERVO
// Arduino Nano ESP32 physical D9 = ESP32 GPIO18
// ==================================================

Servo motor;

const int SERVO_PIN = 18;

// Your calibrated continuous-servo values
const int RUN_PULSE  = 1607;
const int STOP_PULSE = 1520;
const int MAX_RUN_PULSE = 1700;
const int SPEED_STEP = 10;

// Wind-down duration
const unsigned long WIND_DOWN_TIME = 20000;  // 20 seconds

// ==================================================
// BLE
// ==================================================

static const char* DEVICE_NAME = "Wearable Servo";

#define SERVICE_UUID      "7d65d5b0-3b2e-4fe1-8f9f-80d8650b0001"
#define COMMAND_CHAR_UUID "7d65d5b0-3b2e-4fe1-8f9f-80d8650b0002"

BLEServer* pServer = nullptr;
BLECharacteristic* pCommandCharacteristic = nullptr;

bool deviceConnected = false;
bool oldDeviceConnected = false;

String pendingCommand = "";
bool commandWaiting = false;

// ==================================================
// MOTOR STATE
// ==================================================

enum MotorMode {
  STOPPED,
  RUNNING,
  TIMED_RUNNING,
  WINDING_DOWN
};

MotorMode motorMode = STOPPED;

unsigned long timedRunStart = 0;
unsigned long timedRunDuration = 0;

unsigned long windDownStart = 0;
int windDownStartPulse = RUN_PULSE;

int currentPulse = STOP_PULSE;

// ==================================================
// MOTOR FUNCTIONS
// ==================================================

void writeServoPulse(int pulse) {
  currentPulse = pulse;
  motor.writeMicroseconds(pulse);
}

void stopMotor() {
  writeServoPulse(STOP_PULSE);
  motorMode = STOPPED;

  Serial.print("STOPPED at ");
  Serial.print(STOP_PULSE);
  Serial.println(" us");
}

void startMotor() {
  writeServoPulse(RUN_PULSE);
  motorMode = RUNNING;

  Serial.print("STARTED at default speed: ");
  Serial.print(RUN_PULSE);
  Serial.println(" us");
}

void adjustMotorSpeed(int change) {
  if (motorMode != RUNNING && motorMode != TIMED_RUNNING) {
    Serial.println("SPEED CHANGE ignored: start the motor first.");
    return;
  }

  int nextPulse = currentPulse + change;
  if (nextPulse < STOP_PULSE) nextPulse = STOP_PULSE;
  if (nextPulse > MAX_RUN_PULSE) nextPulse = MAX_RUN_PULSE;

  if (nextPulse <= STOP_PULSE) {
    stopMotor();
    Serial.println("Minimum speed reached; motor stopped.");
    return;
  }

  writeServoPulse(nextPulse);
  Serial.print("SPEED ADJUSTED to ");
  Serial.print(nextPulse);
  Serial.println(" us");
}

void startWindDown() {
  // If already stopped, do nothing.
  if (motorMode == STOPPED) {
    Serial.println("WIND-DOWN requested, but motor is already stopped.");
    return;
  }

  windDownStartPulse = currentPulse;

  // If currentPulse somehow equals/undershoots STOP, just stop.
  if (windDownStartPulse <= STOP_PULSE) {
    stopMotor();
    return;
  }

  windDownStart = millis();
  motorMode = WINDING_DOWN;

  Serial.print("WIND-DOWN STARTED from ");
  Serial.print(windDownStartPulse);
  Serial.println(" us");
  Serial.println("Gradually stopping over 20 seconds...");
}

void startTimedRun(unsigned long durationSeconds) {
  if (durationSeconds == 0) {
    Serial.println("TIMED run rejected: duration must be > 0.");
    return;
  }

  timedRunDuration = durationSeconds * 1000UL;
  timedRunStart = millis();

  writeServoPulse(RUN_PULSE);
  motorMode = TIMED_RUNNING;

  Serial.print("TIMED START: ");
  Serial.print(durationSeconds);
  Serial.println(" seconds at default speed");
  Serial.println("20-second wind-down will begin automatically.");
}

// ==================================================
// COMMAND PROCESSING
// ==================================================

void processCommand(String command) {
  command.trim();
  command.toUpperCase();

  Serial.print("BLE COMMAND: ");
  Serial.println(command);

  if (command == "START") {
    startMotor();
  }
  else if (command == "STOP") {
    stopMotor();
  }
  else if (command == "FASTER") {
    adjustMotorSpeed(SPEED_STEP);
  }
  else if (command == "SLOWER") {
    adjustMotorSpeed(-SPEED_STEP);
  }
  else if (command == "WINDDOWN") {
    startWindDown();
  }
  else if (command.startsWith("TIMED:")) {
    String secondsText = command.substring(6);
    unsigned long seconds = secondsText.toInt();
    startTimedRun(seconds);
  }
  else {
    Serial.println("Unknown command");
  }
}

// ==================================================
// BLE CALLBACKS
// ==================================================

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* pServer) override {
    deviceConnected = true;
    Serial.println("iPhone connected via BLE");
  }

  void onDisconnect(BLEServer* pServer) override {
    deviceConnected = false;

    // Safety: stop immediately if the phone disconnects.
    stopMotor();

    Serial.println("BLE disconnected");
  }
};

class CommandCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* pCharacteristic) override {
    std::string value = pCharacteristic->getValue();

    if (value.length() > 0) {
      pendingCommand = "";

      for (size_t i = 0; i < value.length(); i++) {
        pendingCommand += (char)value[i];
      }

      commandWaiting = true;
    }
  }
};

// ==================================================
// SETUP
// ==================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("NANO ESP32 BLE WEARABLE SERVO");
  Serial.println("-----------------------------");

  motor.setPeriodHertz(50);
  motor.attach(SERVO_PIN, 500, 2500);

  stopMotor();

  BLEDevice::init(DEVICE_NAME);

  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  BLEService* pService = pServer->createService(SERVICE_UUID);

  pCommandCharacteristic = pService->createCharacteristic(
    COMMAND_CHAR_UUID,
    BLECharacteristic::PROPERTY_WRITE |
    BLECharacteristic::PROPERTY_WRITE_NR
  );

  pCommandCharacteristic->setCallbacks(new CommandCallbacks());

  pService->start();

  BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);

  BLEDevice::startAdvertising();

  Serial.println("BLE READY");
  Serial.println("Device name: Wearable Servo");
  Serial.println("Commands: START, STOP, FASTER, SLOWER, WINDDOWN, TIMED:<seconds>");
  Serial.println("Waiting for iPhone...");
}

// ==================================================
// LOOP
// ==================================================

void loop() {
  // Handle BLE command
  if (commandWaiting) {
    commandWaiting = false;
    processCommand(pendingCommand);
  }

  // Timed run: after selected time, automatically wind down.
  if (motorMode == TIMED_RUNNING) {
    if (millis() - timedRunStart >= timedRunDuration) {
      startWindDown();
    }
  }

  // 20-second gradual wind-down
  else if (motorMode == WINDING_DOWN) {
    unsigned long elapsed = millis() - windDownStart;

    if (elapsed >= WIND_DOWN_TIME) {
      stopMotor();
    }
    else {
      float progress = (float)elapsed / (float)WIND_DOWN_TIME;

      int pulse =
        windDownStartPulse +
        ((STOP_PULSE - windDownStartPulse) * progress);

      writeServoPulse(pulse);
    }
  }

  // Restart BLE advertising after disconnect
  if (!deviceConnected && oldDeviceConnected) {
    delay(250);
    pServer->startAdvertising();
    Serial.println("Advertising restarted");
    oldDeviceConnected = deviceConnected;
  }

  if (deviceConnected && !oldDeviceConnected) {
    oldDeviceConnected = deviceConnected;
  }

  delay(10);
}
