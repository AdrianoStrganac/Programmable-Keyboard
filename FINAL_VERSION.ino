/*
 * Programmable Macro Pad with Arduino Pro Micro - TAB + MEDIA FIXED
 */

#include <Keyboard.h>
#include <EEPROM.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <RotaryEncoder.h>

// Display configuration
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C

// Pin definitions
#define BUTTON_PINS_START 5
#define NUM_BUTTONS 6
#define ENCODER_PIN_A 14
#define ENCODER_PIN_B 15
#define ENCODER_BUTTON_PIN 16

// Configuration constants
#define NUM_LAYERS 4
#define BUTTONS_ON_SCREEN 3
#define MAX_SERIAL_INPUT 64
#define DEBOUNCE_DELAY 50
#define LONG_PRESS_TIME 2000
#define KEY_BACKTICK 192


// Modes
enum OperationMode {
  KEYBOARD = 0,
  PROGRAMMING = 1
};

// Modifier key flags
#define MOD_CTRL   0x01
#define MOD_SHIFT  0x02
#define MOD_ALT    0x04
#define MOD_WIN    0x08  // Changed from MOD_FN to MOD_WIN (Windows key)

// Shortcut structure for EEPROM storage
struct KeyAssignment {
  uint8_t key1;
  uint8_t modifier1;
  uint16_t delay1;
  uint8_t key2;
  uint8_t modifier2;
  uint16_t delay2;
  uint8_t key3;
  uint8_t modifier3;
  uint16_t delay3;
  uint8_t key4;
  uint8_t modifier4;
  uint16_t delay4;
  uint16_t release_delay;
  bool isMedia;
};

// Global variables
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
RotaryEncoder encoder(ENCODER_PIN_A, ENCODER_PIN_B, RotaryEncoder::LatchMode::TWO03);

KeyAssignment buttonAssignments[NUM_LAYERS][NUM_BUTTONS];
uint8_t currentLayer = 0;
uint8_t selectedButton = 0;
uint8_t viewOffset = 0;
OperationMode mode = KEYBOARD;

bool buttonStates[NUM_BUTTONS] = {false};
bool lastButtonStates[NUM_BUTTONS] = {false};
unsigned long buttonPressTime[NUM_BUTTONS] = {0};
unsigned long lastDebounceTime[NUM_BUTTONS] = {0};

bool encoderButtonState = false;
bool lastEncoderButtonState = false;
unsigned long encoderButtonPressTime = 0;
unsigned long lastEncoderDebounceTime = 0;

char serialBuffer[MAX_SERIAL_INPUT];
uint8_t serialIndex = 0;

bool displayNeedsUpdate = true;
unsigned long lastEncoderTime = 0;

// Encoder sensitivity control
int lastEncoderPosition = 0;
unsigned long lastEncoderChange = 0;
#define ENCODER_DEBOUNCE_MS 50

void setup() {
  Serial.begin(9600);
  delay(500); // Give serial time to start
  
  // Initialize display with more robust timing
  Wire.begin();
  delay(200); // Give I2C time to initialize
  
  if(!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  
  delay(300); // Give display more time to fully initialize
  Serial.println(F("Display initialized"));
  
  // Initialize pins
  for(int i = 0; i < NUM_BUTTONS; i++) {
    pinMode(BUTTON_PINS_START + i, INPUT_PULLUP);
  }
  pinMode(ENCODER_BUTTON_PIN, INPUT_PULLUP);
  
  // Initialize keyboard
  Keyboard.begin();
  
  // Load shortcuts from EEPROM or initialize defaults
  loadFromEEPROM();
  
  // Show startup screen
  showStartupScreen();
  delay(2000);
  
  // FORCE main screen with multiple attempts
  for(int i = 0; i < 3; i++) {
    display.clearDisplay();
    showMainScreen();
    delay(100);
  }
  
  Serial.println(F("Setup complete - main screen should be visible"));
  displayNeedsUpdate = false;
}



void loop() {
  // Handle encoder
  handleEncoder();
  
  // Handle buttons
  handleButtons();
  
  // Handle encoder button
  handleEncoderButton();
  
  // Handle serial commands
  handleSerial();
  
  // Update display if needed
  if(displayNeedsUpdate) {
    if(mode == KEYBOARD) {
      showMainScreen();
    } else {
      showProgrammingScreen();
    }
    displayNeedsUpdate = false;
  }
}

void handleEncoder() {
  encoder.tick();
  
  int newPos = encoder.getPosition();
  
  // Add debouncing and sensitivity control
  if(newPos != lastEncoderPosition && (millis() - lastEncoderChange) > ENCODER_DEBOUNCE_MS) {
    if(mode == KEYBOARD) {
      // Navigate through buttons
      if(newPos > lastEncoderPosition) {
        selectedButton = (selectedButton + 1) % NUM_BUTTONS;
      } else {
        selectedButton = (selectedButton - 1 + NUM_BUTTONS) % NUM_BUTTONS;
      }
      
      // Update view offset for 4-button display
      updateViewOffset();
    }
    
    lastEncoderPosition = newPos;
    lastEncoderChange = millis();
    displayNeedsUpdate = true;
  }
}

void updateViewOffset() {
  // Show 3 buttons at a time with proper scrolling
  if(selectedButton < 3) {
    viewOffset = 0; // Show buttons 1,2,3
  } else {
    viewOffset = 3; // Show buttons 4,5,6
  }
}


void handleEncoderButton() {
  bool currentState = !digitalRead(ENCODER_BUTTON_PIN);
  
  if(currentState != lastEncoderButtonState) {
    lastEncoderDebounceTime = millis();
  }
  
  if((millis() - lastEncoderDebounceTime) > DEBOUNCE_DELAY) {
    if(currentState != encoderButtonState) {
      encoderButtonState = currentState;
      
      if(encoderButtonState) {
        encoderButtonPressTime = millis();
      } else {
        unsigned long pressDuration = millis() - encoderButtonPressTime;
        
        if(pressDuration >= LONG_PRESS_TIME) {
          // Long press: toggle mode (works in both modes)
          mode = (mode == KEYBOARD) ? PROGRAMMING : KEYBOARD;
          displayNeedsUpdate = true;
          Serial.print(F("Mode changed to: "));
          Serial.println((mode == KEYBOARD) ? "KEYBOARD" : "PROGRAMMING");
        } else {
          // Short press: change layer (NOW WORKS IN BOTH MODES)
          currentLayer = (currentLayer + 1) % NUM_LAYERS;
          displayNeedsUpdate = true;
          Serial.print(F("Layer changed to: "));
          Serial.println(currentLayer + 1);
        }
      }
    }
  }
  
  lastEncoderButtonState = currentState;
}


void handleButtons() {
  for(int i = 0; i < NUM_BUTTONS; i++) {
    bool currentState = !digitalRead(BUTTON_PINS_START + i);
    
    if(currentState != lastButtonStates[i]) {
      lastDebounceTime[i] = millis();
    }
    
    if((millis() - lastDebounceTime[i]) > DEBOUNCE_DELAY) {
      if(currentState != buttonStates[i]) {
        buttonStates[i] = currentState;
        
        if(buttonStates[i]) {
          buttonPressTime[i] = millis();
          
          if(mode == KEYBOARD) {
            executeShortcut(i);
          }
        }
      }
    }
    lastButtonStates[i] = currentState;
  }
}

void executeShortcut(uint8_t buttonIndex) {
    KeyAssignment ka = buttonAssignments[currentLayer][buttonIndex];
    // Execute key sequence
    if(ka.key1 != 0) {
        pressKeyWithModifier(ka.key1, ka.modifier1, ka.isMedia);
        delay(ka.delay1);
        if(ka.key2 != 0) {
            pressKeyWithModifier(ka.key2, ka.modifier2, ka.isMedia);
            delay(ka.delay2);
            if(ka.key3 != 0) {
                pressKeyWithModifier(ka.key3, ka.modifier3, ka.isMedia);
                delay(ka.delay3);
                if(ka.key4 != 0) {
                    pressKeyWithModifier(ka.key4, ka.modifier4, ka.isMedia);
                    delay(ka.delay4);
                }
            }
        }
    }
    // Release all keys
    Keyboard.releaseAll();
    delay(ka.release_delay);
}


void pressKeyWithModifier(uint8_t key, uint8_t modifier, bool isMedia) {
  // Apply modifiers for regular keys
  if(modifier & MOD_CTRL) Keyboard.press(KEY_LEFT_CTRL);
  if(modifier & MOD_SHIFT) Keyboard.press(KEY_LEFT_SHIFT);
  if(modifier & MOD_ALT) Keyboard.press(KEY_LEFT_ALT);
  if(modifier & MOD_WIN) Keyboard.press(KEY_LEFT_GUI); // Windows key
  
  // Press the main key
  Keyboard.press(key);
}

void handleSerial() {
  while(Serial.available()) {
    char c = Serial.read();
    
    if(c == '\n' || serialIndex >= MAX_SERIAL_INPUT - 1) {
      serialBuffer[serialIndex] = '\0';
      processSerialCommand(serialBuffer);
      serialIndex = 0;
    } else {
      serialBuffer[serialIndex++] = c;
    }
  }
}

void processSerialCommand(char* command) {
  // Parse command format: #btn1-Ctrl+Shift+Esc-#btn1
  if(command[0] != '#') return;
  
  // Extract button number
  int buttonNum = command[4] - '1'; // btn1 -> 0, btn2 -> 1, etc.
  if(buttonNum < 0 || buttonNum >= NUM_BUTTONS) return;
  
  // Find the shortcut part
  char* shortcutStart = strchr(command, '-') + 1;
  char* shortcutEnd = strrchr(command, '-');
  if(!shortcutStart || !shortcutEnd || shortcutStart == shortcutEnd) return;
  
  *shortcutEnd = '\0'; // Null terminate the shortcut string
  
  // Parse the shortcut
  parseAndStoreShortcut(buttonNum, currentLayer, shortcutStart);
  
  // **NOVA FUNKCIONALNOST: Prikaži potvrdnu poruku**
  showSuccessMessage(buttonNum, currentLayer, shortcutStart);
  
  // Serial poruka ostaje za debug
  Serial.print(F("Programmed button "));
  Serial.print(buttonNum + 1);
  Serial.print(F(" with: "));
  Serial.println(shortcutStart);
}


void parseAndStoreShortcut(uint8_t buttonIndex, uint8_t layer, char* shortcut) {
  KeyAssignment* ka = &buttonAssignments[layer][buttonIndex];
  
  // Initialize structure
  memset(ka, 0, sizeof(KeyAssignment));
  ka->delay1 = 30;
  ka->delay2 = 30;
  ka->delay3 = 30;
  ka->delay4 = 80;
  ka->release_delay = 20;
  
  // Parse modifiers first
  uint8_t modifier = 0;
  if(strstr(shortcut, "Ctrl")) modifier |= MOD_CTRL;
  if(strstr(shortcut, "Shift")) modifier |= MOD_SHIFT;
  if(strstr(shortcut, "Alt")) modifier |= MOD_ALT;
  if(strstr(shortcut, "Win")) modifier |= MOD_WIN;  // Windows key instead of Fn
  
  // Find the main key - look for the last part after the last '+'
  char* keyPart = shortcut;
  char* plusPos = strrchr(shortcut, '+'); // Find last '+'
  if(plusPos != NULL) {
    keyPart = plusPos + 1; // Key is after the last '+'
  }
  
  // Trim whitespace
  while(*keyPart == ' ') keyPart++;
  
  uint8_t key = 0;
  
  // DEBUG: Print what we're trying to parse
  Serial.print(F("Parsing key part: '"));
  Serial.print(keyPart);
  Serial.println(F("'"));
  
  // Parse the key - IMPROVED TAB DETECTION
  if(strcmp(keyPart, "Esc") == 0) key = KEY_ESC;
  else if(strcmp(keyPart, "Tab") == 0 || strcmp(keyPart, "tab") == 0 || strcmp(keyPart, "TAB") == 0) {
    key = KEY_TAB;  // FIXED: Added multiple case variations
    Serial.println(F("Found TAB key!"));
  }
  else if(strcmp(keyPart, "Space") == 0) key = ' ';
  else if(strcmp(keyPart, "Enter") == 0) key = KEY_RETURN;
  else if(strcmp(keyPart, "Delete") == 0) key = KEY_DELETE;
  else if(strcmp(keyPart, "Backspace") == 0) key = KEY_BACKSPACE;
  else if(strcmp(keyPart, "Backtick") == 0) key = KEY_BACKTICK;
  // Single letters
  else if(strlen(keyPart) == 1) {
    char c = keyPart[0];
    if(c >= 'A' && c <= 'Z') {
      key = c - 'A' + 'a'; // Convert to lowercase
    } else if(c >= 'a' && c <= 'z') {
      key = c;
    } else if(c >= '0' && c <= '9') {
      key = c;
    }
  }
  // Function keys
  else if(strcmp(keyPart, "F1") == 0) key = KEY_F1;
  else if(strcmp(keyPart, "F2") == 0) key = KEY_F2;
  else if(strcmp(keyPart, "F3") == 0) key = KEY_F3;
  else if(strcmp(keyPart, "F4") == 0) key = KEY_F4;
  else if(strcmp(keyPart, "F5") == 0) key = KEY_F5;
  else if(strcmp(keyPart, "F6") == 0) key = KEY_F6;
  else if(strcmp(keyPart, "F7") == 0) key = KEY_F7;
  else if(strcmp(keyPart, "F8") == 0) key = KEY_F8;
  else if(strcmp(keyPart, "F9") == 0) key = KEY_F9;
  else if(strcmp(keyPart, "F10") == 0) key = KEY_F10;
  else if(strcmp(keyPart, "F11") == 0) key = KEY_F11;
  else if(strcmp(keyPart, "F12") == 0) key = KEY_F12;
  
  ka->key1 = key;
  ka->modifier1 = modifier;
  
  // Debug output
  Serial.print(F("Parsed key: "));
  Serial.print(key);
  Serial.print(F(" modifier: "));
  Serial.print(modifier);
  Serial.print(F(" for button: "));
  Serial.println(buttonIndex + 1);
  
  // Save to EEPROM
  saveToEEPROM();
}

void loadFromEEPROM() {
  // Check if EEPROM has valid data
  if(EEPROM.read(0) != 0xAA || EEPROM.read(1) != 0x55) {
    // Initialize with default shortcuts
    initializeDefaultShortcuts();
    saveToEEPROM();
    return;
  }
  
  // Load data from EEPROM
  int address = 2; // Skip magic bytes
  for(int layer = 0; layer < NUM_LAYERS; layer++) {
    for(int btn = 0; btn < NUM_BUTTONS; btn++) {
      EEPROM.get(address, buttonAssignments[layer][btn]);
      address += sizeof(KeyAssignment);
    }
  }
}

void saveToEEPROM() {
  // Write magic bytes
  EEPROM.write(0, 0xAA);
  EEPROM.write(1, 0x55);
  
  // Write data
  int address = 2;
  for(int layer = 0; layer < NUM_LAYERS; layer++) {
    for(int btn = 0; btn < NUM_BUTTONS; btn++) {
      EEPROM.put(address, buttonAssignments[layer][btn]);
      address += sizeof(KeyAssignment);
    }
  }
}

void initializeDefaultShortcuts() {
  // Initialize with some default shortcuts
  for(int layer = 0; layer < NUM_LAYERS; layer++) {
    for(int btn = 0; btn < NUM_BUTTONS; btn++) {
      KeyAssignment* ka = &buttonAssignments[layer][btn];
      memset(ka, 0, sizeof(KeyAssignment));
      
      // Set some defaults
      ka->key1 = KEY_F1 + (btn % 12); // F1-F12 keys
      ka->modifier1 = (layer == 1) ? MOD_CTRL : 0;
      ka->delay1 = 30;
      ka->release_delay = 20;
    }
  }
}

String keycodeToLabel(uint8_t key, bool isMedia) {
  switch(key) {
    case KEY_ESC: return F("Esc");
    case KEY_TAB: return F("Tab");
    case KEY_RETURN: return F("Enter");
    case KEY_DELETE: return F("Del");
    case KEY_BACKSPACE: return F("Bksp");
    case ' ': return F("Space");
    case KEY_F1: return F("F1");
    case KEY_F2: return F("F2");
    case KEY_F3: return F("F3");
    case KEY_F4: return F("F4");
    case KEY_F5: return F("F5");
    case KEY_F6: return F("F6");
    case KEY_F7: return F("F7");
    case KEY_F8: return F("F8");
    case KEY_F9: return F("F9");
    case KEY_F10: return F("F10");
    case KEY_F11: return F("F11");
    case KEY_F12: return F("F12");
    case KEY_BACKTICK: return F("`");
    default: 
      if(key >= 'a' && key <= 'z') {
        return String((char)(key - 'a' + 'A'));  // Convert to uppercase for display
      }
      if(key >= '0' && key <= '9') {
        return String((char)key);
      }
      return F("?");
  }
}

void showMainScreen() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0,0);
  display.print(F("Macropad-V4.0-Layer:"));
  display.println(currentLayer +1);
  
  // Show only 3 buttons at a time
  for(uint8_t visIdx = 0; visIdx < BUTTONS_ON_SCREEN; visIdx++) {
    uint8_t btnIdx = viewOffset + visIdx;
    if(btnIdx >= NUM_BUTTONS) break;
    
    uint8_t yPos = 12 + visIdx * 12; // More space between lines for 3 buttons
    
    if(btnIdx == selectedButton) {
      display.fillRect(0, yPos - 1, SCREEN_WIDTH, 13, WHITE);
      display.setTextColor(BLACK);
    } else {
      display.setTextColor(WHITE);
    }
    
    display.setCursor(2, yPos);
    display.print(F("B"));
    display.print(btnIdx + 1);
    display.print(F(": "));
    
    KeyAssignment ka = buttonAssignments[currentLayer][btnIdx];
    if(ka.modifier1 & MOD_WIN) display.print(F("Win+"));
    if(ka.modifier1 & MOD_CTRL) display.print(F("Ctrl+"));
    if(ka.modifier1 & MOD_ALT) display.print(F("Alt+"));
    if(ka.modifier1 & MOD_SHIFT) display.print(F("Shift+"));
    display.print(keycodeToLabel(ka.key1, ka.isMedia));
  }
  
  display.setTextColor(WHITE);
  // IMPROVED: Smart scroll indicators based on selected button
  if(selectedButton == 0) {
    // Button 1: Only show down arrow
    display.setCursor(120, 35);
    display.print(F("v"));
  }
  else if(selectedButton == 5) {
    // Button 6: Only show up arrow
    display.setCursor(120, 25);
    display.print(F("^"));
  }
  else {
    // Buttons 2-5: Show both arrows
    display.setCursor(120, 20);
    display.print(F("^"));
    display.setCursor(120, 40);
    display.print(F("v"));
  }
  
  // Show instructions
  display.setCursor(0, 48);
  if(mode == KEYBOARD) {
    display.print(F("EncBtn=>Switch layer"));
    display.setCursor(0, 57);
    display.print(F("Hold EncBtn=>Program"));
  } else {
    display.print(F("Hold EncBtn=>Exit"));
  }
  
  display.display();
}


void showProgrammingScreen() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println(F("PROGRAMMING MODE"));
  
  display.print(F("Current Layer: "));
  display.println(currentLayer + 1);
  
  display.println();
  display.println(F("EncBtn=>Switch layer"));
  display.println(F("Hold encBtn=>Exit"));
  display.println();
  display.println(F("Example:"));
  display.println(F("#btn1-Alt+Tab-#btn1"));

  display.display();
}

void showSuccessMessage(uint8_t buttonIndex, uint8_t layer, char* shortcut) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(WHITE);
  
  // Centriraj naslov
  display.setCursor(0, 5);
  display.println(F("SUCCESS!"));
  
  display.setCursor(0, 20);
  display.print(F("Shortcut: "));
  display.setCursor(0, 30);
  display.print(shortcut);
  
  display.setCursor(0, 40);
  display.print(F("for Button"));
  display.print(buttonIndex + 1);
  display.print(F(" on Layer"));
  display.print(layer + 1);
  
  display.setCursor(0, 50);
  display.println(F("has been saved!"));
  display.println(F("========="));
  
  display.display();
  
  // Prikaz na 1.5 sekundu
  delay(2000);
  
  // Vrati se na programsko sučelje
  displayNeedsUpdate = true;
}

void showStartupScreen() {
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(10, 20);
  display.println(F("MACRO"));
  display.setCursor(15, 40);
  display.println(F("PAD"));
  display.setTextSize(1);
  display.setCursor(90, 55);
  display.println(F("v2.0"));
  display.display();
}
