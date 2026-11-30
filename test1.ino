#include <DHT.h>

// 1. HARDWARE PIN DEFINITIONS (Match your circuit wiring)
#define EC_PIN        34     // EC Sensor Analog Output (ADC1 pin)
#define DHT_PIN       4      // DHT Sensor Data Pin
#define DHT_TYPE      DHT22  // Change to DHT11 if using the blue DHT11 module
#define TRIG_PIN      5      // Ultrasonic HC-SR04 Trig
#define ECHO_PIN      18     // Ultrasonic HC-SR04 Echo

#define RELAY_PUMP1   25     // Relay IN1: Pump 1 - Fresh Water (Dilution)
#define RELAY_PUMP2   26     // Relay IN2: Pump 2 - Drain / Brine Removal
#define RELAY_PUMP3   27     // Relay IN3: Pump 3 - Main Crop Irrigation

// Standard 5V relay modules are Active-LOW (LOW = ON, HIGH = OFF)
#define PUMP_ON       LOW
#define PUMP_OFF      HIGH

// 2. THRESHOLDS & CALIBRATION (Adjust to match your tank height and crop)
#define EC_MAX_THRESHOLD      2000.0  // µS/cm: Salinity limit that triggers dilution
#define EC_TARGET_THRESHOLD   1200.0  // µS/cm: Safe salinity target to stop dilution
#define MIN_WATER_DISTANCE    10.0    // cm: Minimum gap from sensor (tank full limit)
#define MAX_EMPTY_DISTANCE    90.0    // cm: Maximum gap from sensor (tank empty limit)
#define EC_CALIBRATION_FACTOR 1.0     // Adjust after testing with standard EC buffer

// 3. TIMING SETTINGS
const unsigned long READ_INTERVAL = 2000; // Read sensors every 2 seconds (2000 ms)
unsigned long previousMillis = 0;

DHT dht(DHT_PIN, DHT_TYPE);

// Track current pump states
bool pump1State = false;
bool pump2State = false;
bool pump3State = false;
bool isBalancingSalinity = false;

// Helper function to switch relays and update state variables
void setPump(uint8_t relayPin, bool &stateVar, bool turnOn) {
  stateVar = turnOn;
  digitalWrite(relayPin, turnOn ? PUMP_ON : PUMP_OFF);
}

// Read averaged EC (Salinity) value in µS/cm
float readEC() {
  long adcSum = 0;
  for (int i = 0; i < 10; i++) {
    adcSum += analogRead(EC_PIN);
    delay(5);
  }
  float avgADC = adcSum / 10.0;
  float voltage = (avgADC / 4095.0) * 3.3;
  return voltage * 1000.0 * EC_CALIBRATION_FACTOR;
}

// Read water surface distance in cm from Ultrasonic HC-SR04
float readDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 30000); // 30ms timeout
  if (duration == 0) return -1.0;                 // Sensor out of range or disconnected
  return (duration * 0.0343) / 2.0;
}

void setup() {
  Serial.begin(115200);

  // Set all relay pins to OFF immediately on startup
  pinMode(RELAY_PUMP1, OUTPUT);
  pinMode(RELAY_PUMP2, OUTPUT);
  pinMode(RELAY_PUMP3, OUTPUT);
  digitalWrite(RELAY_PUMP1, PUMP_OFF);
  digitalWrite(RELAY_PUMP2, PUMP_OFF);
  digitalWrite(RELAY_PUMP3, PUMP_OFF);

  // Configure Ultrasonic pins
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  dht.begin();
  Serial.println("=== Standalone Salinity Control System Started ===");
}

void loop() {
  unsigned long currentMillis = millis();

  // Execute sensor check and pump control every 2 seconds
  if (currentMillis - previousMillis >= READ_INTERVAL) {
    previousMillis = currentMillis;

    float temperature = dht.readTemperature();
    float humidity    = dht.readHumidity();
    float ecValue     = readEC();
    float distance    = readDistance();

    // --- AUTOMATION LOGIC ---

    // Step 1: Check if salinity is dangerously high
    if (ecValue > EC_MAX_THRESHOLD) {
      isBalancingSalinity = true;

      // Immediately stop crop irrigation so salty water does not ruin the crop
      setPump(RELAY_PUMP3, pump3State, false);

      // Check tank water level before adding fresh water
      if (distance > 0 && distance < MIN_WATER_DISTANCE) {
        // Tank is nearly full: drain salty water first to prevent overflow
        setPump(RELAY_PUMP1, pump1State, false);
        setPump(RELAY_PUMP2, pump2State, true);
      } else {
        // Tank has room: pump in fresh water to dilute salinity
        setPump(RELAY_PUMP1, pump1State, true);
        setPump(RELAY_PUMP2, pump2State, false);
      }
    }
    // Step 2: Check if salinity has returned to safe target level
    else if (ecValue <= EC_TARGET_THRESHOLD) {
      isBalancingSalinity = false;

      // Stop dilution and drain pumps
      setPump(RELAY_PUMP1, pump1State, false);
      setPump(RELAY_PUMP2, pump2State, false);

      // Allow main crop irrigation (Pump 3) only if tank is not empty
      if (distance > 0 && distance < MAX_EMPTY_DISTANCE) {
        setPump(RELAY_PUMP3, pump3State, true);
      } else {
        setPump(RELAY_PUMP3, pump3State, false); // Prevent dry-running Pump 3
      }
    }
    // Step 3: Hysteresis zone (between EC_TARGET_THRESHOLD and EC_MAX_THRESHOLD)
    else {
      if (isBalancingSalinity) {
        // Keep diluting/draining until EC drops all the way to EC_TARGET_THRESHOLD
        if (distance > 0 && distance < MIN_WATER_DISTANCE) {
          setPump(RELAY_PUMP1, pump1State, false);
          setPump(RELAY_PUMP2, pump2State, true);
        } else {
          setPump(RELAY_PUMP1, pump1State, true);
          setPump(RELAY_PUMP2, pump2State, false);
        }
      }
    }

    // --- SERIAL MONITOR STATUS REPORT ---
    Serial.println("--------------------------------------------------");
    Serial.printf("Salinity (EC): %.1f uS/cm | Water Distance: %.1f cm\n", ecValue, distance);
    if (!isnan(temperature) && !isnan(humidity)) {
      Serial.printf("Temp: %.1f C | Humidity: %.1f %%\n", temperature, humidity);
    }
    Serial.printf("Pump 1 (Fresh): %s | Pump 2 (Drain): %s | Pump 3 (Crop): %s\n",
                  pump1State ? "ON" : "OFF",
                  pump2State ? "ON" : "OFF",
                  pump3State ? "ON" : "OFF");
  }
}
