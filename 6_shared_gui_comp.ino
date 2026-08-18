//
// uCtrl Shared PageComponent 
// all Shared GUI components are programmed as PageComponent to be reused on different pages
//

// for a 1x grid 1x line size
// large == true ? 2x grid size
// used by a lot of simple components
extern uint8_t _pot_scheme; // defined in acidbox_engine.ino

// BM-C short press (encoder push = GENERIC_BUTTON_1 = decrementer) is routed
// to the selected component as DECREMENT (INCREMENT, GENERIC_BUTTON_2 = IO38,
// has no physical button but is guarded for completeness). On value-editing
// pages the encoder already trims values, so the push would only cause an
// accidental value bump (and, on the midi page, an unintended CC spike).
// Swallow it there. Kept alive on ptrn (pattern / mute cell toggles) and
// syst (every slot = play/pause) where the push has a real function. Note:
// BM-A/BM-B are the encoder phases, not buttons - rotation arrives as
// SECONDARY inc/dec, so value editing is unaffected.
bool isBmCPressRedundant(int16_t data)
{
  if (data != DECREMENT && data != INCREMENT) return false;
  const char * page = uCtrl.page->getPageName();
  return (strcmp(page, "seqr") == 0) ||
         (strcmp(page, "gene") == 0) ||
         (strcmp(page, "midi") == 0);
}

void genericOptionView(const char * title_char, String value, uint8_t line, uint8_t col, bool selected, bool large = false)
{
  String title(title_char);
  const uint8_t view_size = 12;
  uint8_t x=(col-1)*5, y=(line-1)*8;
  uint8_t value_col = large ? (view_size*2)-value.length()+1 : view_size-value.length();
  uCtrl.oled->display->drawBox(x+1, y, 1, 7);
  uCtrl.oled->print(title, line, col+1, selected);
  uCtrl.oled->print(value, line, col+value_col, selected);
}

struct TopBar : PageComponent {

    // http://dotmatrixtool.com/#
    // 8px by 8px, row major, little endian
    const uint8_t SUBPAGE[8] = {0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00};
    const uint8_t SUBPAGE_SELECTED[8] = {0x00, 0x00, 0x3c, 0x3c, 0x3c, 0x3c, 0x00, 0x00};
    const uint8_t PLAYING[8] = {0x00, 0x06, 0x1e, 0x7e, 0x7e, 0x1e, 0x06, 0x00};
    
    TopBar() {
      // no directly navigation thru here
      no_nav = true;
    }

    void view() {
      // short page name at left most with box over it
      // |T1| 808 |seqr|o.   |i| 120.0
      uint8_t subpage_size = uCtrl.page->getSubPageSize();
      uint8_t selected_subpage = uCtrl.page->getSubPage();

      // track number and type
      //uCtrl.oled->display->drawUTF8(2, 0, atoi(_selected_track+1)); 
      uCtrl.oled->print("T", 1, 1); 
      uCtrl.oled->print(String(_selected_track+1), 1, 2); 
      uCtrl.oled->display->drawBox(0, 0, 10, 8);
      uCtrl.oled->print(AcidSequencer.is303(_selected_track) ? "303" : "808", 1, 4); 
/*
      uCtrl.oled->display->drawBox(0, 0, 15, 8);
      //uCtrl.oled->drawBox();
      if (_selected_track < 9) {
        uCtrl.oled->print("T0", 1, 1); 
        uCtrl.oled->print(String(_selected_track+1), 1, 3); 
      } else {
        uCtrl.oled->print("T", 1, 1); 
        uCtrl.oled->print(String(_selected_track+1), 1, 2); 
      }
 */
/*
      // current pattern
      uint8_t placement = 8;
      uCtrl.oled->print("P", 1, placement);
      uCtrl.oled->display->drawBox(((placement-1)*5)-2, 0, 8, 8);
      uCtrl.oled->print("1", 1, placement+2);

      // page/subpage
      placement = 12;
      uCtrl.oled->print(uCtrl.page->getPageName(), 1, placement);
      uCtrl.oled->display->drawBox(((placement-1)*5)-2, 0, 23, 8);
      uCtrl.oled->print(String(selected_subpage+1), 1, placement+5);
*/
       
      // page/subpage 
      uCtrl.oled->print(uCtrl.page->getPageName(), 1, 9);
      uCtrl.oled->display->drawBox(39, 0, 22, 8);
      for (uint8_t i=0; i < subpage_size; i++) {
        if (i == selected_subpage) {
          uCtrl.oled->print(SUBPAGE_SELECTED, 1, i+9);
        } else {
          uCtrl.oled->print(SUBPAGE, 1, i+9);
        }
      }

      // col 16: global BROWSE/EDIT mode indicator (browse = "b", edit = "E")
      uCtrl.oled->print(uCtrl.page->isBrowseLock() ? "b" : "E", 1, 16);

      // col 17: pot scheme (A/B/C) normally; blinks "R" while recording.
      // col 18: BLE indicator.
      if (AcidSequencer.getRecStatus()) {
        uCtrl.oled->print("R", 1, 17, true);
      } else {
        const char * scheme_letter = _pot_scheme == 0 ? "-" : (_pot_scheme == 1 ? "A" : (_pot_scheme == 2 ? "B" : "C"));
        uCtrl.oled->print(scheme_letter, 1, 17);
      }
      if (_ble_midi_connected) {
        uCtrl.oled->print("B", 1, 18);
      }
      
      // bpm display and setup
      //uCtrl.oled->print(String(uClock.getTempo(), 1), 1, 21, selected);
      // NOTE: removed drawBox(88,0,8,8) which was a FILLED white box that
      // covered the play glyph / clock-source text at col 19.
      uCtrl.oled->print(String(uClock.getTempo(), 1), 1, 21);
      // playing indicator: visible while any engine is audible.
      // _jukebox_mute==true means full silence (paused F2), so no play glyph.
      // NOTE: bitmap print() uses col*8 px (col19 would be x=144 > screen),
      // so draw the 8x8 glyph directly at pixel 90,0 (same spot as "i"/"e" @col19).
      if (!_jukebox_mute) {
        uCtrl.oled->display->drawXBMP(90, 0, 8, 8, PLAYING);
      } else {
        uCtrl.oled->print(uClock.getMode() == uClock.INTERNAL_CLOCK ? "i" : "e", 1, 19);  
      }

      // top bar big line 
      uCtrl.oled->display->drawBox(0, 9, 128, 1);
    }

} topBarComponent;

struct TrackLength : PageComponent {

    void view() {
      genericOptionView("lenght", String(AcidSequencer.getTrackLength(_selected_track)), line, col, selected);
    }

    void change(int16_t data) {
      // BM-C push (DECREMENT) is redundant on value pages - encoder trims values
      if (isBmCPressRedundant(data)) return;
      //clearStackNote(_selected_track);
      data = parseData(data, 1, AcidSequencer.getTrackMaxLength(_selected_track), AcidSequencer.getTrackLength(_selected_track));
      AcidSequencer.setTrackLength(_selected_track, data);
    }
    
} lengthComponent;

struct SequenceShift : PageComponent {
  
    void view() {
      genericOptionView("shift", String(AcidSequencer.getShiftPos(_selected_track)), line, col, selected);
    }

    void change(int16_t data) {
      // BM-C push (DECREMENT) is redundant on value pages - encoder trims values
      if (isBmCPressRedundant(data)) return;
      //clearStackNote(_selected_track);
      data = parseData(data, AcidSequencer.getTrackLength(_selected_track)*-1, AcidSequencer.getTrackLength(_selected_track), AcidSequencer.getShiftPos(_selected_track));
      AcidSequencer.setShiftPos(_selected_track, data);
    }
    
} shiftComponent;

struct Transpose : PageComponent {
  
    void view() {
      genericOptionView("transpose", String(AcidSequencer.getTranspose(_selected_track)), line, col, selected);
    }

    void change(int16_t data) {
      // BM-C push (DECREMENT) is redundant on value pages - encoder trims values
      if (isBmCPressRedundant(data)) return;
      //clearStackNote(_selected_track);
      data = parseData(data, -12, 12, AcidSequencer.getTranspose(_selected_track));
      AcidSequencer.setTranspose(_selected_track, data);
    }
    
} transposeComponent;

struct RollType : PageComponent {

    uint8_t current_roll = 0;
    ROLL_TYPE rollTypes[7] = {FLAM_1, FLAM_2, FLAM_3, FLAM_4, FLAM_5, SUB_STEP_1, SUB_STEP_2};

    String options;
    void view() {
      uint8_t roll_type = rollTypes[current_roll]; //AcidSequencer.getRollType(_selected_track);
      if (roll_type <= FLAM_5) {
        options = "f"  + String(roll_type);
      } else {
        options = "s"  + String(roll_type - FLAM_5);
      }
      genericOptionView("roll", options, line, col, selected);
      // flam1, flam2, flam3, flam4, flam5, flam6. sub6, sub3, sub2?
    }

    void change(int16_t data) {
      // BM-C push (DECREMENT) is redundant on value pages - encoder trims values
      if (isBmCPressRedundant(data)) return;
      //clearStackNote(_selected_track);
      current_roll = parseData(data, 0, 6, current_roll); //AcidSequencer.getRollType(_selected_track));
      AcidSequencer.setRollType(_selected_track, rollTypes[current_roll]);
    }
    
} rollTypeComponent;

struct VoiceSelect : PageComponent {
  
    void view() {
      genericOptionView("voice", String(AcidSequencer.getTrackVoiceName(_selected_track, AcidSequencer.getTrackVoice(_selected_track))), line, col, selected);
    }

    void change(int16_t data) {
      if (isBmCPressRedundant(data)) return;
      //clearStackNote(_selected_track);
      // create a getter for track voice size
      data = parseData(data, 0, VOICE_MAX_SIZE_808-1, AcidSequencer.getTrackVoice(_selected_track));
      AcidSequencer.setTrackVoice(_selected_track, data);
    }
    
} voiceSelectComponent;

struct VoiceConfig : PageComponent {
  
    void view() {
      genericOptionView("note", String(AcidSequencer.getNoteString(AcidSequencer.getTrackVoiceConfig(_selected_track))), line, col, selected);
    }

    void change(int16_t data) {
      // BM-C push (DECREMENT) is redundant on value pages - encoder trims values
      if (isBmCPressRedundant(data)) return;
      //clearStackNote(_selected_track);
      data = parseData(data, 0, 127, AcidSequencer.getTrackVoiceConfig(_selected_track));
      AcidSequencer.setTrackVoiceConfig(_selected_track, data);
      // send note for preview while change data
      sendNote(data, _track_output_setup[_selected_track].channel, _track_output_setup[_selected_track].port, NOTE_VELOCITY_808);
      sendNote(data, _track_output_setup[_selected_track].channel, _track_output_setup[_selected_track].port, 0);
    }
    
} voiceConfigComponent;

struct TrackTune : PageComponent {
  
    void view() {
      genericOptionView("tune", AcidSequencer.getTune(_selected_track) == 0 ? String("off") : String(AcidSequencer.getNoteString(AcidSequencer.getTune(_selected_track)-1)), line, col, selected);
    }

    void change(int16_t data) {
      // BM-C push (DECREMENT) is redundant on value pages - encoder trims values
      if (isBmCPressRedundant(data)) return;
      // 0 = harmonizer off
      // 1 = C..., 12 = B
      //clearStackNote(_selected_track);
      data = parseData(data, 0, 12, AcidSequencer.getTune(_selected_track));
      AcidSequencer.setTune(_selected_track, data);
    }
    
} tuneComponent;

// used by page module for themed function button display
void functionDrawCallback(const char * f1, const char * f2, uint8_t f1_state, uint8_t f2_state)
{
  // menu action
  uCtrl.oled->print(f1, 8, 1+((14-strlen(f1))/2)); 
  uCtrl.oled->print(f2, 8, 14+((14-strlen(f2))/2)); 
  // state variation
  if (f1_state == 1) {
    uCtrl.oled->display->drawBox(0, 57, 63, 7);
  }
  if (f2_state == 1) {
    uCtrl.oled->display->drawBox(64, 57, 64, 7);
  }
  // horizontal line
  uCtrl.oled->display->drawBox(0, 56, 128, 1);
  // vertical separator
  //uCtrl.oled->display->drawBox(64, 59, 1, 5);
}