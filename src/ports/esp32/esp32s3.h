#include "../../uCtrl/uCtrl.h"

// ESP32-S3 custom hardware configuration for aciduino V2
//
// Hardware mapping:
//   Directional buttons:
//     SW-L = IO42, SW-R = IO39, SW-U = IO40, SW-D = IO41
//   Rotary encoder (with push button):
//     BM-A = IO17, BM-B = IO16, BM-C (push) = IO18
//   Function buttons:
//     SHIFT = IO0, NAV-1 = IO2, NAV-2 = IO1
//   OLED SH1106 I2C:
//     SCL = IO11, SDA = IO21
//   Hardware MIDI:
//     MIDI-IN = IO4 (Serial2 RX), MIDI-OUT = IO15 (Serial2 TX)
//
// Note: DAC pins (LRCK/DIN/BCK) are not used by aciduino (MIDI sequencer only).

//============================================
// Aciduino Features Setup
//============================================

// Builtin LED for BPM indicator. ESP32-S3 devkits usually have an LED on GPIO48
// (change to match your board, or comment out to disable).
#define USE_BPM_LED       48

// Use rotary encoder for value changes (BM-A/BM-B)
#define USE_CHANGER_ENCODER
//#define USE_CHANGER_POT
//#define USE_TRANSPORT_BUTTON

// --------------------------------------------
// 3 analog pots (R-1/R-2/R-3) as learnable MIDI
// CC knobs in the MIDI page. USE_POT_MICRO also
// enables LEARN_ENABLED.
// Pins on ADC1 (IO8/9/10) so they stay stable
// while BLE-MIDI (USE_BT_MIDI_ESP32) is active
// (ADC2 on IO12/13/14 conflicts with BLE).
// --------------------------------------------
#define USE_POT_MICRO
#define POT_MICRO_1_PIN    8
#define POT_MICRO_2_PIN    9
#define POT_MICRO_3_PIN   10

//#define FLIP_DISPLAY          // uncomment if your OLED appears upside down
//#define INVERT_POT_READ

// enable BLE-MIDI? requires USE_MIDI2. Bluetooth can affect MIDI timing.
#define USE_BT_MIDI_ESP32

// Run USB-Serial (Serial) at 115200 baud for hairless-midi / ttymidi bridges.
// Requires USE_MIDI1.
#define USE_SERIAL_MIDI_115200

#define USE_MIDI1 // USB MIDI via serial-to-midi bridge (hairless/ttymidi)
#define USE_MIDI2 // BLE MIDI
#define USE_MIDI3 // Hardware MIDI IN/OUT via 5-pin DIN (on Serial2)

//============================================
// PINOUT Setup
//============================================

// Rotary encoder (BM-A/BM-B). If rotation direction feels reversed, swap DEC/INC.
#define NAV_ENCODER_DEC_PIN       17  // BM-A
#define NAV_ENCODER_INC_PIN       16  // BM-B

// SHIFT modifier button
#define NAV_SHIFT_PIN             0   // SHIFT (note: GPIO0 is a strapping pin)

// Page navigation buttons
#define NAV_FUNCTION1_PIN         2   // NAV-1 -> PAGE_BUTTON_1
#define NAV_FUNCTION2_PIN         1   // NAV-2 -> PAGE_BUTTON_2

// Generic buttons. BM-C (encoder push) is GENERIC_BUTTON_1 (decrementer):
// short tap keeps the page's normal behaviour (play/pause, mute cell...),
// long press = REC (seqr) / play-stop (other pages), and holding it while
// rotating the encoder switches track (seqr/gene/midi only).
// GENERIC_BUTTON_2 has no physical button on this hardware - assigned to an
// unused pin (IO38). Wire a button there if you want another generic key.
#define NAV_GENERAL1_PIN          18  // BM-C (encoder push)
#define NAV_GENERAL2_PIN          38  // unused - wire a button for another generic key

// 4-way directional buttons
#define NAV_RIGHT_PIN             39  // SW-R -> NEXT_BUTTON
#define NAV_UP_PIN                40  // SW-U -> UP_BUTTON
#define NAV_DOWN_PIN              41  // SW-D -> DOWN_BUTTON
#define NAV_LEFT_PIN              42  // SW-L -> PREVIOUS_BUTTON

//#define TRANSPORT_BUTTON_1_PIN    ??

//============================================
// MIDI Hardware Serial pin setup (Serial2)
//============================================
// On ESP32-S3, Serial2 default pins (GPIO17/18) clash with the encoder, so
// we MUST redirect Serial2 to the MIDI-IN/MIDI-OUT pins before MIDI begins.
#define MIDI3_RX_PIN              4   // MIDI-IN  (Serial2 RX)
#define MIDI3_TX_PIN              15  // MIDI-OUT (Serial2 TX)

// Call this macro inside setup() BEFORE uCtrlSetup() to remap Serial2 pins.
#define ESP32S3_PRE_SETUP()  do { Serial2.setPins(MIDI3_RX_PIN, MIDI3_TX_PIN); } while (0)

//============================================
// Managed Devices Setup
//============================================

// Display: SH1106 OLED on custom I2C pins (SCL=IO11, SDA=IO21).
// On ESP32, the HW_I2C constructor with clock/data args triggers Wire.begin(data, clock).
U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, /*clock=*/11, /*data=*/21);

// Midi device
#if defined(USE_MIDI1) // USB via serial-to-midi bridge over native USB CDC
// `Serial` is either a `USBCDC` (USB CDC On Boot: Enabled) or a `HardwareSerial`
// (default), depending on the board config - use decltype() to track whichever one it is.
MIDI_CREATE_INSTANCE(decltype(Serial), Serial, MIDI1);
#endif

#if defined(USE_MIDI2) // Bluetooth
#if defined(USE_BT_MIDI_ESP32) && defined(CONFIG_BT_ENABLED)
BLEMIDI_CREATE_INSTANCE("Aciduino", MIDI2);
#endif
#endif

#if defined(USE_MIDI3) // Hardware midi via Serial2 (pins remapped via ESP32S3_PRE_SETUP)
MIDI_CREATE_INSTANCE(HardwareSerial, Serial2, MIDI3);
#endif

// SPI devices
//#define PUSH_SPI          SPI
//#define LED_SPI           SPI
