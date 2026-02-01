/*
  Implements a first-order transition table-based recreation of the raag Hamir
 */

#define CONTROL_RATE 128  // Hz, powers of 2 are most reliable
#include <Meap.h>         // MEAP library, includes all dependent libraries, including all Mozzi modules

Meap meap;                                            // creates MEAP object to handle inputs and other MEAP library functions
MIDI_CREATE_INSTANCE(HardwareSerial, Serial1, MIDI);  // defines MIDI in/out ports

// ---------- YOUR GLOBAL VARIABLES BELOW ----------
#include <tables/triangle_warm8192_int8.h>
mOscil<TRIANGLE_WARM8192_NUM_CELLS, AUDIO_RATE> osc(TRIANGLE_WARM8192_DATA);
mOscil<TRIANGLE_WARM8192_NUM_CELLS, AUDIO_RATE> osc2(TRIANGLE_WARM8192_DATA);
mOscil<TRIANGLE_WARM8192_NUM_CELLS, AUDIO_RATE> osc3(TRIANGLE_WARM8192_DATA);
mPlateReverb reverb_var(0.8, 0.2, 0.8, 0.5);
ADSR<CONTROL_RATE, AUDIO_RATE> env;
ADSR<CONTROL_RATE, AUDIO_RATE> env2;

#include "Kick_sample.h";
#include "Glitch01.h";
#include "Glitch02.h";
#include "Glitch03.h";
#include "Glitch04.h";
mSample<Kick_sample_NUM_CELLS, AUDIO_RATE, int16_t> kick_sample(Kick_sample_DATA);
mSample<Glitch01_NUM_CELLS, AUDIO_RATE, int16_t> Glitch01(Glitch01_DATA);
mSample<Glitch02_NUM_CELLS, AUDIO_RATE, int16_t> Glitch02(Glitch02_DATA);
mSample<Glitch03_NUM_CELLS, AUDIO_RATE, int16_t> Glitch03(Glitch03_DATA);
mSample<Glitch04_NUM_CELLS, AUDIO_RATE, int16_t> Glitch04(Glitch04_DATA); 
float default_freq[5];
int kick_active = 0;
int current_kick_amp = 0;

// for triggering the envelope
EventDelay note_delay;
MultiResonantFilter filter;

int sequence_rhythms[20] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
float sequence_amps[20] = { 1, 0.3, 0.2, 0.0, 1, 0.7, 0.4, 0.5, 1, 0.5, 0.8, 0.2, 1, 0.5, 0.5, 0.1, 1, 0.5, 0.6, 1 };
int sequence_amps_kick[8] = {0, 1, 0, 1, 0, 1, 0, 1}; 
float current_amp = 1.0;
int sequence_index = 0;
int sequence_index2 = 0;
int sequence_length = 16;
int sixteenth_length = 200;

#include <tables/sin8192_int8.h>

// (C + B) -> A -> output
mOperator<SIN8192_NUM_CELLS> opA(SIN8192_DATA);
mOperator<SIN8192_NUM_CELLS> opB(SIN8192_DATA);
mOperator<SIN8192_NUM_CELLS> opC(SIN8192_DATA);

#define NUM_NOTES 9
int note_pitches[] = { 60, 62, 64, 65, 66, 67, 69, 71, 72 };  // list of pitches used in each row of transition table

float note_transition[NUM_NOTES][NUM_NOTES] =  // tally of number of occurences of each note transition
  {
    { 0, 0, 2, 0, 0, 0, 0, 0, 0 },  //from C
    { 2, 0, 0, 0, 0, 0, 0, 0, 0 },  //from D
    { 0, 0, 0, 0, 5, 0, 1, 0, 0 },  //from E
    { 0, 0, 0, 0, 0, 1, 0, 0, 0 },  //from f
    { 0, 2, 0, 0, 0, 0, 2, 1, 0 },  //from f#
    { 0, 0, 2, 1, 0, 0, 1, 0, 0 },  //from G
    { 0, 0, 0, 0, 0, 4, 0, 1, 1 },  //from A
    { 0, 0, 0, 0, 0, 0, 4, 0, 1 },  //from B
    { 0, 0, 0, 0, 0, 0, 0, 2, 0 },  //from C^
  };

float note_transition_cumulative[NUM_NOTES][NUM_NOTES] =  // in setup we will convert the above transition table to cumulative distribution function
  {
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },  //from C
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },  //from D
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },  //from E
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },  //from f
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },  //from f#
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },  //from G
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },  //from A
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },  //from Bb
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },  //from C^
  };

int curr_note = 0;

// Transition table for rhythms on a measure-wide basis
// 0: q q q
// 1: h e. s
// 2: q q e. s

#define NUM_RHYTHMS 3

float rhythm_transition[3][3] = {
  { 0, 3, 1 },  // from 0: q q q
  { 3, 0, 0 },  // from 1: h e. s
  { 1, 0, 0 },  // from 2: q q e. s
};

float rhythm_cumulative[3][3] = {
  { 0, 0, 0 },
  { 0, 0, 0 },
  { 0, 0, 0 },
};

int current_rhythm;           // rhythm currently playing
int rhythm_queue[4] = { 0 };  // queue of note lengths to play (max of 4 because longest rhythm is 4 notes)
int rhythm_length;            // length of current rhythm
int rhythm_index;             // what note within current rhythm are we playing


void setup() {
  Serial.begin(115200);                      // begins Serial communication with computer
  Serial1.begin(31250, SERIAL_8N1, 43, 44);  // sets up MIDI: baud rate, serial mode, rx pin, tx pin
  startMozzi(CONTROL_RATE);                  // starts Mozzi engine with control rate defined above
  meap.begin();                              // sets up MEAP object

  // ---------- YOUR SETUP CODE BELOW ----------

  opA.setFreqRatio(1);
  opA.setTimes(1, 300, 99999999, 1000);
  opA.setADLevels(255, 200);
  opA.setGain(255);

  opB.setFreqRatio(3);
  opB.setTimes(1000, 300, 99999999, 1000);
  opB.setADLevels(255, 255);

  opC.setFreqRatio(11);
  opC.setTimes(1, 100, 1, 500);
  opC.setADLevels(255, 50);

  env.setADLevels(255, 200);  // set attack level to maximum, and sustain level slightly lower
  env.setTimes(1, 100, 0, 500);
  env2.setADLevels(100, 215);  // set attack level to maximum, and sustain level slightly lower
  env2.setTimes(1, 100, 250, 1500);

  default_freq[0] = (float)Kick_sample_SAMPLERATE / (float)Kick_sample_NUM_CELLS;
  kick_sample.setFreq(default_freq[0]);
  default_freq[1] = (float)Glitch01_SAMPLERATE / (float)Glitch01_NUM_CELLS;
  default_freq[2] = (float)Glitch02_SAMPLERATE / (float)Glitch02_NUM_CELLS;
  default_freq[3] = (float)Glitch03_SAMPLERATE / (float)Glitch03_NUM_CELLS;
  default_freq[4] = (float)Glitch04_SAMPLERATE / (float)Glitch04_NUM_CELLS;
  Glitch01.setFreq(default_freq[1]);
  Glitch02.setFreq(default_freq[2]);
  Glitch03.setFreq(default_freq[3]);
  Glitch04.setFreq(default_freq[4]);
  // ---------- CALCULATING NOTE TRANSITION TABLE ----------
  int note_sums[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };

  // CALCULATING SUMS
  for (int row = 0; row < NUM_NOTES; row++) {
    for (int col = 0; col < NUM_NOTES; col++) {
      note_sums[row] += note_transition[row][col];
    }
  }

  // NORMALIZING PDF
  for (int row = 0; row < NUM_NOTES; row++) {
    for (int col = 0; col < NUM_NOTES; col++) {
      note_transition[row][col] /= note_sums[row];
    }
  }

  // CALCULATING CUMULATIVE PDF
  for (int row = 0; row < NUM_NOTES; row++) {
    for (int col = 0; col < NUM_NOTES; col++) {  // compute cumulative probability density function
      for (int i = 0; i <= col; i++) {
        note_transition_cumulative[row][col] += note_transition[row][i];
      }
    }
  }

  // ------CALCULATING RHYTHM TRANSITION TABLE-------
  // SETTING UP PROBABILITY DENSITY FUNCTION
  int rhythm_sums[NUM_RHYTHMS] = { 0 };

  // CALCULATING SUMS
  for (int row = 0; row < NUM_RHYTHMS; row++) {
    for (int col = 0; col < NUM_RHYTHMS; col++) {
      rhythm_sums[row] += rhythm_transition[row][col];
    }
  }

  // NORMALIZING PDF
  for (int row = 0; row < NUM_RHYTHMS; row++) {
    for (int col = 0; col < NUM_RHYTHMS; col++) {
      rhythm_transition[row][col] /= rhythm_sums[row];
    }
  }

  // CALCULATING CUMULATIVE PDF
  for (int row = 0; row < NUM_RHYTHMS; row++) {
    for (int col = 0; col < NUM_RHYTHMS; col++) {  // compute cumulative probability density function
      for (int i = 0; i <= col; i++) {
        rhythm_cumulative[row][col] += rhythm_transition[row][i];
      }
    }
  }

  // initialize first rhythm
  rhythm_queue[0] = 4 * sixteenth_length;
  rhythm_queue[1] = 4 * sixteenth_length;
  rhythm_queue[2] = 4 * sixteenth_length;
  rhythm_length = 3;
  rhythm_index = 0;
  note_delay.start(rhythm_queue[0]);
  env.noteOn();
  osc.setFreq(mtof(note_pitches[curr_note]));
}


void loop() {
  audioHook();  // handles Mozzi audio generation behind the scenes
}


/** Called automatically at rate specified by CONTROL_RATE macro, most of your mode should live in here
	*/
void updateControl() {
  meap.readInputs();
  // ---------- YOUR updateControl CODE BELOW ----------
  if (note_delay.ready()) {  // silent night
    note_delay.start(sequence_rhythms[sequence_index] * sixteenth_length);
    reverb_var.setMix(map(meap.pot_vals[0], 0, 4095, 0.0, 1.0));
    int cutoff = 200;
    int resonance = map(meap.pot_vals[1], 0, 4095, 0, 255);
    filter.setCutoffFreqAndResonance(cutoff, resonance);
    opB.setGain(map(meap.pot_vals[0], 0, 4095, 0, 255));
    opC.setGain(map(meap.pot_vals[1], 0, 4095, 0, 255));

    opA.update();
    opB.update();
    opC.update(); 

    //move to next pitch
    float R = meap.frand();
    for (int i = 0; i < 9; i++) {
      if (note_transition_cumulative[curr_note][i] >= R) {
        curr_note = i;
        break;
      }
    }
    osc.setFreq(mtof(note_pitches[curr_note]));  //set frequency of sine oscillator
    osc2.setFreq(mtof(note_pitches[(curr_note + 2) % 9]));
    osc3.setFreq(mtof(note_pitches[(curr_note + 4) % 9]));
    env.noteOn();
    env2.noteOn();
    if(kick_active == 1) {
      kick_sample.start();
    }
    current_amp = sequence_amps[sequence_index];
    current_kick_amp = sequence_amps_kick[sequence_index % 8];
    sequence_index = (sequence_index + 1) % sequence_length;
  }
  env.update();
}

/** Called automatically at rate specified by AUDIO_RATE macro, for calculating samples sent to DAC, too much code in here can disrupt your output
	*/
AudioOutput_t updateAudio() {
  int64_t out_sample;
  int64_t mod_val = opB.next() + opC.next();
  if (sequence_index == 0) {
    //out_sample = (osc.next() * env.next() * current_amp) + osc2.next() * env2.next() + osc3.next() * env2.next() + opA.next(mod_val) + kick_sample.next() + Glitch01.next() + Glitch02.next() + Glitch03.next() + Glitch04.next();
    out_sample = (osc.next() * env.next() * current_amp) + osc2.next() * env2.next() + osc3.next() * env2.next() + (kick_sample.next() * current_kick_amp) + Glitch01.next() + Glitch02.next() + Glitch03.next() + opA.next(mod_val);  
  } 
  else {
    //out_sample = (osc.next() * env.next() * current_amp) + opA.next(mod_val) + kick_sample.next() + Glitch01.next() + Glitch02.next() + Glitch03.next() + Glitch04.next();
    out_sample = (osc.next() * env.next() * current_amp) + (kick_sample.next() * current_kick_amp) + reverb_var.next(Glitch01.next()) + Glitch02.next() + Glitch03.next() + opA.next(mod_val);
  }
  filter.next(out_sample);
  out_sample = filter.low();
  return StereoOutput::fromNBit(19, (out_sample * meap.volume_val) >> 12, (out_sample * meap.volume_val) >> 12);
}

/**
   * Runs whenever a touch pad is pressed or released
   *
   * int number: the number (0-7) of the pad that was pressed
   * bool pressed: true indicates pad was pressed, false indicates it was released
   */
void updateTouch(int number, bool pressed) {
  if (pressed) {  // Any pad pressed

  } else {  // Any pad released
  }
  switch (number) {
    case 0:
      if (pressed) {  // Pad 0 pressed
        Serial.println("t0 pressed ");
        sequence_index = 0;
        sequence_length = 6;
        sixteenth_length = 600;
      } else {  // Pad 0 released
        Serial.println("t0 released");
      }
      break;
    case 1:
      if (pressed) {  // Pad 1 pressed
        Serial.println("t1 pressed");
        sequence_index = 0;
        sequence_length = 8;
        sixteenth_length = 400;
      } else {  // Pad 1 released
        Serial.println("t1 released");
      }
      break;
    case 2:
      if (pressed) {  // Pad 2 pressed
        Serial.println("t2 pressed");
        sequence_index = 0;
        sequence_length = 3;
        sixteenth_length = 600;
      } else {  // Pad 2 released
        Serial.println("t2 released");
      }
      break;
    case 3:
      if (pressed) {  // Pad 3 pressed
        Serial.println("t3 pressed");
        sequence_index = 0;
        sequence_length = 10;
        sixteenth_length = 200;
      } else {  // Pad 3 released
        Serial.println("t3 released");
      }
      break;
    case 4:
      if (pressed) {  // Pad 4 pressed
        Serial.println("t4 pressed");
        Glitch01.start();
        /*opA.noteOn(60, 127);
        opB.noteOn(note_pitches[curr_note], 127);
        opC.noteOn(note_pitches[curr_note], 127); */
      } else {  // Pad 4 released
        Serial.println("t4 released");
        /*opA.noteOff();
        opB.noteOff();
        opC.noteOff();*/
      }
      break;
    case 5:
      if (pressed) {  // Pad 5 pressed
        Glitch02.start();
        Serial.println("t5 pressed");
      } else {  // Pad 5 released
        Serial.println("t5 released");
      }
      break;
    case 6:
      if (pressed) {  // Pad 6 pressed
        Glitch03.start();
        Serial.println("t6 pressed");
      } else {  // Pad 6 released
        Serial.println("t6 released");
      }
      break;
    case 7:
      if (pressed) {  // Pad 7 pressed
        /*opA.noteOn(note_pitches[curr_note], 127);
        opB.noteOn(note_pitches[curr_note], 127);
        opC.noteOn(note_pitches[curr_note], 127);*/
        Serial.println("t7 pressed");
      } else {  // Pad 7 released
       /* opA.noteOff();
        opB.noteOff();
        opC.noteOff(); */
        Serial.println("t7 released");
      }
      break;
  }
}

/**
   * Runs whenever a DIP switch is toggled
   *
   * int number: the number (0-7) of the switch that was toggled
   * bool up: true indicated switch was toggled up, false indicates switch was toggled
   */
void updateDip(int number, bool up) {
  if (up) {  // Any DIP toggled up

  } else {  //Any DIP toggled down
  }
  switch (number) {
    case 0:
      if (up) {  // DIP 0 up
        kick_active = 1;
        Serial.println("d0 up");
      } else {  // DIP 0 down
        Serial.println("d0 down");
        kick_active = 0;
      }
      break;
    case 1:
      if (up) {  // DIP 1 up
        Serial.println("d1 up");
      } else {  // DIP 1 down
        Serial.println("d1 down");
      }
      break;
    case 2:
      if (up) {  // DIP 2 up
        Serial.println("d2 up");
      } else {  // DIP 2 down
        Serial.println("d2 down");
      }
      break;
    case 3:
      if (up) {  // DIP 3 up
        Serial.println("d3 up");
      } else {  // DIP 3 down
        Serial.println("d3 down");
      }
      break;
    case 4:
      if (up) {  // DIP 4 up
        Serial.println("d4 up");
      } else {  // DIP 4 down
        Serial.println("d4 down");
      }
      break;
    case 5:
      if (up) {  // DIP 5 up
        Serial.println("d5 up");
      } else {  // DIP 5 down
        Serial.println("d5 down");
      }
      break;
    case 6:
      if (up) {  // DIP 6 up
        Serial.println("d6 up");
      } else {  // DIP 6 down
        Serial.println("d6 down");
      }
      break;
    case 7:
      if (up) {  // DIP 7 up
        Serial.println("d7 up");
      } else {  // DIP 7 down
        Serial.println("d7 down");
      }
      break;
  }
}