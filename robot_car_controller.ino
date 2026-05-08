#include <stdlib.h>
#include <string.h>

// Pin map after rewiring:
// D2  -> left encoder OUT
// D3  -> right encoder OUT
// A0  -> ultrasonic TRIG
// A1  -> ultrasonic ECHO
// A2  -> left headlight
// A3  -> right headlight
// A4  -> buzzer
const uint8_t LEFT_ENCODER_PIN = 2;
const uint8_t RIGHT_ENCODER_PIN = 3;

const uint8_t ENA_PIN = 5;
const uint8_t ENB_PIN = 6;
const uint8_t IN1_PIN = 7;
const uint8_t IN2_PIN = 8;
const uint8_t IN3_PIN = 9;
const uint8_t IN4_PIN = 10;

const uint8_t TRIG_PIN = A0;
const uint8_t ECHO_PIN = A1;
const uint8_t HEADLIGHT_LEFT_PIN = A2;
const uint8_t HEADLIGHT_RIGHT_PIN = A3;
const uint8_t BUZZER_PIN = A4;

const bool LEFT_MOTOR_INVERTED = false;
const bool RIGHT_MOTOR_INVERTED = false;

// Encoder wheel geometry.
// Each wheel encoder disk has 20 holes, so 20 pulses correspond to 1 wheel revolution.
const float ENCODER_PULSES_PER_REVOLUTION = 20.0f;

// Timing and smoothing setup.
// PID runs every 50 ms.
// Encoder debug telemetry is sent every 1 second.
// Speed is calculated from a moving average of the last 10 valid pulse periods.
const unsigned int BUZZER_TONE_HZ = 2400;
const unsigned long PARTY_INTERVAL_MS = 250;
const unsigned long PID_CONTROL_INTERVAL_MS = 50;
const unsigned long ENCODER_REPORT_INTERVAL_MS = 1000;

const uint8_t ENCODER_SMOOTHING_SAMPLES = 10;
const unsigned long MIN_VALID_PERIOD_US = 2000UL;
const unsigned long MAX_VALID_PERIOD_US = 1000000UL;
const unsigned long MIN_STOP_TIMEOUT_US = 250000UL;
const uint8_t STOP_TIMEOUT_MULTIPLIER = 3;

// Motion tuning values.
// MOTOR_START_PWM is the minimum PWM at which the motor starts moving reliably.
// MAX_TARGET_WHEEL_RPS is the maximum wheel speed target used for analog joystick control.
const uint8_t MOTOR_START_PWM = 110;
const float MAX_TARGET_WHEEL_RPS = 1.00f;
const float FORWARD_TARGET_WHEEL_RPS = 0.80f;
const float TURN_TARGET_WHEEL_RPS = 0.60f;
const float CURVE_TARGET_WHEEL_RPS = 0.40f;
const float DRIVE_INPUT_DEADZONE = 0.08f;
const float MOVING_TURN_MIN_INNER_RATIO = 0.10f;
const float MOVING_TURN_OUTER_BOOST = 0.35f;
const float STEERING_ASSIST_THROTTLE = 0.45f;
const float LEFT_TURN_STEERING_GAIN = 1.65f;
const float RIGHT_TURN_STEERING_GAIN = 1.00f;
const float LEFT_TURN_MIN_INNER_RATIO = 0.03f;
const float LEFT_TURN_OUTER_BOOST = 0.60f;

// Main PID coefficients.
// Start tuning with KI = 0 and KD = 0, then adjust KP first.
float PID_KP = 6.0f;
float PID_KI = 0.8f;
float PID_KD = 0.15f;

const float PID_INTEGRAL_LIMIT = 80.0f;
const float PID_CORRECTION_LIMIT = 90.0f;

struct EncoderState {
  volatile unsigned long lastPulseUs;
  volatile unsigned long periodsUs[ENCODER_SMOOTHING_SAMPLES];
  volatile unsigned long periodsSumUs;
  volatile uint8_t periodsCount;
  volatile uint8_t periodsIndex;
  volatile bool pulseSeenSinceReport;
};

struct WheelState {
  EncoderState encoder;
  float targetWheelRps;
  float measuredPulseHz;
  float measuredWheelRps;
  float measuredPeriodMs;
  float integral;
  float previousError;
  uint8_t pwmOutput;
  bool directionForward;
};

struct EncoderSnapshot {
  unsigned long lastPulseUs;
  unsigned long periodsSumUs;
  uint8_t periodsCount;
  bool pulseSeenSinceReport;
};

WheelState leftWheel;
WheelState rightWheel;

char commandBuffer[64];
uint8_t commandLength = 0;

bool lightsOn = false;
bool hornOn = false;
bool partyModeEnabled = false;
bool partyPhaseOn = false;
bool encoderStreamEnabled = false;
char lastCommand[24] = "STOP";
float lastMotionDirection = 0.0f;

unsigned long lastPartyStepAt = 0;
unsigned long lastPidControlAt = 0;
unsigned long lastEncoderReportAt = 0;

void setup() {
  Serial.begin(9600);

  pinMode(LEFT_ENCODER_PIN, INPUT);
  pinMode(RIGHT_ENCODER_PIN, INPUT);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  pinMode(ENA_PIN, OUTPUT);
  pinMode(ENB_PIN, OUTPUT);
  pinMode(IN1_PIN, OUTPUT);
  pinMode(IN2_PIN, OUTPUT);
  pinMode(IN3_PIN, OUTPUT);
  pinMode(IN4_PIN, OUTPUT);

  pinMode(HEADLIGHT_LEFT_PIN, OUTPUT);
  pinMode(HEADLIGHT_RIGHT_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  stopMotors();
  setLights(false);
  setHorn(false);

  // Encoder interrupts.
  // If a sensor counts on the opposite transition, change RISING to FALLING here.
  attachInterrupt(digitalPinToInterrupt(LEFT_ENCODER_PIN), onLeftEncoderPulse, RISING);
  attachInterrupt(digitalPinToInterrupt(RIGHT_ENCODER_PIN), onRightEncoderPulse, RISING);

  Serial.println("READY ROBOT_CAR");
  printStatus();
}

void loop() {
  readBluetoothCommands();
  updatePidControl();
  updatePartyMode();
  reportEncoderTelemetryIfNeeded();
}

void onLeftEncoderPulse() {
  handleEncoderPulse(leftWheel.encoder);
}

void onRightEncoderPulse() {
  handleEncoderPulse(rightWheel.encoder);
}

void handleEncoderPulse(EncoderState& encoder) {
  const unsigned long nowUs = micros();
  const unsigned long previousPulseUs = encoder.lastPulseUs;
  encoder.lastPulseUs = nowUs;

  if (previousPulseUs == 0) {
    return;
  }

  const unsigned long periodUs = nowUs - previousPulseUs;
  if (periodUs < MIN_VALID_PERIOD_US || periodUs > MAX_VALID_PERIOD_US) {
    return;
  }

  encoder.pulseSeenSinceReport = true;

  if (encoder.periodsCount < ENCODER_SMOOTHING_SAMPLES) {
    encoder.periodsUs[encoder.periodsIndex] = periodUs;
    encoder.periodsSumUs += periodUs;
    encoder.periodsCount++;
  } else {
    encoder.periodsSumUs -= encoder.periodsUs[encoder.periodsIndex];
    encoder.periodsUs[encoder.periodsIndex] = periodUs;
    encoder.periodsSumUs += periodUs;
  }

  encoder.periodsIndex = (encoder.periodsIndex + 1) % ENCODER_SMOOTHING_SAMPLES;
}

void readBluetoothCommands() {
  while (Serial.available() > 0) {
    const char incoming = static_cast<char>(Serial.read());

    if (incoming == '\r') {
      continue;
    }

    if (incoming == '\n') {
      if (commandLength > 0) {
        commandBuffer[commandLength] = '\0';
        normalizeCommand(commandBuffer);
        handleCommand(commandBuffer);
        commandLength = 0;
      }
      continue;
    }

    if (commandLength < sizeof(commandBuffer) - 1) {
      commandBuffer[commandLength++] = incoming;
    } else {
      commandLength = 0;
      Serial.println("ERR BUFFER_OVERFLOW");
    }
  }
}

void normalizeCommand(char* command) {
  uint8_t readIndex = 0;
  uint8_t writeIndex = 0;

  while (command[readIndex] == ' ' || command[readIndex] == '\t') {
    readIndex++;
  }

  while (command[readIndex] != '\0') {
    char current = command[readIndex++];

    if (current >= 'a' && current <= 'z') {
      current = current - ('a' - 'A');
    }

    command[writeIndex++] = current;
  }

  while (writeIndex > 0 && (command[writeIndex - 1] == ' ' || command[writeIndex - 1] == '\t')) {
    writeIndex--;
  }

  command[writeIndex] = '\0';
}

void handleCommand(const char* command) {
  if (command[0] == '\0') {
    return;
  }

  if (strncmp(command, "DRIVE:", 6) == 0) {
    handleDriveCommand(command + 6);
  } else if (strcmp(command, "FORWARD") == 0) {
    driveForward();
  } else if (strcmp(command, "BACK") == 0) {
    driveBackward();
  } else if (strcmp(command, "LEFT") == 0) {
    turnLeft();
  } else if (strcmp(command, "RIGHT") == 0) {
    turnRight();
  } else if (strcmp(command, "FORWARD_LEFT") == 0) {
    driveForwardLeft();
  } else if (strcmp(command, "FORWARD_RIGHT") == 0) {
    driveForwardRight();
  } else if (strcmp(command, "BACK_LEFT") == 0) {
    driveBackwardLeft();
  } else if (strcmp(command, "BACK_RIGHT") == 0) {
    driveBackwardRight();
  } else if (strcmp(command, "STOP") == 0) {
    stopDrive();
    rememberCommand("STOP");
    printOk("STOP");
  } else if (strcmp(command, "LIGHTS_ON") == 0) {
    partyModeEnabled = false;
    partyPhaseOn = false;
    setLights(true);
    printOk("LIGHTS_ON");
  } else if (strcmp(command, "LIGHTS_OFF") == 0) {
    partyModeEnabled = false;
    partyPhaseOn = false;
    setLights(false);
    printOk("LIGHTS_OFF");
  } else if (strcmp(command, "HORN_ON") == 0) {
    partyModeEnabled = false;
    partyPhaseOn = false;
    setHorn(true);
    printOk("HORN_ON");
  } else if (strcmp(command, "HORN_OFF") == 0) {
    partyModeEnabled = false;
    partyPhaseOn = false;
    setHorn(false);
    printOk("HORN_OFF");
  } else if (strcmp(command, "/CIRCLE") == 0) {
    startCircleMode();
  } else if (strcmp(command, "/PARTY") == 0) {
    startPartyMode();
  } else if (strcmp(command, "/STOP") == 0) {
    stopAllModes();
  } else if (strcmp(command, "ENC_STREAM_ON") == 0) {
    setEncoderStream(true);
  } else if (strcmp(command, "ENC_STREAM_OFF") == 0) {
    setEncoderStream(false);
  } else if (strcmp(command, "STATUS") == 0 || strcmp(command, "PING") == 0) {
    printStatus();
  } else if (strcmp(command, "HELP") == 0) {
    Serial.println("CMDS DRIVE:<THROTTLE>:<STEERING> FORWARD BACK LEFT RIGHT FORWARD_LEFT FORWARD_RIGHT BACK_LEFT BACK_RIGHT STOP LIGHTS_ON LIGHTS_OFF HORN_ON HORN_OFF /CIRCLE /PARTY /STOP STATUS ENC_STREAM_ON ENC_STREAM_OFF");
  } else {
    Serial.print("ERR UNKNOWN ");
    Serial.println(command);
  }
}

void handleDriveCommand(const char* payload) {
  const char* separator = strchr(payload, ':');
  if (separator == NULL) {
    Serial.println("ERR DRIVE_FORMAT");
    return;
  }

  char throttleBuffer[16];
  const size_t throttleLength = separator - payload;
  if (throttleLength == 0 || throttleLength >= sizeof(throttleBuffer)) {
    Serial.println("ERR DRIVE_THROTTLE");
    return;
  }

  memcpy(throttleBuffer, payload, throttleLength);
  throttleBuffer[throttleLength] = '\0';

  const float throttle = static_cast<float>(atof(throttleBuffer));
  const float steering = static_cast<float>(atof(separator + 1));

  applyAnalogDrive(throttle, steering);
  rememberCommand("DRIVE");
}

void applyAnalogDrive(float throttleInput, float steeringInput) {
  float throttle = normalizeDriveInput(throttleInput);
  const float steering = normalizeDriveInput(steeringInput);
  float throttleMagnitude = absoluteFloat(throttle);
  const float steeringMagnitude = absoluteFloat(steering);
  const bool isLeftTurn = steering < 0.0f;
  const float steeringGain = steering < 0.0f ? LEFT_TURN_STEERING_GAIN : RIGHT_TURN_STEERING_GAIN;
  const float adjustedSteeringMagnitude = clampFloat(steeringMagnitude * steeringGain, 0.0f, 1.0f);
  const float movingTurnInnerRatio = isLeftTurn ? LEFT_TURN_MIN_INNER_RATIO : MOVING_TURN_MIN_INNER_RATIO;
  const float movingTurnOuterBoost = isLeftTurn ? LEFT_TURN_OUTER_BOOST : MOVING_TURN_OUTER_BOOST;

  if (throttleMagnitude < 0.01f && steeringMagnitude < 0.01f) {
    stopDrive();
    return;
  }

  if (throttleMagnitude < 0.05f) {
    if (lastMotionDirection != 0.0f) {
      // If the car was already moving, keep it moving in the same direction while steering.
      throttle = lastMotionDirection * STEERING_ASSIST_THROTTLE;
      throttleMagnitude = absoluteFloat(throttle);
    } else {
      // From standstill, preserve the old spin-in-place behavior.
      setDriveTargets(steering * TURN_TARGET_WHEEL_RPS, -steering * TURN_TARGET_WHEEL_RPS);
      return;
    }
  } else {
    lastMotionDirection = throttle >= 0.0f ? 1.0f : -1.0f;
  }

  // While moving, keep both wheels turning in the same direction.
  // Steering should create a clear difference between outer and inner wheel so the car follows an arc.
  const float directionSign = throttle >= 0.0f ? 1.0f : -1.0f;
  const float innerMagnitude = maxFloat(
    throttleMagnitude * movingTurnInnerRatio,
    throttleMagnitude * (1.0f - adjustedSteeringMagnitude)
  );
  const float outerMagnitude = clampFloat(
    throttleMagnitude + adjustedSteeringMagnitude * movingTurnOuterBoost,
    throttleMagnitude,
    1.0f
  );

  float leftMix = throttleMagnitude;
  float rightMix = throttleMagnitude;

  if (steering > 0.0f) {
    leftMix = outerMagnitude;
    rightMix = innerMagnitude;
  } else if (steering < 0.0f) {
    leftMix = innerMagnitude;
    rightMix = outerMagnitude;
  }

  leftMix = clampFloat(leftMix * directionSign, -1.0f, 1.0f);
  rightMix = clampFloat(rightMix * directionSign, -1.0f, 1.0f);

  setDriveTargets(leftMix * MAX_TARGET_WHEEL_RPS, rightMix * MAX_TARGET_WHEEL_RPS);
}

void driveForward() {
  setDriveTargets(FORWARD_TARGET_WHEEL_RPS, FORWARD_TARGET_WHEEL_RPS);
  rememberCommand("FORWARD");
  printOk("FORWARD");
}

void driveBackward() {
  setDriveTargets(-FORWARD_TARGET_WHEEL_RPS, -FORWARD_TARGET_WHEEL_RPS);
  rememberCommand("BACK");
  printOk("BACK");
}

void turnLeft() {
  setDriveTargets(-TURN_TARGET_WHEEL_RPS, TURN_TARGET_WHEEL_RPS);
  rememberCommand("LEFT");
  printOk("LEFT");
}

void turnRight() {
  setDriveTargets(TURN_TARGET_WHEEL_RPS, -TURN_TARGET_WHEEL_RPS);
  rememberCommand("RIGHT");
  printOk("RIGHT");
}

void driveForwardLeft() {
  setDriveTargets(CURVE_TARGET_WHEEL_RPS, FORWARD_TARGET_WHEEL_RPS);
  rememberCommand("FORWARD_LEFT");
  printOk("FORWARD_LEFT");
}

void driveForwardRight() {
  setDriveTargets(FORWARD_TARGET_WHEEL_RPS, CURVE_TARGET_WHEEL_RPS);
  rememberCommand("FORWARD_RIGHT");
  printOk("FORWARD_RIGHT");
}

void driveBackwardLeft() {
  setDriveTargets(-CURVE_TARGET_WHEEL_RPS, -FORWARD_TARGET_WHEEL_RPS);
  rememberCommand("BACK_LEFT");
  printOk("BACK_LEFT");
}

void driveBackwardRight() {
  setDriveTargets(-FORWARD_TARGET_WHEEL_RPS, -CURVE_TARGET_WHEEL_RPS);
  rememberCommand("BACK_RIGHT");
  printOk("BACK_RIGHT");
}

void startCircleMode() {
  setDriveTargets(CURVE_TARGET_WHEEL_RPS, FORWARD_TARGET_WHEEL_RPS);
  rememberCommand("/CIRCLE");
  printOk("/CIRCLE");
}

void startPartyMode() {
  partyModeEnabled = true;
  partyPhaseOn = false;
  lastPartyStepAt = 0;
  setLights(false);
  setHorn(false);
  rememberCommand("/PARTY");
  printOk("/PARTY");
}

void stopAllModes() {
  partyModeEnabled = false;
  partyPhaseOn = false;
  stopDrive();
  setLights(false);
  setHorn(false);
  rememberCommand("/STOP");
  printOk("/STOP");
}

void updatePartyMode() {
  if (!partyModeEnabled) {
    return;
  }

  const unsigned long now = millis();
  if (now - lastPartyStepAt < PARTY_INTERVAL_MS) {
    return;
  }

  lastPartyStepAt = now;
  partyPhaseOn = !partyPhaseOn;
  setLights(partyPhaseOn);
  setHorn(partyPhaseOn);
}

void updatePidControl() {
  const unsigned long nowMs = millis();
  if (lastPidControlAt == 0) {
    lastPidControlAt = nowMs;
    return;
  }

  if (nowMs - lastPidControlAt < PID_CONTROL_INTERVAL_MS) {
    return;
  }

  const float dtSeconds = (nowMs - lastPidControlAt) / 1000.0f;
  lastPidControlAt = nowMs;

  const unsigned long nowUs = micros();
  updateWheelMeasurement(leftWheel, nowUs);
  updateWheelMeasurement(rightWheel, nowUs);

  updateWheelPid(leftWheel, ENA_PIN, IN1_PIN, IN2_PIN, LEFT_MOTOR_INVERTED, dtSeconds);
  updateWheelPid(rightWheel, ENB_PIN, IN3_PIN, IN4_PIN, RIGHT_MOTOR_INVERTED, dtSeconds);
}

void updateWheelMeasurement(WheelState& wheel, unsigned long nowUs) {
  // This block converts raw encoder pulse timing into:
  // measuredPeriodMs  -> averaged time between pulses
  // measuredPulseHz   -> pulse frequency f
  // measuredWheelRps  -> wheel revolutions per second using 20 holes per wheel
  // It also forces the values to 0 if pulses stopped arriving for too long.
  const EncoderSnapshot snapshot = snapshotEncoder(wheel.encoder, false);

  if (snapshot.periodsCount == 0 || snapshot.lastPulseUs == 0) {
    wheel.measuredPeriodMs = 0.0f;
    wheel.measuredPulseHz = 0.0f;
    wheel.measuredWheelRps = 0.0f;
    return;
  }

  const float averagePeriodUs = static_cast<float>(snapshot.periodsSumUs) / snapshot.periodsCount;
  unsigned long timeoutUs = MIN_STOP_TIMEOUT_US;
  const unsigned long adaptiveTimeoutUs = static_cast<unsigned long>(averagePeriodUs) * STOP_TIMEOUT_MULTIPLIER;

  if (adaptiveTimeoutUs > timeoutUs) {
    timeoutUs = adaptiveTimeoutUs;
  }

  if (nowUs - snapshot.lastPulseUs > timeoutUs) {
    wheel.measuredPeriodMs = 0.0f;
    wheel.measuredPulseHz = 0.0f;
    wheel.measuredWheelRps = 0.0f;
    return;
  }

  wheel.measuredPeriodMs = averagePeriodUs / 1000.0f;
  wheel.measuredPulseHz = 1000000.0f / averagePeriodUs;
  wheel.measuredWheelRps = wheel.measuredPulseHz / ENCODER_PULSES_PER_REVOLUTION;
}

void updateWheelPid(
  WheelState& wheel,
  uint8_t enablePin,
  uint8_t pinA,
  uint8_t pinB,
  bool inverted,
  float dtSeconds
) {
  // Core PID loop.
  // targetWheelRps is the desired wheel speed.
  // measuredWheelRps is the actual wheel speed derived from encoder pulses.
  // The output is converted into PWM for the motor driver.
  const float targetMagnitude = absoluteFloat(wheel.targetWheelRps);

  if (targetMagnitude < 0.01f) {
    resetWheelPid(wheel);
    setMotor(enablePin, pinA, pinB, 0, true, inverted);
    return;
  }

  const bool forward = wheel.targetWheelRps >= 0.0f;
  const float error = targetMagnitude - wheel.measuredWheelRps;

  wheel.integral += error * dtSeconds;
  wheel.integral = clampFloat(wheel.integral, -PID_INTEGRAL_LIMIT, PID_INTEGRAL_LIMIT);

  const float derivative = (error - wheel.previousError) / dtSeconds;
  float correction = PID_KP * error + PID_KI * wheel.integral + PID_KD * derivative;
  correction = clampFloat(correction, -PID_CORRECTION_LIMIT, PID_CORRECTION_LIMIT);

  float basePwm = MOTOR_START_PWM + ((255.0f - MOTOR_START_PWM) * (targetMagnitude / MAX_TARGET_WHEEL_RPS));
  basePwm = clampFloat(basePwm, MOTOR_START_PWM, 255.0f);

  const int pwmValue = static_cast<int>(clampFloat(basePwm + correction, 0.0f, 255.0f));

  wheel.directionForward = forward;
  wheel.pwmOutput = static_cast<uint8_t>(pwmValue);
  wheel.previousError = error;

  setMotor(enablePin, pinA, pinB, wheel.pwmOutput, forward, inverted);
}

void setDriveTargets(float leftWheelRps, float rightWheelRps) {
  leftWheel.targetWheelRps = clampFloat(leftWheelRps, -MAX_TARGET_WHEEL_RPS, MAX_TARGET_WHEEL_RPS);
  rightWheel.targetWheelRps = clampFloat(rightWheelRps, -MAX_TARGET_WHEEL_RPS, MAX_TARGET_WHEEL_RPS);

  if (absoluteFloat(leftWheel.targetWheelRps) < 0.01f && absoluteFloat(rightWheel.targetWheelRps) < 0.01f) {
    resetWheelPid(leftWheel);
    resetWheelPid(rightWheel);
    stopMotors();
  }
}

void stopDrive() {
  lastMotionDirection = 0.0f;
  setDriveTargets(0.0f, 0.0f);
}

void resetWheelPid(WheelState& wheel) {
  wheel.integral = 0.0f;
  wheel.previousError = 0.0f;
  wheel.pwmOutput = 0;
}

EncoderSnapshot snapshotEncoder(EncoderState& encoder, bool clearReportFlag) {
  EncoderSnapshot snapshot;

  noInterrupts();
  snapshot.lastPulseUs = encoder.lastPulseUs;
  snapshot.periodsSumUs = encoder.periodsSumUs;
  snapshot.periodsCount = encoder.periodsCount;
  snapshot.pulseSeenSinceReport = encoder.pulseSeenSinceReport;

  if (clearReportFlag) {
    encoder.pulseSeenSinceReport = false;
  }
  interrupts();

  return snapshot;
}

void setEncoderStream(bool enabled) {
  encoderStreamEnabled = enabled;
  lastEncoderReportAt = 0;
  printOk(enabled ? "ENC_STREAM_ON" : "ENC_STREAM_OFF");

  if (enabled) {
    printEncoderTelemetry();
  }
}

void reportEncoderTelemetryIfNeeded() {
  if (!encoderStreamEnabled) {
    return;
  }

  const unsigned long now = millis();
  if (now - lastEncoderReportAt < ENCODER_REPORT_INTERVAL_MS) {
    return;
  }

  lastEncoderReportAt = now;
  printEncoderTelemetry();
}

void printEncoderTelemetry() {
  // Debug output for the landscape telemetry window in the Android app.
  // Sent once per second so the screen stays readable while PID runs quickly.
  const unsigned long nowUs = micros();
  updateWheelMeasurement(leftWheel, nowUs);
  updateWheelMeasurement(rightWheel, nowUs);

  const EncoderSnapshot leftSnapshot = snapshotEncoder(leftWheel.encoder, true);
  const EncoderSnapshot rightSnapshot = snapshotEncoder(rightWheel.encoder, true);

  Serial.print("ENC LEFT dt=");
  Serial.print(leftWheel.measuredPeriodMs, 1);
  Serial.print("ms f=");
  Serial.print(leftWheel.measuredPulseHz, 1);
  Serial.print("Hz rps=");
  Serial.print(leftWheel.measuredWheelRps, 2);
  Serial.print(" seen=");
  Serial.print(leftSnapshot.pulseSeenSinceReport ? 1 : 0);
  Serial.print(" RIGHT dt=");
  Serial.print(rightWheel.measuredPeriodMs, 1);
  Serial.print("ms f=");
  Serial.print(rightWheel.measuredPulseHz, 1);
  Serial.print("Hz rps=");
  Serial.print(rightWheel.measuredWheelRps, 2);
  Serial.print(" seen=");
  Serial.println(rightSnapshot.pulseSeenSinceReport ? 1 : 0);
}

void stopMotors() {
  analogWrite(ENA_PIN, 0);
  analogWrite(ENB_PIN, 0);

  digitalWrite(IN1_PIN, LOW);
  digitalWrite(IN2_PIN, LOW);
  digitalWrite(IN3_PIN, LOW);
  digitalWrite(IN4_PIN, LOW);
}

void setMotor(uint8_t enablePin, uint8_t pinA, uint8_t pinB, uint8_t speed, bool forward, bool inverted) {
  const bool actualForward = inverted ? !forward : forward;

  if (speed == 0) {
    analogWrite(enablePin, 0);
    digitalWrite(pinA, LOW);
    digitalWrite(pinB, LOW);
    return;
  }

  digitalWrite(pinA, actualForward ? HIGH : LOW);
  digitalWrite(pinB, actualForward ? LOW : HIGH);
  analogWrite(enablePin, speed);
}

void setLights(bool enabled) {
  lightsOn = enabled;
  digitalWrite(HEADLIGHT_LEFT_PIN, enabled ? HIGH : LOW);
  digitalWrite(HEADLIGHT_RIGHT_PIN, enabled ? HIGH : LOW);
}

void setHorn(bool enabled) {
  hornOn = enabled;

  if (enabled) {
    tone(BUZZER_PIN, BUZZER_TONE_HZ);
  } else {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
  }
}

void rememberCommand(const char* command) {
  strncpy(lastCommand, command, sizeof(lastCommand) - 1);
  lastCommand[sizeof(lastCommand) - 1] = '\0';
}

void printOk(const char* command) {
  Serial.print("OK ");
  Serial.println(command);
}

void printStatus() {
  const unsigned long nowUs = micros();
  updateWheelMeasurement(leftWheel, nowUs);
  updateWheelMeasurement(rightWheel, nowUs);

  Serial.print("STATUS CMD=");
  Serial.print(lastCommand);
  Serial.print(" LIGHTS=");
  Serial.print(lightsOn ? 1 : 0);
  Serial.print(" HORN=");
  Serial.print(hornOn ? 1 : 0);
  Serial.print(" LEFT_RPS=");
  Serial.print(leftWheel.measuredWheelRps, 2);
  Serial.print(" RIGHT_RPS=");
  Serial.print(rightWheel.measuredWheelRps, 2);
  Serial.print(" LEFT_PWM=");
  Serial.print(leftWheel.pwmOutput);
  Serial.print(" RIGHT_PWM=");
  Serial.print(rightWheel.pwmOutput);
  Serial.print(" DIST_CM=");
  Serial.println(measureDistanceCm());
}

long measureDistanceCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  const unsigned long duration = pulseIn(ECHO_PIN, HIGH, 25000UL);
  if (duration == 0) {
    return -1;
  }

  return static_cast<long>(duration / 58UL);
}

float normalizeDriveInput(float value) {
  const float clamped = clampFloat(value, -1.0f, 1.0f);
  const float magnitude = absoluteFloat(clamped);

  if (magnitude <= DRIVE_INPUT_DEADZONE) {
    return 0.0f;
  }

  const float scaled = (magnitude - DRIVE_INPUT_DEADZONE) / (1.0f - DRIVE_INPUT_DEADZONE);
  return clamped < 0.0f ? -scaled : scaled;
}

float clampFloat(float value, float minValue, float maxValue) {
  if (value < minValue) {
    return minValue;
  }

  if (value > maxValue) {
    return maxValue;
  }

  return value;
}

float absoluteFloat(float value) {
  return value >= 0.0f ? value : -value;
}

float maxFloat(float a, float b) {
  return a > b ? a : b;
}
