#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BMP280.h>
#include <WiFi.h>
#include <PubSubClient.h>

// =====================================================
//                    WIFI SETTINGS
// =====================================================

#include "secrets.h"  // defines ssid and password

// =====================================================
//                    MQTT SETTINGS
// =====================================================

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;

const char* mqtt_topic = "incubator/data";

WiFiClient espClient;
PubSubClient client(espClient);

unsigned long lastMqttPublishMs = 0;
const unsigned long MQTT_INTERVAL_MS = 2000;

// =====================================================
//                    PIN DEFINITIONS
// =====================================================

constexpr uint8_t SDA_PIN = 21;
constexpr uint8_t SCL_PIN = 22;

constexpr uint8_t LCD_COLS = 16;
constexpr uint8_t LCD_ROWS = 2;

constexpr uint8_t DHT_PIN = 4;
constexpr uint8_t DHT_TYPE = DHT11;

constexpr uint8_t REED_PIN = 18;
constexpr uint8_t IR_PIN = 19;
constexpr uint8_t LDR_PIN = 23;

constexpr uint8_t WATER_ADC1_PIN = 34;
constexpr uint8_t GAS_ADC1_PIN = 35;
constexpr uint8_t BIO_POT_PIN = 33;

constexpr uint8_t BUZZER_PIN = 25;
constexpr uint8_t HUMIDIFIER_PIN = 26;
constexpr uint8_t FAN_PIN = 27;
constexpr uint8_t LED_PIN = 32;
constexpr uint8_t RED_LED_PIN = 13;

// =====================================================
//                    SETTINGS
// =====================================================

constexpr bool FAN_ACTIVE_LOW = false;

constexpr bool ENABLE_GAS_ALERT = true;
constexpr bool ENABLE_WATER_ALERT = true;
constexpr bool ENABLE_IR_ALERT = true;
constexpr bool ENABLE_DOOR_ALERT = true;

// =====================================================
//                    THRESHOLDS
// =====================================================

constexpr float TEMP_COLD_C = 15.0f;
constexpr float TEMP_HEATER_OFF_C = 17.0f;
constexpr float TEMP_HIGH_C = 37.5f;

constexpr float HUMIDIFIER_ON_PCT = 48.0f;
constexpr float HUMIDIFIER_OFF_PCT = 52.0f;

constexpr int GAS_THRESHOLD = 1800;
constexpr int WATER_MIN = 500;

constexpr bool IR_ALERT_HIGH = true;
constexpr bool DOOR_OPEN_HIGH = true;

constexpr unsigned long BEEP_ON_MS = 150;
constexpr unsigned long BEEP_OFF_MS = 150;

// =====================================================
//                    UPDATE INTERVALS
// =====================================================

constexpr unsigned long READ_INTERVAL_MS = 2000;
constexpr unsigned long PAGE_INTERVAL_MS = 2500;

constexpr int POT_CHANGE_THRESHOLD = 35;

// =====================================================
//                    SENSOR OBJECTS
// =====================================================

DHT dht(DHT_PIN, DHT_TYPE);
Adafruit_BMP280 bmp;

LiquidCrystal_I2C* lcd = nullptr;

uint8_t lcdAddr = 0;
bool bmpOk = false;

// =====================================================
//                    SENSOR VARIABLES
// =====================================================

float tempC = 0.0f;
float humidityPct = 0.0f;

bool dhtOk = false;

float pressureHpa = 0.0f;
float bmpTempC = 0.0f;

int bioPotRaw = 0;
int lastReportedPotRaw = -1000;

int bioPotPct = 0;
int oxygenSpO2Pct = 0;
int heartRateBpm = 0;

int reedRaw = 0;
int irRaw = 0;
int ldrRaw = 0;

int waterRaw = 0;
int gasRaw = 0;

// =====================================================
//                    ALERT VARIABLES
// =====================================================

bool doorAlert = false;
bool irAlert = false;
bool lowWater = false;
bool highGas = false;
bool highTemp = false;

bool fanOn = false;
bool humidifierOn = false;
bool redLedOn = false;

bool alertActive = false;

bool prevRedLedOn = false;
bool prevFanOn = false;
bool prevAlertActive = false;

// =====================================================
//                    LCD VARIABLES
// =====================================================

constexpr uint8_t LCD_PAGE_COUNT = 4;

uint8_t lcdPage = 0;

unsigned long lastReadMs = 0;
unsigned long lastPageMs = 0;
unsigned long lastBeepToggleMs = 0;

bool buzzerState = false;

// =====================================================
//                    WIFI CONNECTION
// =====================================================

void setup_wifi() {

  delay(10);

  Serial.println();
  Serial.println("Connecting to WiFi...");

  WiFi.mode(WIFI_STA);

  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {

    delay(500);

    Serial.print(".");
  }

  Serial.println();

  Serial.println("WiFi Connected!");

  Serial.print("IP Address: ");

  Serial.println(WiFi.localIP());
}

// =====================================================
//                    MQTT RECONNECT
// =====================================================

void reconnect() {

  while (!client.connected()) {

    Serial.print("Connecting to MQTT...");

    String clientId = "ESP32Incubator-";

    clientId += String(random(0xffff), HEX);

    if (client.connect(clientId.c_str())) {

      Serial.println("Connected!");

    }

    else {

      Serial.print("Failed, rc=");

      Serial.println(client.state());

      Serial.println("Retrying in 5 seconds...");

      delay(5000);
    }
  }
}

// =====================================================
//                    FAN CONTROL
// =====================================================

void setFanOutput(bool turnOn) {

  fanOn = turnOn;

  if (FAN_ACTIVE_LOW) {

    digitalWrite(FAN_PIN, fanOn ? LOW : HIGH);

  }

  else {

    digitalWrite(FAN_PIN, fanOn ? HIGH : LOW);
  }
}

// =====================================================
//                    BUZZER CONTROL
// =====================================================

void updateBuzzerAlert(bool isAlert, unsigned long nowMs) {

  if (!isAlert) {

    buzzerState = false;

    digitalWrite(BUZZER_PIN, LOW);

    return;
  }

  const unsigned long interval =
      buzzerState ? BEEP_ON_MS : BEEP_OFF_MS;

  if (nowMs - lastBeepToggleMs >= interval) {

    lastBeepToggleMs = nowMs;

    buzzerState = !buzzerState;

    digitalWrite(BUZZER_PIN, buzzerState ? HIGH : LOW);
  }
}

// =====================================================
//                    LCD ADDRESS SCAN
// =====================================================

uint8_t scanLcdAddress() {

  for (uint8_t addr = 1; addr < 127; addr++) {

    if (addr == 0x76 || addr == 0x77) {
      continue;
    }

    Wire.beginTransmission(addr);

    if (Wire.endTransmission() == 0) {

      return addr;
    }
  }

  return 0;
}

// =====================================================
//                    SERIAL REPORT
// =====================================================

void printStatusReport() {

  Serial.println("===== INCUBATOR FULL TEST =====");

  Serial.print("Temp DHT11 (C): ");

  Serial.println(dhtOk ? String(tempC, 1) : String("ERR"));

  Serial.print("Humidity DHT11 (%): ");

  Serial.println(dhtOk ? String(humidityPct, 1) : String("ERR"));

  Serial.print("Pressure BMP280 (hPa): ");

  Serial.println(bmpOk ? String(pressureHpa, 1) : String("N/A"));

  Serial.print("Oxygen SpO2 (Pot GPIO33): ");

  Serial.print(oxygenSpO2Pct);

  Serial.print("% | Heart Rate HR: ");

  Serial.print(heartRateBpm);

  Serial.print(" BPM (Raw=");

  Serial.print(bioPotRaw);

  Serial.print(", ");

  Serial.print(bioPotPct);

  Serial.println("%)");

  Serial.print("High Temp: ");

  Serial.println(highTemp ? "YES" : "NO");

  Serial.print("High Gas: ");

  Serial.println(highGas ? "YES" : "NO");

  Serial.print("Fan GPIO27: ");

  Serial.println(fanOn ? "ON" : "OFF");

  Serial.print("Humidifier GPIO26: ");

  Serial.println(humidifierOn ? "ON" : "OFF");

  Serial.print("Red LED / Heater GPIO13: ");

  Serial.println(redLedOn ? "ON" : "OFF");

  Serial.print("Reed Raw / Door: ");

  Serial.print(reedRaw);

  Serial.print(" / ");

  Serial.println(doorAlert ? "OPEN (ALERT)" : "CLOSED");

  Serial.print("IR Raw / Alert: ");

  Serial.print(irRaw);

  Serial.print(" / ");

  Serial.println(irAlert ? "ALERT" : "NORMAL");

  Serial.print("Gas ADC1: ");

  Serial.println(gasRaw);

  Serial.print("Water ADC1: ");

  Serial.println(waterRaw);

  Serial.print("LDR Raw: ");

  Serial.println(ldrRaw);

  Serial.print("Alarm: ");

  Serial.println(alertActive ? "ACTIVE" : "OFF");

  Serial.println("===============================");
}

// =====================================================
//                    LCD UPDATE
// =====================================================

void updateLcd() {

  if (lcd == nullptr) return;

  lcd->clear();

  if (lcdPage == 0) {

    lcd->setCursor(0, 0);

    lcd->print("T:");

    if (dhtOk) {

      lcd->print(tempC, 1);

      lcd->print("C H:");

      lcd->print((int)humidityPct);

      lcd->print("%");
    }

    else {

      lcd->print("ERR H:ERR");
    }

    lcd->setCursor(0, 1);

    lcd->print("G:");

    lcd->print(gasRaw);

    lcd->print(" W:");

    lcd->print(waterRaw);
  }

  else if (lcdPage == 1) {

    lcd->setCursor(0, 0);

    lcd->print("O2:");

    lcd->print(oxygenSpO2Pct);

    lcd->print("% HR:");

    lcd->print(heartRateBpm);

    lcd->setCursor(0, 1);

    lcd->print("P:");

    if (bmpOk) {

      lcd->print(pressureHpa, 0);

      lcd->print("hPa");
    }

    else {

      lcd->print("N/A");
    }
  }

  else if (lcdPage == 2) {

    lcd->setCursor(0, 0);

    lcd->print("FAN:");

    lcd->print(fanOn ? "ON " : "OFF");

    lcd->print(" HTR:");

    lcd->print(redLedOn ? "ON" : "OFF");

    lcd->setCursor(0, 1);

    lcd->print("IR:");

    lcd->print(irAlert ? "1" : "0");

    lcd->print(" D:");

    lcd->print(doorAlert ? "1" : "0");

    lcd->print(" L:");

    lcd->print(ldrRaw);
  }

  else {

    lcd->setCursor(0, 0);

    lcd->print("FAN:");

    lcd->print(fanOn ? "ON " : "OFF");

    lcd->print(" ALM:");

    lcd->print(alertActive ? "1" : "0");

    lcd->print(" BUZ:");

    lcd->print(alertActive ? "1" : "0");

    lcd->setCursor(0, 1);

    lcd->print("H2O:");

    lcd->print(humidifierOn ? "ON" : "OFF");

    lcd->print(" HTR:");

    lcd->print(redLedOn ? "ON" : "OFF");
  }
}

// =====================================================
//                    MQTT PUBLISH
// =====================================================

void publishMQTT() {

  if (!client.connected()) return;

  String payload = "{";

  payload += "\"temperature\":";
  payload += dhtOk ? String(tempC, 1) : "null";

  payload += ",\"humidity\":";
  payload += dhtOk ? String(humidityPct, 1) : "null";

  payload += ",\"pressure\":";
  payload += bmpOk ? String(pressureHpa, 1) : "null";

  payload += ",\"bmp_temperature\":";
  payload += bmpOk ? String(bmpTempC, 1) : "null";

  payload += ",\"oxygen\":";
  payload += String(oxygenSpO2Pct);

  payload += ",\"heart_rate\":";
  payload += String(heartRateBpm);

  payload += ",\"bio_pot_raw\":";
  payload += String(bioPotRaw);

  payload += ",\"bio_pot_percent\":";
  payload += String(bioPotPct);

  payload += ",\"gas\":";
  payload += String(gasRaw);

  payload += ",\"water\":";
  payload += String(waterRaw);

  payload += ",\"ldr\":";
  payload += String(ldrRaw);

  payload += ",\"reed\":";
  payload += String(reedRaw);

  payload += ",\"ir\":";
  payload += String(irRaw);

  payload += ",\"high_temp\":";
  payload += highTemp ? "true" : "false";

  payload += ",\"high_gas\":";
  payload += highGas ? "true" : "false";

  payload += ",\"low_water\":";
  payload += lowWater ? "true" : "false";

  payload += ",\"door_alert\":";
  payload += doorAlert ? "true" : "false";

  payload += ",\"ir_alert\":";
  payload += irAlert ? "true" : "false";

  payload += ",\"fan\":";
  payload += fanOn ? "true" : "false";

  payload += ",\"humidifier\":";
  payload += humidifierOn ? "true" : "false";

  payload += ",\"heater\":";
  payload += redLedOn ? "true" : "false";

  payload += ",\"alarm\":";
  payload += alertActive ? "true" : "false";

  payload += "}";

  bool success = client.publish(
      mqtt_topic,
      payload.c_str()
  );

  if (success) {

    Serial.println();

    Serial.println("MQTT PUBLISHED SUCCESSFULLY");

    Serial.print("Topic: ");

    Serial.println(mqtt_topic);

    Serial.print("Payload: ");

    Serial.println(payload);
  }

  else {

    Serial.println("MQTT Publish Failed!");
  }
}

// =====================================================
//                    SENSOR READING
// =====================================================

void readSensorsAndControl(
    unsigned long nowMs,
    bool forcePrint = false
) {

  float h = dht.readHumidity();

  float t = dht.readTemperature();

  dhtOk = !(isnan(h) || isnan(t));

  humidityPct = dhtOk ? h : 0.0f;

  tempC = dhtOk ? t : 0.0f;

  if (bmpOk) {

    pressureHpa = bmp.readPressure() / 100.0f;

    bmpTempC = bmp.readTemperature();
  }

  // Potentiometer Oxygen and Heart Rate

  bioPotRaw = analogRead(BIO_POT_PIN);

  int clampedRaw = constrain(bioPotRaw, 0, 4095);

  bioPotPct = map(clampedRaw, 0, 4095, 0, 100);

  oxygenSpO2Pct = map(clampedRaw, 0, 4095, 70, 100);

  heartRateBpm = map(clampedRaw, 0, 4095, 60, 140);

  // Read remaining sensors

  reedRaw = digitalRead(REED_PIN);

  irRaw = digitalRead(IR_PIN);

  ldrRaw = digitalRead(LDR_PIN);

  waterRaw = analogRead(WATER_ADC1_PIN);

  gasRaw = analogRead(GAS_ADC1_PIN);

  // Calculate alerts

  doorAlert = ENABLE_DOOR_ALERT &&
      (DOOR_OPEN_HIGH ? (reedRaw == HIGH) : (reedRaw == LOW));

  irAlert = ENABLE_IR_ALERT &&
      (IR_ALERT_HIGH ? (irRaw == HIGH) : (irRaw == LOW));

  lowWater = ENABLE_WATER_ALERT && (waterRaw < WATER_MIN);

  highGas = ENABLE_GAS_ALERT && (gasRaw >= GAS_THRESHOLD);

  highTemp = (dhtOk && tempC >= TEMP_HIGH_C);

  // RED LED / HEATER

  if (dhtOk && tempC < TEMP_COLD_C) {

    redLedOn = true;
  }

  else if (!dhtOk || tempC >= TEMP_HEATER_OFF_C) {

    redLedOn = false;
  }

  // HUMIDIFIER

  if (!dhtOk || lowWater) {

    humidifierOn = false;
  }

  else if (humidityPct < HUMIDIFIER_ON_PCT) {

    humidifierOn = true;
  }

  else if (humidityPct >= HUMIDIFIER_OFF_PCT) {

    humidifierOn = false;
  }

  // FAN CONTROL

  bool desiredFanState = (highTemp || highGas);

  alertActive = (highGas || lowWater || irAlert || doorAlert);

  // OUTPUTS

  digitalWrite(
      HUMIDIFIER_PIN,
      humidifierOn ? HIGH : LOW
  );

  setFanOutput(desiredFanState);

  digitalWrite(
      RED_LED_PIN,
      redLedOn ? HIGH : LOW
  );

  digitalWrite(
      LED_PIN,
      alertActive ? HIGH : LOW
  );

  // Detect changes

  bool potChanged =
      (abs(bioPotRaw - lastReportedPotRaw) >= POT_CHANGE_THRESHOLD);

  bool stateChanged =
      (redLedOn != prevRedLedOn) ||
      (fanOn != prevFanOn) ||
      (alertActive != prevAlertActive);

  if (potChanged) {

    lastReportedPotRaw = bioPotRaw;

    lcdPage = 1;

    lastPageMs = nowMs;
  }

  else if (
      stateChanged &&
      (redLedOn != prevRedLedOn || fanOn != prevFanOn)
  ) {

    lcdPage = 2;

    lastPageMs = nowMs;
  }

  if (forcePrint || potChanged || stateChanged) {

    printStatusReport();

    updateLcd();
  }

  prevRedLedOn = redLedOn;

  prevFanOn = fanOn;

  prevAlertActive = alertActive;
}

// =====================================================
//                    SETUP
// =====================================================

void setup() {

  Serial.begin(115200);

  delay(400);

  // Input pins

  pinMode(REED_PIN, INPUT_PULLUP);

  pinMode(IR_PIN, INPUT);

  pinMode(LDR_PIN, INPUT);

  // Output pins

  pinMode(BUZZER_PIN, OUTPUT);

  pinMode(HUMIDIFIER_PIN, OUTPUT);

  pinMode(FAN_PIN, OUTPUT);

  pinMode(LED_PIN, OUTPUT);

  pinMode(RED_LED_PIN, OUTPUT);

  // Initial output states

  digitalWrite(BUZZER_PIN, LOW);

  digitalWrite(HUMIDIFIER_PIN, LOW);

  setFanOutput(false);

  digitalWrite(LED_PIN, LOW);

  digitalWrite(RED_LED_PIN, LOW);

  // I2C

  Wire.begin(SDA_PIN, SCL_PIN);

  lcdAddr = scanLcdAddress();

  // ADC

  analogReadResolution(12);

  analogSetAttenuation(ADC_11db);

  // Sensors

  dht.begin();

  if (bmp.begin(0x76) || bmp.begin(0x77)) {

    bmpOk = true;
  }

  // LCD

  if (lcdAddr != 0) {

    lcd = new LiquidCrystal_I2C(
        lcdAddr,
        LCD_COLS,
        LCD_ROWS
    );

    lcd->init();

    lcd->backlight();

    lcd->clear();

    lcd->setCursor(0, 0);

    lcd->print("Incubator Ready");

    lcd->setCursor(0, 1);

    lcd->print("FAN:OFF HTR:OFF");
  }

  // Initial sensor reading

  const unsigned long startMs = millis();

  readSensorsAndControl(startMs, true);

  updateLcd();

  lastReadMs = startMs;

  lastPageMs = startMs;

  lastBeepToggleMs = startMs;

  // WIFI

  setup_wifi();

  // MQTT

  client.setServer(mqtt_server, mqtt_port);

  client.setBufferSize(512);

  randomSeed(micros());

  reconnect();

  Serial.println();

  Serial.println("INCUBATOR MQTT SYSTEM READY");

  Serial.println("Waiting to publish sensor data...");
}

// =====================================================
//                    LOOP
// =====================================================

void loop() {

  const unsigned long now = millis();

  // MQTT CONNECTION

  if (WiFi.status() != WL_CONNECTED) {

    setup_wifi();
  }

  if (!client.connected()) {

    reconnect();
  }

  client.loop();

  // FAST POTENTIOMETER POLLING

  static unsigned long lastFastPollMs = 0;

  if (now - lastFastPollMs >= 200) {

    lastFastPollMs = now;

    int currentPot = analogRead(BIO_POT_PIN);

    if (
        abs(currentPot - lastReportedPotRaw) >=
        POT_CHANGE_THRESHOLD
    ) {

      readSensorsAndControl(now, true);

      lastReadMs = now;
    }
  }

  // SENSOR UPDATE

  if (now - lastReadMs >= READ_INTERVAL_MS) {

    lastReadMs = now;

    readSensorsAndControl(now, true);
  }

  // LCD PAGE UPDATE

  if (now - lastPageMs >= PAGE_INTERVAL_MS) {

    lastPageMs = now;

    lcdPage = (lcdPage + 1) % LCD_PAGE_COUNT;

    updateLcd();
  }

  // BUZZER UPDATE

  updateBuzzerAlert(alertActive, now);

  // MQTT PUBLISH EVERY 2 SECONDS

  if (now - lastMqttPublishMs >= MQTT_INTERVAL_MS) {

    lastMqttPublishMs = now;

    publishMQTT();
  }
}