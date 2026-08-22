uint8_t _bpm_blink_timer = 1;

#if defined(USE_BPM_LED)
void handle_bpm_led(uint32_t tick)
{
  // BPM led indicator
  if ( !(tick % (96)) || (tick == 1) ) {  // first compass step will flash longer
    _bpm_blink_timer = 8;
    uCtrl.dout->write(BPM_LED, HIGH, 1);
  } else if ( !(tick % (24)) ) {   // each quarter led on
    uCtrl.dout->write(BPM_LED, HIGH, 1);
  } else if ( !(tick % _bpm_blink_timer) ) { // get led off
    uCtrl.dout->write(BPM_LED, LOW, 1);
    _bpm_blink_timer = 1;
  }
}
#endif

void uClockSetup()
{
  // Inits the clock
  uClock.init();
  
  // Set the callback function for the step sequencer on 96PPQN and for step sequencer feature
  uClock.setOnPPQN(onPPQNCallback);
  uClock.setOnStep(onStepCallback);
  // Set the callback function for the clock output to send MIDI Sync message.
  uClock.setOnSync24(onSync24Callback);
  // Set the callback function for MIDI Start and Stop messages.
  uClock.setOnClockStart(onClockStart);  
  uClock.setOnClockStop(onClockStop);
  
  // Set the clock BPM to 126 BPM
  uClock.setTempo(126);
  //uClock.setMode(uClock.EXTERNAL_CLOCK);
}

// keep gears synced on 24PPQN resolution
void onSync24Callback(uint32_t tick) 
{
  // Send MIDI_CLOCK to external gears
  sendMidiClock();
#if defined(USE_BPM_LED)
  // led clock monitor
  handle_bpm_led(tick);
#endif
}

// The callback function wich will be called by uClock each Pulse of 96PPQN clock resolution.
void onPPQNCallback(uint32_t tick) 
{
  // sequencer tick
  AcidSequencer.on96PPQN(tick);
#if defined(USE_BPM_LED)
  // led clock monitor
  handle_bpm_led(tick);
#endif
}

// The callback function wich will be called by uClock each new step event time
void onStepCallback(uint32_t step) 
{
  // full silence after a short-press F2: neither engine gets driven
  if (_jukebox_mute) return;
  // JUKEBOX owns the audio path when armed and the sequencer is not playing
  // (_jukebox_armed == true). Sequencer playing (_playing == true) always
  // overrides it. Both share the same hardware clock = sample-accurate tempo.
#ifdef JUKEBOX
  if (_jukebox_armed && !_playing) {
    acidJukeboxStep();
    return;
  }
#endif
  // sequencer tick
  AcidSequencer.onStep(step, uClock.getShuffleLength());
}

// The callback function wich will be called when clock starts by using Clock.start() method.
// NOTE: the master clock now runs from boot (uClock.start() in setup) and never
// stops while the box is on; engine switching is done purely via _playing in
// onStepCallback, so these callbacks only fire once and must NOT toggle _playing.
void onClockStart() 
{
  sendMidiStart();
}

// The callback function wich will be called when clock stops by using Clock.stop() method.
void onClockStop() 
{
  sendMidiStop();
  // clear all tracks stack note(all floating notes off!)
  AcidSequencer.clearStackNote();
#if defined(USE_BPM_LED)
  // force to turn bpm led off
  uCtrl.dout->write(BPM_LED, LOW);
#endif
}
