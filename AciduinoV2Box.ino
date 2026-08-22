/*!
 *  @file       AciduinoV2.ino
 *  Project     Aciduino V2
 *  @brief      Roland 303 and 808 step sequencer clone
 *  @version    2.0.0
 *  @author     Romulo Silva
 *  @date       11/01/22
 *  @license    MIT - (c) 2022 - Romulo Silva - contact@midilab.co
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE. 
 */
//
// BPM Clock support
//
#include "src/uClock/src/uClock.h"

//
// Controlling interfaces support
//
#include "src/uCtrl/uCtrl.h"

//
// Acid step sequencer
//
#include "src/sequencer/acid_sequencer.h"

//
// AcidBox audio engine config (SYNTH1/SYNTH2/DRUM channels, sampler, fx)
//
#include "config.h"

//
// Select your platform port
//
//#include "src/ports/avr/mega.h"
//#include "src/ports/teensy/protoboard.h"
//#include "src/ports/esp32/wroom.h"
//#include "src/ports/esp32/wroom-ext1.h"
#include "src/ports/esp32/esp32s3.h"
//#include "src/ports/teensy/uone.h"
//#include "src/ports/avr/midilab_mega.h"

// globals
bool _playing = false;
bool _jukebox_mute = false;   // hard-mute (reserved): when true no engine sounds
uint8_t _selected_track = 0;
// JUKEBOX only auto-plays at boot (JUKEBOX_PLAY_ON_START). Once the user
// touches transport (encoder push / SHIFT+encoder push), manual mode takes
// over and JUKEBOX stops re-arming by itself; it is re-armed only via the
// dedicated SHIFT+encoder-short-press combo (jukeboxToggle).
bool _jukebox_armed = true;   // boot default: allow the auto-tune to play

// Track switch via SHIFT + encoder rotation (see bmcEncoderPrevTrack/NextTrack).
// _rec_wheeled/_rec_press_ms are legacy BM-C timestamps kept for bmc hookers.
unsigned long _rec_press_ms = 0;
bool _rec_wheeled = false;

void setup() {
  // bring up the debug/USB-MIDI serial bridge first so early boot prints appear
  Serial.begin(115200);
  delay(100);
  Serial.printf("\r\n[ACIDUINOV2BOX] boot %s, PSRAM=%s (%u byte)\r\n",
                VERSION,
                psramFound() ? "yes" : "NO",
                (unsigned)ESP.getPsramSize());

  // port-specific pin remap (e.g. ESP32-S3 redirects Serial2 to MIDI IN/OUT pins)
#if defined(ESP32S3_PRE_SETUP)
  ESP32S3_PRE_SETUP();
#endif
  // init the AcidBox audio engine (drums/synth/i2s/task)
  acidboxInit();
  Serial.println("[ACIDUINOV2BOX] acidboxInit done");
  // Acid Banger auto-composed acid tune: needs the engine ready to route into
#ifdef JUKEBOX
  acidJukeboxInit();
#endif
  // setup uctrl hardware and control interfaces
  uCtrlSetup();
  Serial.println("[ACIDUINOV2BOX] uCtrl up");
  // setup clock system
  uClockSetup();
  // run the master clock from boot: it drives JUKEBOX when the sequencer is
  // idle and the Aciduino sequencer when playing - one clock, exact tempo match
  uClock.start();
  // init the sequencer
  initSequencer();
  Serial.println("[ACIDUINOV2BOX] ready");
}

void loop() {
  // let uCtrl do his job
  uCtrl.run();
  // SHIFT solo: cycle pot scheme
  handlePotSchemePress();
  // encoder push: short = play/stop or REC (seqr EDIT), long = BROWSE/EDIT
  handleEncoderPress();
  // drive the Acid Banger sequencer (auto-playing acid tune)
#ifdef JUKEBOX
  acidJukeboxRun();
#endif
#ifdef TEST_POTS
  potDiag();
#endif
}

#ifdef TEST_POTS
// diagnostic: dump raw ADC for R1/R2/R3 once per second, so we can see
// whether the pots are readable at all (BLE may block ADC2 on these pins)
static unsigned long _pot_diag_ms = 0;
void potDiag() {
  if (millis() - _pot_diag_ms < 1000) return;
  _pot_diag_ms = millis();
  uint32_t r[POT_NUM];
  for (int i = 0; i < POT_NUM; i++) r[i] = analogRead(POT_PINS[i]);
  Serial.printf("[POTS] r1=%u r2=%u r3=%u\r\n", r[0], r[1], r[2]);
}
#endif
