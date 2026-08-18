//
// AcidBox audio engine, integrated into AciduinoV2Box.
// Based on AcidBox.ino (ESP32 acid combo: 303 + 303 + 808 like synths, I2S out).
//
// The sequencer (AciduinoV2) drives these engine objects directly via
// acidboxDispatch() instead of MIDI hardware. All audio generation/mixing
// runs on Core0; Core1 keeps the uCtrl UI + sequencer.
//

#include "config.h"
#include "fx_delay.h"
#ifndef NO_PSRAM
#include "fx_reverb.h"
#endif
#include "compressor.h"
#include "synthvoice.h"
#include "sampler.h"
#include <Wire.h>

// lookuptables
static float midi_pitches[128];
static float midi_phase_steps[128];
static float midi_tbl_steps[128];
static float exp_square_tbl[TABLE_SIZE+1];
static float saw_tbl[TABLE_SIZE+1];
static float exp_tbl[TABLE_SIZE+1];
static float knob_tbl[TABLE_SIZE+1]; // exp-like curve
static float shaper_tbl[TABLE_SIZE+1]; // illinear tanh()-like curve
static float lim_tbl[TABLE_SIZE+1]; // diode soft clipping at about 1.0
static float sin_tbl[TABLE_SIZE+1];
static float norm1_tbl[16][16]; // cutoff-reso pair gain compensation
static float norm2_tbl[16][16]; // wavefolder-overdrive gain compensation

// service variables and arrays
volatile uint32_t s1t, s2t, drt, fxt, s1T, s2T, drT, fxT, art, arT, c0t, c0T, c1t, c1T; // debug timing
volatile uint32_t prescaler;
static  uint32_t  last_reset = 0;
static  float     param[POT_NUM];
static uint8_t    ctrl_hold_notes;
uint8_t _pot_scheme = 0; // pot mapping scheme: 0=off, 1=A, 2=B, 3=C
// browse-mode encoder volume (see setBrowseEncoderInc/Dec in 1_uctrl.ino):
// adjusts _master_volume (0..255) - the SAME value the syst page "vol" slot
// edits - so browse and syst are ONE volume, max 100%, and it persists with
// the EEPROM session (4_storage.ino). Read at audio rate by i2s_output().
const uint8_t VOL_STEP = 3;
void volumeDown() { if (_master_volume >= VOL_STEP) _master_volume -= VOL_STEP; else _master_volume = 0; }
void volumeUp()   { if (_master_volume <= 255 - VOL_STEP) _master_volume += VOL_STEP; else _master_volume = 255; }

// Audio buffers of all kinds
volatile uint8_t current_gen_buf = 0; // set of buffers for generation
volatile uint8_t current_out_buf = 1; // set of buffers for output
static float synth1_buf[2][DMA_BUF_LEN];    // synth1 mono
static float synth2_buf[2][DMA_BUF_LEN];    // synth2 mono
static float drums_buf_l[2][DMA_BUF_LEN];   // drums L
static float drums_buf_r[2][DMA_BUF_LEN];   // drums R
static float mix_buf_l[2][DMA_BUF_LEN];     // mix L channel
static float mix_buf_r[2][DMA_BUF_LEN];     // mix R channel
static union {
  int16_t _signed[DMA_BUF_LEN * 2];
  uint16_t _unsigned[DMA_BUF_LEN * 2];
} out_buf[2];                               // i2s L+R output buffer
size_t bytes_written;                       // i2s result

volatile boolean processing = false;
#ifndef NO_PSRAM
volatile float rvb_k1, rvb_k2, rvb_k3;
#endif
volatile float dly_k1, dly_k2, dly_k3;

// tasks
TaskHandle_t SynthTask1;
TaskHandle_t SynthTask2;

// 303-like synths
SynthVoice Synth1(0); // instance 0 to recognize from the inside
SynthVoice Synth2(1); // instance 1 to recognize from the inside

// 808-like drums
Sampler Drums( DEFAULT_DRUMKIT ); // argument: starting drumset [0 .. total-1]

// Global effects
FxDelay Delay;
#ifndef NO_PSRAM
FxReverb Reverb;
#endif
Compressor Comp;

// forward declarations from general.ino / i2s_setup.ino
static void drums_generate();
static void synth1_generate();
static void synth2_generate();
static void IRAM_ATTR mixer();
static void i2s_output();

/*
 * Core0 audio task #1 (generation side, pinned to Core0).
 * Got notification from the sibling Core0 task #2 -> fill synth1 + drums
 * buffers, then notify task #2 to mix/output and generate synth2.
 */
static void IRAM_ATTR audio_task1(void *userData) {
  while (true) {
    taskYIELD();
    if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY)) {
      c0t = micros();

      current_gen_buf = current_out_buf;      // swap buffers
      current_out_buf = 1 - current_gen_buf;

      xTaskNotifyGive(SynthTask2);            // ask the sibling Core0 task (#2) to mix/output

      s1t = micros();
      synth1_generate();
      s1T = micros() - s1t;

      drt = micros();
      drums_generate();
      drT = micros() - drt;
    }
    taskYIELD();
    c0T = micros() - c0t;
  }
}

/*
 * Core0 audio task #2 (mix/output + synth2, pinned to Core0).
 * Got notification from the sibling Core0 task #1 -> mix + i2s output,
 * generate synth2, then notify task #1 to continue the cycle.
 */
static void IRAM_ATTR audio_task2(void *userData) {
  while (true) {
    taskYIELD();
    if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY)) {
      c1t = micros();
      fxt = micros();
      mixer();
      i2s_output();
      fxT = micros() - fxt;

      taskYIELD();

      s2t = micros();
      synth2_generate();
      s2T = micros() - s2t;

      xTaskNotifyGive(SynthTask1);
    }

    c1T = micros() - c1t;

#ifdef DEBUG_TIMING
    // print DSP cost every ~100 frames; frame budget = ms_per_frame
    // uses Serial.printf directly so it works even without DEBUG_ON
    static uint32_t tcnt = 0;
    if (++tcnt >= 100) {
      tcnt = 0;
      Serial.printf("AUDIO S1=%lu DR=%lu FX=%lu S2=%lu c0=%lu c1=%lu budget=%luus\r\n",
        (unsigned long)s1T, (unsigned long)drT, (unsigned long)fxT,
        (unsigned long)s2T, (unsigned long)c0T, (unsigned long)c1T,
        (unsigned long)(1000000UL / SAMPLE_RATE * DMA_BUF_LEN));
    }
#endif

#ifdef TEST_POTS
    art = micros();
    readPots();
    arT = micros() - art;
#endif
  }
}

/* 
 *  AcidBox audio engine setup (no MIDI hardware, no UI)
 */
void acidboxInit() {

  btStop(); // we don't want bluetooth to consume our precious cpu time

  buildTables();

  for (int i = 0; i < POT_NUM; i++) pinMode( POT_PINS[i] , INPUT);

  Synth1.Init();
  Synth2.Init();
  Drums.Init();
#ifndef NO_PSRAM
  Reverb.Init();
#endif
  Delay.Init();
  Comp.Init(SAMPLE_RATE);

  // silence while we haven't loaded anything reasonable
  for (int i = 0; i < DMA_BUF_LEN; i++) {
    drums_buf_l[current_gen_buf][i] = 0.0f ;
    drums_buf_r[current_gen_buf][i] = 0.0f ;
    synth1_buf[current_gen_buf][i] = 0.0f ;
    synth2_buf[current_gen_buf][i] = 0.0f ;
    out_buf[current_out_buf]._signed[i * 2] = 0 ;
    out_buf[current_out_buf]._signed[i * 2 + 1] = 0 ;
    mix_buf_l[current_out_buf][i] = 0.0f;
    mix_buf_r[current_out_buf][i] = 0.0f;
  }

  i2sInit();

  // Both audio tasks on Core0; Core1 is reserved for the uCtrl UI/display/sequencer.
  // Keeping the I2S DMA feed away from the same core that drives the OLED refresh prevents
  // DMA underruns (audio glitches) when the UI repaints.
  xTaskCreatePinnedToCore( audio_task1, "SynthTask1", 5000, NULL, 1, &SynthTask1, 0 );
  xTaskCreatePinnedToCore( audio_task2, "SynthTask2", 5000, NULL, 1, &SynthTask2, 0 );

  // somehow we should allow tasks to run
  xTaskNotifyGive(SynthTask1);
  processing = true;
}

//
// Internal routing from AciduinoV2 sequencer/UI to the AcidBox engine.
// channel follows AcidBox conventions:
//   SYNTH1_MIDI_CHAN (1) -> Synth1
//   SYNTH2_MIDI_CHAN (2) -> Synth2
//   DRUM_MIDI_CHAN  (10) -> Drums       (808)
//
void acidboxDispatch(uint8_t msg_type, uint8_t byte1, uint8_t byte2, uint8_t channel)
{
  switch (msg_type) {
    case NOTE_ON:
      if (channel == DRUM_MIDI_CHAN )        {Drums.NoteOn(byte1, byte2);}
      else if (channel == SYNTH1_MIDI_CHAN ) {Synth1.on_midi_noteON(byte1, byte2);}
      else if (channel == SYNTH2_MIDI_CHAN ) {Synth2.on_midi_noteON(byte1, byte2);}
      break;
    case NOTE_OFF:
      if (channel == DRUM_MIDI_CHAN )        {Drums.NoteOff(byte1);}
      else if (channel == SYNTH1_MIDI_CHAN ) {Synth1.on_midi_noteOFF(byte1, byte2);}
      else if (channel == SYNTH2_MIDI_CHAN ) {Synth2.on_midi_noteOFF(byte1, byte2);}
      break;
    default:
      break;
  }
}

// CC routing for the AcidBox engine (global FX + per-instrument)
void acidboxDispatchCC(uint8_t cc_number, uint8_t cc_value, uint8_t channel)
{
  switch (cc_number) {
    case CC_ANY_COMPRESSOR:
      Comp.SetRatio(3.0f + cc_value * 0.307081f);
      break;
    case CC_ANY_DELAY_TIME:
      Delay.SetLength(cc_value * MIDI_NORM);
      break;
    case CC_ANY_DELAY_FB:
      Delay.SetFeedback(cc_value * MIDI_NORM);
      break;
    case CC_ANY_DELAY_LVL:
      Delay.SetLevel(cc_value * MIDI_NORM);
      break;
#ifndef NO_PSRAM
    case CC_ANY_REVERB_TIME:
      Reverb.SetTime(cc_value * MIDI_NORM);
      break;
    case CC_ANY_REVERB_LVL:
      Reverb.SetLevel(cc_value * MIDI_NORM);
      break;
#endif
    default:
      if (channel == DRUM_MIDI_CHAN )         {Drums.ParseCC(cc_number, cc_value);}
      else if (channel == SYNTH1_MIDI_CHAN )  {Synth1.ParseCC(cc_number, cc_value);}
      else if (channel == SYNTH2_MIDI_CHAN )  {Synth2.ParseCC(cc_number, cc_value);}
  }
}

void readPots() {
  static const float snap = 0.003f;
  static uint8_t i = 0;
  static float tmp;
  static const float NORMALIZE_ADC = 1.0f / 4096.0f;
  tmp = (float)analogRead(POT_PINS[i]) * NORMALIZE_ADC;
  if (fabs(tmp - param[i]) > snap) {
    param[i] = tmp;
    paramChange(i, tmp);
  }
  i++;
  i %= POT_NUM;
}

void paramChange(uint8_t paramNum, float paramVal) {
  DEBF ("param %d val %0.4f\r\n" , paramNum, paramVal);
  float norm = paramVal;               // 0..1 raw
  paramVal *= 127.0;
  switch (_pot_scheme) {
    case 0: // scheme off: pots do nothing
      break;
    case 1: // scheme A (default): cutoff / delay / reverb
      switch (paramNum) {
        case 0: // R-1 = filter cutoff (brightness sweep)
          Synth1.ParseCC(CC_303_CUTOFF, paramVal);
          Synth2.ParseCC(CC_303_CUTOFF, paramVal);
          break;
        case 1: // R-2 = delay/echo amount (exponential curve, saturates fast)
        {
          float send = (1.0f - expf(-norm * 4.0f)) * 127.0f;
          Synth1.ParseCC(CC_303_DELAY_SEND, send);
          Synth2.ParseCC(CC_303_DELAY_SEND, send);
          Drums.ParseCC(CC_808_DELAY_SEND, send);
          Delay.SetLevel(1.0f);      // full wet level, amount handled by send
          Delay.SetFeedback(0.5f);   // pronounced repeats
          break;
        }
        case 2: // R-3 = reverb amount + room size (exponential curve)
#ifdef NO_PSRAM
          break;
#else
        {
          float send = (1.0f - expf(-norm * 4.0f)) * 127.0f;
          Synth1.ParseCC(CC_303_REVERB_SEND, send);
          Synth2.ParseCC(CC_303_REVERB_SEND, send);
          Drums.ParseCC(CC_808_REVERB_SEND, send);
          Reverb.SetLevel(1.0f);          // full wet level, amount handled by send
          Reverb.SetTime(0.45f + norm * 0.5f); // short room -> long hall with knob
          break;
        }
#endif
        default:
          {}
      }
      break;
    case 2: // scheme B (performance): cutoff / resonance / overdrive
      switch (paramNum) {
        case 0: // R-1 = filter cutoff
          Synth1.ParseCC(CC_303_CUTOFF, paramVal);
          Synth2.ParseCC(CC_303_CUTOFF, paramVal);
          break;
        case 1: // R-2 = resonance (screamy self-oscillation)
          Synth1.ParseCC(CC_303_RESO, paramVal);
          Synth2.ParseCC(CC_303_RESO, paramVal);
          break;
        case 2: // R-3 = overdrive + distortion drive
          Synth1.ParseCC(CC_303_OVERDRIVE, paramVal);
          Synth1.ParseCC(CC_303_DISTORTION, paramVal);
          Synth2.ParseCC(CC_303_OVERDRIVE, paramVal);
          Synth2.ParseCC(CC_303_DISTORTION, paramVal);
          break;
        default:
          {}
      }
      break;
    case 3: // scheme C (drums): 808 filter sweep / delay / reverb
      switch (paramNum) {
        case 0: // R-1 = 808 kick/tom filter cutoff (tone sweep)
          Drums.ParseCC(CC_808_CUTOFF, paramVal);
          break;
        case 1: // R-2 = delay/echo amount (exponential curve)
        {
          float send = (1.0f - expf(-norm * 4.0f)) * 127.0f;
          Synth1.ParseCC(CC_303_DELAY_SEND, send);
          Synth2.ParseCC(CC_303_DELAY_SEND, send);
          Drums.ParseCC(CC_808_DELAY_SEND, send);
          Delay.SetLevel(1.0f);
          Delay.SetFeedback(0.5f);
          break;
        }
        case 2: // R-3 = reverb amount + room size
#ifdef NO_PSRAM
          break;
#else
        {
          float send = (1.0f - expf(-norm * 4.0f)) * 127.0f;
          Synth1.ParseCC(CC_303_REVERB_SEND, send);
          Synth2.ParseCC(CC_303_REVERB_SEND, send);
          Drums.ParseCC(CC_808_REVERB_SEND, send);
          Reverb.SetLevel(1.0f);
          Reverb.SetTime(0.45f + norm * 0.5f);
          break;
        }
#endif
        default:
          {}
      }
      break;
    default:
      {}
  }
}

// cycle pot scheme off -> A -> B -> C on SHIFT short press (see handlePotSchemePress)
void cyclePotScheme()
{
  _pot_scheme++;
  _pot_scheme %= 4;
  // re-apply current pot positions against the new scheme immediately
  for (uint8_t i = 0; i < POT_NUM; i++) {
    if (param[i] > 0.0f) paramChange(i, param[i]);
  }
  DEBF("pot scheme -> %d\r\n", _pot_scheme);
}