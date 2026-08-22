void initSequencer()
{
  // init default track output data
  // internal AcidBox engine mapping:
  //   303 tracks alternate Synth1 (ch1) / Synth2 (ch2), 808 track -> Drums (ch10)
  for(uint8_t track=0; track < TRACK_NUMBER_303+TRACK_NUMBER_808; track++) {
    _track_output_setup[track].output = MIDI_OUTPUT;
    if (track < TRACK_NUMBER_303) {
      _track_output_setup[track].channel = (track % 2 == 0) ? SYNTH1_MIDI_CHAN : SYNTH2_MIDI_CHAN;
    } else {
      _track_output_setup[track].channel = DRUM_MIDI_CHAN;
    }
    _track_output_setup[track].port = 0;
  }
  
  // the acid sequencer main output callback
  AcidSequencer.setOutputCallback(sequencerOutHandler);

  // we're going to init epprom in two cases:
  // if track layout changes || if no aciduino data present at epprom
  // so if you want to keep your pattenrs and change layout consider backup pattenrs into another sequencer
  // because they will be wipeout for the new memory layout to take place
  if (checkEppromDataLayoutChange()) {
    Serial.println("[initSeq] epprom layout changed -> eppromInit()");
    eppromInit();
  } else {
    Serial.println("[initSeq] epprom magic OK, no rebuild");
  }

  // load shuffle form memory pattern?
  int8_t init_template[2] = {0,0};
  uClock.setShuffleTemplate(init_template, 2);

  // load epprom saved session
  loadSession();
  // load first pattern
  loadPattern(0);
  // DIAGNOSTIC: unconditionally regenerate the single-track test pattern on
  // every boot (override whatever is stored) until the nasty sound is isolated.
  generateDefaultPattern();
  savePattern(0);
}

// returns true if the given pattern has no note/roll/step set on any track
bool patternIsEmpty(uint8_t pattern)
{
  uint8_t track_number = TRACK_NUMBER_303 + TRACK_NUMBER_808;
  for (uint8_t track=0; track < track_number; track++) {
    uint16_t length = AcidSequencer.getTrackLength(track);
    for (uint16_t step=0; step < length; step++) {
      if (AcidSequencer.stepOn(track, step) || AcidSequencer.rollOn(track, step))
        return false;
    }
  }
  return true;
}

// fill pattern with a randomized default acid groove
void generateDefaultPattern()
{
#ifdef JUKEBOX
  // import the currently playing JUKEBOX melody into pattern 0
  acidJukeboxImportToPattern();
#else
  // DIAGNOSTIC: single minimal 303 track only, nothing else.
  // isolate whether the "nasty" sound comes from one 303 voice itself
  // (engine/voice issue) or from stacking/density.
  AcidSequencer.clearTrack(0);
  AcidSequencer.clearTrack(1);
  AcidSequencer.clearTrack(2);
  AcidSequencer.clearTrack(3);
  AcidSequencer.clearTrack(TRACK_NUMBER_303, 0);
  AcidSequencer.setTrackVoice(TRACK_NUMBER_303, 0);
  AcidSequencer.acidRandomize(0, 30, 40, 30, 10, 3, 24, 12);   // sparse low 303, Synth1
#endif
}

// used by AcidSequencer object as callback to spill data out
void sequencerOutHandler(uint8_t msg_type, uint8_t note, uint8_t velocity, uint8_t track)
{
  switch(_track_output_setup[track].output) {
    case MIDI_OUTPUT:
      midiSequencerOutHandler(msg_type, note, velocity, _track_output_setup[track].channel, _track_output_setup[track].port);
      break;
    case CV_OUTPUT:
      // soon boy...
      break;
    case GATE_OUTPUT:
      // soooooooon...
      break;
  }
}


void playStop()
{
  // toggle engine: the master clock (uClock) runs continuously and
  // onStepCallback routes to Aciduino sequencer (_playing=true) or JUKEBOX
  // (_playing=false). Send MIDI start/stop out for external sync.
  _playing = !_playing;
  if (_playing) {
    sendMidiStart();
  } else {
    sendMidiStop();
    // clear all tracks stack note(all floating notes off!)
    AcidSequencer.clearStackNote();
  }
}

// TRUE play/pause: toggle full silence (_jukebox_mute) so the audio chain
// actually goes quiet. playStop() only swaps between the Aciduino sequencer
// and the JUKEBOX auto-tune, which never sounds paused.
void playPause()
{
  _jukebox_mute = !_jukebox_mute;
  if (_jukebox_mute) {
    sendMidiStop();
    AcidSequencer.clearStackNote();
  } else {
    sendMidiStart();
  }
}

//
// Transport + REC are resolved on BM-C long press (see handleRecPress).
// playStop() is the shared toggle; JUKEBOX import lives in acidJukeboxImportToPattern().
//

void recToggle()
{
  AcidSequencer.setRecStatus(!AcidSequencer.getRecStatus());
}

// SHIFT solo press variables (must be declared before handleRecPress which reads _scheme_other_pressed)
unsigned long _scheme_press_ms = 0;
bool _scheme_waiting_release = false;
bool _scheme_other_pressed = false;
const unsigned long SCHEME_LONG_MS = 500;

// polled from loop(): SHIFT held + another button = transport/REC/track-switch.
// Solo SHIFT press (no other button) is handled by handlePotSchemePress instead.
// BROWSE mode: SHIFT+button short tap = play/stop on every page.
// EDIT mode: SHIFT held long + another button = REC on seqr, play/stop elsewhere.
void handleRecPress()
{
  int8_t rec_port = uCtrl.page->_nav_ctrl_port.shift;
  if (rec_port < 0) { _rec_waiting_release = false; return; }
  bool shift_pressed = uCtrl.din->getDataRaw(rec_port) == 1;

  // rising edge: only proceed if another nav button is simultaneously held
  if (shift_pressed && !_rec_waiting_release) {
    if (!_scheme_other_pressed) return; // solo SHIFT → handled by handlePotSchemePress
    _rec_press_ms = millis();
    _rec_waiting_release = true;
    _rec_long_fired = false;
    _rec_wheeled = false;
  }

  // holding: check long press (EDIT-mode behaviour)
  if (shift_pressed && _rec_waiting_release && !_rec_long_fired &&
      (millis() - _rec_press_ms) >= REC_LONG_MS) {
    _rec_long_fired = true;
    // SEQr page: BM-C long press = REC toggle
    if (!uCtrl.page->isBrowseLock() && strcmp(uCtrl.page->getPageName(), "seqr") == 0) {
      recToggle();
    // syst page: the tempo slot's short press already toggles play (change()),
    // so a long press here must NOT fire playStop again (double toggle).
    // gene/ptrn/midi pages: BM-C long press = play/stop (sequencer/jukebox).
    } else if (strcmp(uCtrl.page->getPageName(), "syst") != 0) {
      playStop();
    }
  }

  // falling edge: short tap = play/stop (all pages except syst)
  if (!shift_pressed && _rec_waiting_release) {
    if (!_rec_long_fired && !_rec_wheeled && uCtrl.page->isBrowseLock()) {
      playStop();
    }
    _rec_waiting_release = false;
  }
}

// toggle the global UI mode: BROWSE (default, d-pad = page/sub-page nav, no
// value edits, pots keep sending CC) <-> EDIT (per-page editing, see
// Page::setBrowseLock / Page::processComponentEvent)
void toggleBrowseEdit()
{
  uCtrl.page->setBrowseLock(!uCtrl.page->isBrowseLock());
  Serial.printf("[UI] mode -> %s\r\n", uCtrl.page->isBrowseLock() ? "BROWSE" : "EDIT");
}

void handlePotSchemePress()
{
  int8_t scheme_port = uCtrl.page->_nav_ctrl_port.shift;
  if (scheme_port < 0) { _scheme_waiting_release = false; return; }
  bool pressed = uCtrl.din->getDataRaw(scheme_port) == 1;

  // rising edge: init the press window
  if (pressed && !_scheme_waiting_release) {
    _scheme_press_ms = millis();
    _scheme_waiting_release = true;
    _scheme_other_pressed = false;
  }

  // while held: if any other control got used, it's a shift-combo (modifier),
  // so this press is NOT a scheme switch / mode toggle.
  if (pressed && _scheme_waiting_release) {
    int8_t ports[10] = {
      uCtrl.page->_nav_ctrl_port.up,
      uCtrl.page->_nav_ctrl_port.down,
      uCtrl.page->_nav_ctrl_port.left,
      uCtrl.page->_nav_ctrl_port.right,
      uCtrl.page->_nav_ctrl_port.function1,
      uCtrl.page->_nav_ctrl_port.function2,
      uCtrl.page->_nav_ctrl_port.decrementer,
      uCtrl.page->_nav_ctrl_port.incrementer,
      uCtrl.page->_nav_ctrl_port.decrementer_secondary,
      uCtrl.page->_nav_ctrl_port.incrementer_secondary
    };
    for (int i = 0; i < 10; i++) {
      if (ports[i] >= 0 && uCtrl.din->getDataRaw(ports[i]) == 1) {
        _scheme_other_pressed = true;
      }
    }
  }

  // falling edge: only a clean solo press is a semantics trigger.
  // SHIFT short solo = cycle pot scheme (BROWSE/EDIT moved to encoder push).
  if (!pressed && _scheme_waiting_release) {
    if (!_scheme_other_pressed) {
      cyclePotScheme();
    }
    _scheme_waiting_release = false;
  }
}

// polled from loop(): encoder push (GENERIC_BUTTON_1) short press =
// toggles BROWSE/EDIT. Long press is ignored (no physical function bound).
unsigned long _enc_press_ms = 0;
bool _enc_waiting_release = false;
const unsigned long ENC_LONG_MS = 500;

void handleEncoderPress()
{
  int8_t enc_port = GENERIC_BUTTON_1;
  if (enc_port < 0) { _enc_waiting_release = false; return; }
  bool pressed = uCtrl.din->getDataRaw(enc_port) == 1;

  // rising edge: timestamp the press
  if (pressed && !_enc_waiting_release) {
    _enc_press_ms = millis();
    _enc_waiting_release = true;
  }

  // falling edge: short press = toggle BROWSE/EDIT
  if (!pressed && _enc_waiting_release) {
    if ((millis() - _enc_press_ms) < ENC_LONG_MS) {
      toggleBrowseEdit();
    }
    _enc_waiting_release = false;
  }
}

void previousTrack()
{
  if (_selected_track == 0) {
    _selected_track = AcidSequencer.getTrackNumber() - 1;
  } else {
    --_selected_track;
  }
}

void nextTrack()
{
  if (_selected_track == AcidSequencer.getTrackNumber() - 1) {
    _selected_track = 0;
  } else {
    ++_selected_track;
  }
}

// BM-C hold + encoder rotation = track switch (or, on the seqr steps row in
// EDIT, octave / voice config - swapped with SHIFT+F1/F2), wired in
// 1_uctrl.ino via setBmcCtrlAction(ENCODER_DEC/INC). Restricted to the
// seqr/gene/midi pages: syst is the transport page (BM-C tap = play/pause,
// never steal it) and ptrn uses the BM-C tap for pattern/mute cell edits. On
// the active pages the encoder rotation nudge that rides on the press itself
// is already swallowed by the page-level gate window (see page.cpp _bmc_gate_ms).
static bool bmcTrackPageActive()
{
  const char * page = uCtrl.page->getPageName();
  return page && (strcmp(page, "seqr") == 0 ||
                  strcmp(page, "gene") == 0 ||
                  strcmp(page, "midi") == 0);
}

bool seqrEncoderTrim(int8_t dir); // defined in page_sequencer.ino

bool bmcEncoderPrevTrack()
{
  if (!bmcTrackPageActive()) return false;
  // swapped with SHIFT+F1/F2: BM-C held + encoder trims octave / voice config
  // on the seqr steps row (EDIT); otherwise (browse, locator/rec subpage,
  // gene/midi) it keeps switching tracks.
  if (strcmp(uCtrl.page->getPageName(), "seqr") != 0 || !seqrEncoderTrim(-1)) {
    previousTrack();
  }
  // BM-C is also the tap REC/transport key (500ms). A real track/octave nudge
  // must not then fire REC when the user keeps holding, so reset the long-press
  // window on every consumed detent. Mark the press as "wheeled" so a quick
  // tap-release afterwards does not fire the browse play/stop.
  _rec_press_ms = millis();
  _rec_wheeled = true;
  return true;
}

bool bmcEncoderNextTrack()
{
  if (!bmcTrackPageActive()) return false;
  if (strcmp(uCtrl.page->getPageName(), "seqr") != 0 || !seqrEncoderTrim(1)) {
    nextTrack();
  }
  _rec_press_ms = millis();
  _rec_wheeled = true;
  return true;
}