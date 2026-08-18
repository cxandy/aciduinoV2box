

void step_sequencer_page_init()
{
  //uCtrl.page->set("seqr", step_sequencer_page_create, step_sequencer_page_destroy, step_sequencer_page_refresh, step_sequencer_page_digital_input, step_sequencer_page_analog_input, 2);   
  uCtrl.page->set("seqr", step_sequencer_page_create, step_sequencer_page_destroy, step_sequencer_page_refresh, step_sequencer_page_digital_input, nullptr, 2);     
}

void step_sequencer_page_create()
{
  // The whole UI now boots into global BROWSE mode (see Page::_browse_lock):
  // d-pad navigates pages/sub-pages, encoder + generic value edits are off.
  // Enter EDIT with SHIFT long press (see toggleBrowseEdit). The old per-page
  // setEditLock(true) value lock is gone - BROWSE mode replaces it globally.
  uCtrl.dout->writeAll(LOW); 
}

void step_sequencer_page_destroy()
{
  uCtrl.dout->writeAll(LOW);
}

// forward decls for the subpage-1 F1/F2 actions (defined later in this file /
// other ino), safe for member bodies even without Arduino's proto pass
void backToEditor();
void recToggle();

struct RecInputSource : PageComponent {
    
    void view() {
      genericOptionView("rec", String(String("midi") + _midi_rec_port), line, col, selected);
      // reuse the empty bottom bar as action bar; F1 lights up while REC is on
      setF1("rec", AcidSequencer.getRecStatus() ? 1 : 0);
      setF2("edit");
    }

    void change(int16_t data) {
      if (isBmCPressRedundant(data)) return;
      data = parseData(data, 1, uCtrl.midi->sizeOf(), _midi_rec_port);
      ATOMIC(_midi_rec_port = data)
    }

    void function1() {
      recToggle();
    }

    void function2() {
      backToEditor();
    }

} recInputComponent;

struct RecMode : PageComponent {

    uint8_t rec_mode = 0;

    void view() {
      genericOptionView("mode", rec_mode == 0 ? String("real") : String("step"), line, col, selected);
      setF1("rec", AcidSequencer.getRecStatus() ? 1 : 0);
      setF2("edit");
    }

    void change(int16_t data) {
      if (isBmCPressRedundant(data)) return;
      data = parseData(data, 0, 1, rec_mode);
      rec_mode = data;
      // actually apply the mode to the sequencer (was dead config before)
      AcidSequencer.setRecMode(rec_mode == 0 ? REALTIME : STEP);
    }

    void function1() {
      recToggle();
    }

    void function2() {
      backToEditor();
    }

} recModeComponent;

struct StepSequencer : PageComponent {

    // step sequencer theme editor
    // http://dotmatrixtool.com/#
    // 8px by 8px, row major, little endian
    // made your self a nice theme? share it with aciduino community via pull request!
    const uint8_t STEP_ON[8] = {0x00, 0x00, 0x3c, 0x3c, 0x3c, 0x3c, 0x00, 0x00};
    const uint8_t STEP_OFF[8] = {0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00};
    const uint8_t STEP_SELECTED[8] = {0xff, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0xff};
    const uint8_t STEP_TIME_SIGNATURE_MARK[8] = {0x03, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x03};
    uint8_t step_asset[8] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    uint8_t selected_locator = 0;
    uint8_t locator_length = 0;
    uint8_t locator_current = 0;
    uint8_t selected_step = 0;
    uint8_t curr_step = 0;
    uint16_t step_size = 0;
    uint8_t pot_last_note = 36;
    bool full_size_view = false;
    // rec and preview function helpers
    uint8_t rec_track = 0;
    uint8_t rec_note = 36;

    StepSequencer() {
      // we want this component to be 2 lines for compact view(5 for full sized view) and 2 grids navigable object
      line_size = 2;
      grid_size = 2;
      // enables changeRelease() for release state of generic 1/2 buttons
      change_full_state = true;
      // enable more complex nav by updating selector pointer of page component
      update_selector = true;
    }

    void setViewMode(bool full_size) {
      if (full_size != full_size_view) {
        full_size_view = full_size;
        selected_locator = selected_step / (full_size_view ? 64 : 16); 
        step_size = AcidSequencer.getTrackLength(_selected_track);
        line_size = full_size_view ? (selected_locator == locator_length-1 ? ceil((step_size - (selected_locator * 64)) / 16) : 4) + 1 : 2;
      }
    }

    void view() {
      uint8_t steps_line = line + 1;
      uint8_t line_idx = 0, step_on = 0;
      uint8_t max_steps_per_view = full_size_view ? 64 : 16;

      // IN STEP REC MODE the edit cursor is the rec-step (AUTO-ADVANCES after
      // each written note). Keep the UI in sync with the sequencer cursor.
      if (AcidSequencer.getRecStatus() && AcidSequencer.getRecMode() == STEP) {
        selected_step = AcidSequencer.getRecStep();
      }

      curr_step = AcidSequencer.getCurrentStep(_selected_track);
      step_size = AcidSequencer.getTrackLength(_selected_track);
      locator_current = curr_step == 0 ? 0 : curr_step / max_steps_per_view;
      locator_length = ceil((float)step_size/max_steps_per_view);
      // fix selected step changes on tracks with different track length
      selected_step = selected_step >= step_size ? step_size - 1 : selected_step;
      selected_locator = selected_locator >= locator_length ? locator_current : selected_locator;
      // force it again in case track length change
      line_size = full_size_view ? (selected_locator == locator_length-1 ? ceil((step_size - (selected_locator * 64)) / 16) : 4) + 1 : 2;

#if defined(USE_LED_8) || defined(USE_LED_16) || defined(USE_LED_24)
      // locator leds
      uCtrl.dout->writeAll(LOW);
      if (locator_current !=  selected_locator || !selected) {
        uCtrl.dout->write(locator_current+SELECTOR_LED_1, HIGH); 
      }
      // selected locator and selected componet?
      if ((selected_line == 1 || selected_line == 2) && selected) {
        uCtrl.dout->write(selected_locator+SELECTOR_LED_1, uCtrl.dout->blink() ? LOW : HIGH);
      }
#endif
      
      // step locators
      uint8_t bar_size = 128 / locator_length;
      for (uint8_t i=0; i < locator_length; i++) {
        uCtrl.oled->drawBox(y+(locator_current == i ? 3 : 4), x+(bar_size*i)+2, (locator_current == i ? 3 : 1), bar_size-4, (selected_locator == i && (selected_line == 1 || selected_line >= 2) && selected));
      }

      // steps
      uint16_t first_step = selected ? selected_locator * max_steps_per_view : locator_current * max_steps_per_view;
      uint16_t last_step = first_step + max_steps_per_view > step_size ? step_size : first_step + max_steps_per_view;
      for (uint16_t step_idx=first_step; step_idx < last_step; step_idx++) {
        step_on = AcidSequencer.stepOn(_selected_track, step_idx);
        line_idx = step_idx % 16;

        // only use this in full sized mode
        if (line_idx == 0 && step_idx%64 != 0 && full_size_view) {
          steps_line++;
        }
    
        // reset step asset memory 8 bytes array
        memset(step_asset, 0x00, sizeof(step_asset));
    
        // step on/off?
        if (step_on) {
          uCtrl.oled->mergeBitmap(step_asset, (uint8_t*)STEP_ON);
#if defined(USE_LED_16) || defined(USE_LED_24)
          uCtrl.dout->write(line_idx+STEP_LED_1, HIGH);
#endif
        } else {
          uCtrl.oled->mergeBitmap(step_asset, (uint8_t*)STEP_OFF);
        }
    
        // step time signature mark?
        if (step_idx % 4 == 0) {
          uCtrl.oled->mergeBitmap(step_asset, (uint8_t*)STEP_TIME_SIGNATURE_MARK);
        }
    
        // step current?
        if (curr_step == step_idx && _playing) {
          uCtrl.oled->mergeBitmap(step_asset, (uint8_t*)STEP_SELECTED);
#if defined(USE_LED_16) || defined(USE_LED_24)
          uCtrl.dout->write(line_idx+STEP_LED_1, step_on ? LOW : HIGH);
#endif
        }
    
        // step selected?
        if (selected_step == step_idx && selected && selected_line >= 2) {
           uCtrl.oled->mergeBitmap(step_asset, (uint8_t*)STEP_SELECTED, true);
#if defined(USE_LED_16) || defined(USE_LED_24)
           uCtrl.dout->write(line_idx+STEP_LED_1, uCtrl.dout->blink() ? LOW : HIGH);
#endif
        }
    
        uCtrl.oled->print(step_asset, steps_line, line_idx+1);
      }

      // step info
      uint8_t info_line_idx = full_size_view ? 5 : 2;
      // 303
      if (AcidSequencer.is303(_selected_track)) {
        if (selected_line >= 2) {
          uCtrl.oled->print(AcidSequencer.getNoteString(AcidSequencer.getStepData(_selected_track, selected_step)), line+info_line_idx, 1);
        } else{
          if (AcidSequencer.stepOn(_selected_track, curr_step) && _playing) {
            uCtrl.oled->print(AcidSequencer.getNoteString(AcidSequencer.getStepData(_selected_track, curr_step)), line+info_line_idx, 1);
          }
        }
      // 808
      } else {
        uCtrl.oled->print(AcidSequencer.getTrackVoiceName(_selected_track, AcidSequencer.getTrackVoice(_selected_track)), line+info_line_idx, 1);
        //uCtrl.oled->print(AcidSequencer.getNoteString(AcidSequencer.getTrackVoiceConfig(_selected_track)), line+info_line_idx, 1);
      }

      // f1 and f2
      // Selectors
      if (selected_line == 1) {
          setF1("clear");
          setF2("mute", AcidSequencer.is303(_selected_track) ? AcidSequencer.getMute(_selected_track) : AcidSequencer.getMute(_selected_track, AcidSequencer.getTrackVoice(_selected_track)));
      // Steps
      } else if (selected_line >= 2) {
        // in STEP rec mode F1=clear step, F2=accent (position already synced)
        if (AcidSequencer.getRecStatus() && AcidSequencer.getRecMode() == STEP) {
          setF1("clr st");
          setF2("accent", AcidSequencer.accentOn(_selected_track, selected_step));
        } else {
          setF1("accent", AcidSequencer.accentOn(_selected_track, selected_step));
          // 303
          if (AcidSequencer.is303(_selected_track)) {
            if ((AcidSequencer.stepOn(_selected_track, selected_step-1) || AcidSequencer.tieOn(_selected_track, selected_step-1)) && !AcidSequencer.stepOn(_selected_track, selected_step) && selected_step != 0) {
              setF2("tie", AcidSequencer.tieOn(_selected_track, selected_step));
            } else {
              setF2("slide", AcidSequencer.slideOn(_selected_track, selected_step));
            }
          // 808
          } else {
            setF2("roll", AcidSequencer.rollOn(_selected_track, selected_step));
          }
        }
      }

      // debug
      //uCtrl.oled->print(selected_line, line+info_line_idx, 10);
      
    }

    void nav(uint8_t dir) {

      switch (dir) {
        case UP:
          if (full_size_view && selected_line > 1) {
            if (selected_line == 5) {
              selected_step = (selected_step % 16) + (16*3) + (selected_locator*64);
            } else {
              selected_step = selected_step >= 16 ? selected_step - 16 : step_size - (16 - selected_step);
            }
            selected_locator = selected_step / 64;
            selected_line = ((selected_step % 64) / 16) + 2;
          }
          break;
        case DOWN:
          if (full_size_view && selected_line > 1) {
            if (selected_line == 2) {
              selected_step = (selected_step % 16) + (selected_locator*64);
            } else {
              selected_step = (selected_step + 16) % step_size;
            }
            selected_locator = selected_step / 64;
            selected_line = ((selected_step % 64) / 16) + 2;
          }
          break;
        case LEFT:
          // step locator
          if (selected_line == 1) {
            if (selected_locator == 0) {
              selected_locator = locator_length-1;
              selected_step = (selected_step % 16) * locator_length;
              if (selected_step >= step_size) {
                selected_step = step_size-1;
              }
            } else {
              --selected_locator;
              selected_step -= 16;
            }
          // steps
          } else if(selected_line > 1) {
            if (selected_step == 0) {
              selected_step = step_size-1;
              selected_locator = locator_length-1;
            } else {
              --selected_step;
              selected_locator = selected_step / (full_size_view ? 64 : 16);
            }
            // update the selected line if is full_size_view
            if (full_size_view && selected_line != 1) {
              selected_line = ((selected_step % 64) / 16) + 2;
            }
          }
          break;
        case RIGHT:
          // step locator
          if (selected_line == 1) {
            if (selected_locator == locator_length-1) {
              selected_locator = 0;
              selected_step = selected_step % 16;
              if (selected_step >= step_size) {
                selected_step = step_size-1;
              }
            } else {
              ++selected_locator;
              selected_step += 16;
            }
          // steps
          } else if(selected_line > 1) {
            if (selected_step == step_size-1) {
              selected_step = 0;
              selected_locator = 0;
            } else {
              ++selected_step;
              selected_locator = selected_step / (full_size_view ? 64 : 16);
            }
            // update the selected line if is full_size_view
            if (full_size_view && selected_line != 1) {
              selected_line = ((selected_step % 64) / 16) + 2;
            }
          }
          break;
      }

      // keep grid nav aligned for user best ux experience
      //selected_grid = (float)(selected_locator+1) / locator_length > 0.5 ? 2 : 1;
      //selected_grid = selected_step % 16 >= 8 ? 2 : 1;

      // in STEP rec mode the moved step becomes the new rec cursor
      if (AcidSequencer.getRecStatus() && AcidSequencer.getRecMode() == STEP)
        AcidSequencer.setRecStep(selected_step);
    }
    
    void change(int16_t data) {
      
      if (data == DECREMENT || data == INCREMENT) {

        // toggle on/off step with generic button 2(INCREMENT)
        if (data == INCREMENT && selected_line != 1) {
          AcidSequencer.rest(_selected_track, selected_step, AcidSequencer.stepOn(_selected_track, selected_step));
        // tap button for preview and realtime record with generic button 1(DECREMENT)
        } else {
          // step or realtime record
          // keep track to avoid changes on note while note on state
          rec_track = _selected_track;
          rec_note = AcidSequencer.is303(_selected_track) ? pot_last_note : AcidSequencer.getTrackVoiceConfig(_selected_track);
          AcidSequencer.input(rec_track, NOTE_ON, rec_note, AcidSequencer.is303(rec_track) ? NOTE_VELOCITY_303 : NOTE_VELOCITY_808);
        }

      // secondary inc/dec or pot nav action (encoder).
      // SHIFT+F1/F2 handle octave (303) / voice config (808), see octaveStep().
      } else {
        
        // 303? encoder edits the step note (0-11)
        if (AcidSequencer.is303(_selected_track)) {

          uint8_t octave = floor(AcidSequencer.getStepData(_selected_track, selected_step) / 12);
          uint8_t note = AcidSequencer.getStepData(_selected_track, selected_step) - (octave * 12);

          data = parseData(data, 0, 11, note);
          pot_last_note = data + (octave*12);
          
          if(selected_line >= 2) {
            // select step note
            AcidSequencer.setStepData(_selected_track, selected_step, pot_last_note);
          }
        // 808? encoder selects the voice
        } else {
          // select voice
          data = parseData(data, 0, VOICE_MAX_SIZE_808-1, AcidSequencer.getTrackVoice(_selected_track));
          AcidSequencer.setTrackVoice(_selected_track, data);
        }
        
      }
      
    }

    void changeRelease(int16_t data) {
      if(selected_line >= 2) {
        // preview note release for note off
        if (data == DECREMENT) {
          AcidSequencer.input(rec_track, NOTE_OFF, rec_note, AcidSequencer.is303(rec_track) ? NOTE_VELOCITY_303 : NOTE_VELOCITY_808);
        }
      }
    }
    
    // SHIFT+F1/F2 step edit: octave (303) / voice config note (808)
    void octaveStep(int8_t dir) {
      if (AcidSequencer.is303(_selected_track)) {
        uint8_t octave = floor(AcidSequencer.getStepData(_selected_track, selected_step) / 12);
        uint8_t note = AcidSequencer.getStepData(_selected_track, selected_step) - (octave * 12);
        int16_t new_octave = octave + dir;
        new_octave = new_octave < 0 ? 0 : (new_octave > 10 ? 10 : new_octave);
        pot_last_note = note + (new_octave * 12);
        AcidSequencer.setStepData(_selected_track, selected_step, pot_last_note);
      } else {
        int16_t cfg = AcidSequencer.getTrackVoiceConfig(_selected_track) + dir;
        cfg = cfg < 0 ? 0 : (cfg > 127 ? 127 : cfg);
        AcidSequencer.setTrackVoiceConfig(_selected_track, cfg);
        // send note for preview while change data
        sendNote(cfg, _track_output_setup[_selected_track].channel, _track_output_setup[_selected_track].port, NOTE_VELOCITY_808);
        sendNote(cfg, _track_output_setup[_selected_track].channel, _track_output_setup[_selected_track].port, 0);
      }
    }

    // true while the step editor grid is focused (subpage 0, steps row):
    // the rows where BM-C+encoder trims octave / voice config
    bool isStepsRowActive() {
      return uCtrl.page->getSubPage() == 0 && selected_line >= 2;
    }
    
    void function1() {
      // SHIFT+F1: previous track (SHIFT+F1/F2 = track switch; octave / voice
      // config moved to BM-C held + encoder, see bmcEncoderPrevTrack)
      if (uCtrl.page->isShiftPressed()) {
        previousTrack();
      } else if (selected_line == 1) {
        // clear track
        AcidSequencer.clearTrack(_selected_track);
      } else if (selected_line >= 2) {
        // in STEP rec mode F1 clears the current step
        if (AcidSequencer.getRecStatus() && AcidSequencer.getRecMode() == STEP) {
          AcidSequencer.rest(_selected_track, selected_step, true);
          AcidSequencer.setAccent(_selected_track, selected_step, false);
        } else {
          // 303 and 808 uses the same accent button f1
          AcidSequencer.setAccent(_selected_track, selected_step, !AcidSequencer.accentOn(_selected_track, selected_step));
        }
      }
    }

    void function2() {
      // SHIFT+F2: next track (SHIFT+F1/F2 = track switch; octave / voice
      // config moved to BM-C held + encoder, see bmcEncoderNextTrack)
      if (uCtrl.page->isShiftPressed()) {
        nextTrack();
      } else if (selected_line == 1) {
        // mute track(voice for 808)
        if (AcidSequencer.is303(_selected_track)) {
          AcidSequencer.setMute(_selected_track, !AcidSequencer.getMute(_selected_track));
          // keep mutePatternComponent updated for current mute state
          mutePatternComponent.updateCurrentMuteState(_selected_track);
        } else {
          AcidSequencer.setMute(_selected_track, AcidSequencer.getTrackVoice(_selected_track), !AcidSequencer.getMute(_selected_track, AcidSequencer.getTrackVoice(_selected_track)));
          mutePatternComponent.updateCurrentMuteState(_selected_track, AcidSequencer.getTrackVoice(_selected_track));
        }
      } else if (selected_line >= 2) {
        // in STEP rec mode F2 toggles accent on the current step
        if (AcidSequencer.getRecStatus() && AcidSequencer.getRecMode() == STEP) {
          AcidSequencer.setAccent(_selected_track, selected_step, !AcidSequencer.accentOn(_selected_track, selected_step));
        } else {
          // 303
          if (AcidSequencer.is303(_selected_track)) {
            if ((AcidSequencer.stepOn(_selected_track, selected_step-1) || AcidSequencer.tieOn(_selected_track, selected_step-1)) && !AcidSequencer.stepOn(_selected_track, selected_step) && selected_step != 0) {
              AcidSequencer.setTie(_selected_track, selected_step, !AcidSequencer.tieOn(_selected_track, selected_step));
            } else {
              AcidSequencer.setSlide(_selected_track, selected_step, !AcidSequencer.slideOn(_selected_track, selected_step));
            }
          // 808
          } else {
            AcidSequencer.setRoll(_selected_track, selected_step, !AcidSequencer.rollOn(_selected_track, selected_step));
          }
        }
      }
    }

    void selectorButton(uint8_t nunmber) {
      selected_locator = nunmber;
    }

    void stepButton(uint8_t number) {
      uint8_t step = number + ((full_size_view && selected_line != 1 ? selected_line-2 : selected_locator) * 16);
      AcidSequencer.rest(_selected_track, step, AcidSequencer.stepOn(_selected_track, step));
    }
    
} stepSequencerComponent;

// one-shot default focus for the seqr editor: land on the steps row instead of
// the locator row, so a fresh boot never sits one tap away from "clear track".
static bool _seqr_grid_defaulted = false;

// subpage 1 (rec setup) F2: jump back to the step editor
void backToEditor()
{
  uCtrl.page->setSubPage(0);
}

// BM-C held + encoder rotation on the seqr steps row (EDIT mode, swapped with
// SHIFT+F1/F2): trims the octave (303) / voice config (808). Returns true when
// the grid consumed the gesture so bmcEncoderPrevTrack/NextTrack fall back to
// track switch otherwise (browse mode, locator row, rec subpage, other pages).
bool seqrEncoderTrim(int8_t dir)
{
  if (uCtrl.page->isBrowseLock()) return false;
  if (!stepSequencerComponent.isStepsRowActive()) return false;
  stepSequencerComponent.octaveStep(dir);
  return true;
}

// zoom toggle: switches the step grid between compact (16) and full (64) view.
// Selected by tapping BM-C / rotating the encoder / F1-F2 on the editor page.
struct ViewToggle : PageComponent {

    void view() {
      const bool full = stepSequencerComponent.full_size_view;
      // col 1 -> left half, col 2 -> right half
      const uint8_t base = (col == 1) ? 1 : 14;
      uCtrl.oled->print("view", line, base + 1, selected);
      uCtrl.oled->print(full ? "64" : "16", line, base + 10, selected);
      setF1("view");
      setF2(full ? "64" : "16");
    }

    void change(int16_t data) {
      // BM-C tap / generic button / encoder rotation all toggle the zoom level
      if (data == DECREMENT || data == INCREMENT ||
          data == DECREMENT_SECONDARY || data == INCREMENT_SECONDARY) {
        stepSequencerComponent.setViewMode(!stepSequencerComponent.full_size_view);
      }
    }

    void function1() {
      stepSequencerComponent.setViewMode(!stepSequencerComponent.full_size_view);
    }

    void function2() {
      stepSequencerComponent.setViewMode(!stepSequencerComponent.full_size_view);
    }

} viewToggleComponent;

// called each cycle interaction of interface object for UI refresh
void step_sequencer_page_refresh(uint8_t subpage)
{
  uCtrl.page->component(topBarComponent, 1, 1);
  // subpage 1 installs its own page-level F1/F2; make sure that hook never
  // leaks back into the editor subpages (their component supplies F1/F2 itself).
  uCtrl.page->clearFunctionHook();

  if (subpage == 0) {
    // editor page: track structure + zoom toggle + step grid (compact/full)
    const bool full = stepSequencerComponent.full_size_view;
    // line 3. 2 grids
    uCtrl.page->component(lengthComponent, 3, 1);
    uCtrl.page->component(shiftComponent, 3, 2);
    // time signature: off(step lenght ate classic mode), 1/3(length goes to size of signature block)
    
    // add div control? 32, 16, 8
    //uCtrl.page->component(typeComponent, 4, 1);

    // sequence variation A/B
    //uCtrl.page->component(variationComponent, 4, 1);
    
    // zoom toggle: row 4 (compact) or right of the info row (full)
    uCtrl.page->component(viewToggleComponent, full ? 7 : 4, full ? 2 : 1);
    // step edit
    uCtrl.page->component(stepSequencerComponent, full ? 2 : 5, 1, true);

    // first boot entry into seqr: focus the steps row (default_selected lands
    // on the locator row first, where F1=clear track would be a single tap).
    if (!_seqr_grid_defaulted) {
      _seqr_grid_defaulted = true;
      stepSequencerComponent.selected_line = 2;
      stepSequencerComponent.selected = true;
    }
  } else if (subpage == 1) {
    uCtrl.page->component(recInputComponent, 3, 1, true);
    uCtrl.page->component(recModeComponent, 3, 2);
    if (AcidSequencer.is303(_selected_track)) {
      uCtrl.page->component(tuneComponent, 4, 1);
      uCtrl.page->component(transposeComponent, 4, 2);
    } else {
      uCtrl.page->component(voiceConfigComponent, 4, 1);
      uCtrl.page->component(rollTypeComponent, 4, 2);
    }
  }
  
}

void step_sequencer_page_digital_input(uint8_t control_id, uint16_t value, uint8_t subpage)
{  
#if defined(USE_PUSH_24) || defined(USE_PUSH_32) || defined(USE_TOUCH_32)
  // step array buttons handling
  if (value == LOW) return;
  
  // step array buttons handling?
  if (control_id >= SELECTOR_BUTTON_1 && control_id <= SELECTOR_BUTTON_8) {
    // change selector
    stepSequencerComponent.selectorButton(control_id-SELECTOR_BUTTON_1);
  }
  if (control_id >= STEP_BUTTON_1 && control_id <= STEP_BUTTON_16) {
    // select step, on/off
    stepSequencerComponent.stepButton(control_id-STEP_BUTTON_1);
  }
#endif
}

void step_sequencer_page_analog_input(uint8_t control_id, uint16_t value, uint8_t subpage)
{
  // special fixed pots for interaction like generative ones
}
