#ifndef __CONTROLLER_H
#define __CONTROLLER_H

#include <cctype>
#include <new>

#include "Dac.h"
#include "Global.h"
#include "Lcd.h"
#include "fatfs.h"
#include "main.h"
#include "sdmmc.h"
#include "stm32h7xx_hal.h"
#include "string.h"

// clang-format off

/* Memory Allocation In D1 Ram ----------------------------------- */

extern uint32_t i2s_rxBuffer[I2S_TOTAL_BUFFER_SIZE];
extern uint32_t i2s_txBuffer[I2S_TOTAL_BUFFER_SIZE];

/* Memory Allocation In D3 Ram ----------------------------------- */

extern __attribute__((section(".RAM_D3"))) uint8_t i2c3_rxData[2];
extern __attribute__((section(".RAM_D3"))) uint8_t i2c3_txData[2];
extern __attribute__((section(".RAM_D3"))) uint8_t i2c4_rxData[2];
extern __attribute__((section(".RAM_D3"))) uint8_t i2c4_txData[2];

/* Sync And Midi Buffers ----------------------------------------- */

extern "C" uint8_t midiRxData;
extern "C" volatile uint8_t i2c3StormFlag;                             // custom: I2C3 interrupt storm caught

/* Peripheral Handles -------------------------------------------- */

extern "C" UART_HandleTypeDef huart1;                                   // Midi-rx
extern "C" UART_HandleTypeDef huart6;                                   // Midi-tx

/* Timer Handles ------------------------------------------------- */

extern "C" TIM_HandleTypeDef htim4;                                     // Midi clock timer
extern "C" TIM_HandleTypeDef htim5;                                     // Transition timer
extern "C" TIM_HandleTypeDef htim6;                                     // System preset timer
extern "C" TIM_HandleTypeDef htim7;                                     // Encoder preset timer
extern "C" TIM_HandleTypeDef htim8;                                     // Eq timer
extern "C" TIM_HandleTypeDef htim12;                                    // Up long press timer
extern "C" TIM_HandleTypeDef htim13;                                    // Down long press timer
extern "C" TIM_HandleTypeDef htim14;                                    // Key long press timer
extern "C" TIM_HandleTypeDef htim15;                                    // Play timer
extern "C" TIM_HandleTypeDef htim16;                                    // Text timer
extern "C" TIM_HandleTypeDef htim17;                                    // Sd check timer
extern "C" TIM_HandleTypeDef htim23;                                    // Beat sync timer
extern "C" TIM_HandleTypeDef htim24;                                    // Limit alert timer

extern "C" {
extern volatile uint16_t gMainStep;
extern volatile uint16_t gLastKey;
}

class Controller {
   private:
    /* Core System Modules --------------------------------------- */

    Io io;                                                              // Hardware I/O abstraction (Sync, MIDI etc.)
    Mixer mixer;                                                        // Master mixer for volume and routing
    Rhythm rhythm;                                                      // Rhythm configuration (BPM, Time Signature)
    Metronome metronome;                                                // Metronome timing and sound generator
    Lpf lpf[kLpfLibrarySize];                                           // Master Low-Pass Filters for anti-aliasing/tone
    Eq eq;                                                              // Global Equalizer
    Filter filter[kFilterLibrarySize];                                  // Multimode filters for instrument layers
    Effect effect[kEffectLibrarySize];                                  // Multi-effects (Delay, Chorus, etc.)
    Reverb reverb;                                                      // Global Reverb engine

    /* Preset Data Buffers --------------------------------------- */

    char dataSystemPreset[kSystemPresetDataSize];                       // Buffer for global system settings
    char dataEncoderGlobalPreset[kEncoderGlobalPresetDataSize];         // Shared encoder mappings
    char dataEncoderLocalPreset[kEncoderLocalPresetDataSize];           // Context-specific encoder values

    /* Libraries & Data Structures ------------------------------- */

    Lfo lfoLibrary[kLfoLibrarySize];                                    // Collection of all LFO configurations
    Layer layerLibrary[kLayerLibrarySize];                              // Collection of all instrument layers (Drum kits/Synths)

    /* Clipboard / Buffered Operations --------------------------- */

    LfoCopy lfoCopy;                                                    // Temporary storage for LFO copy/paste
    LayerInstCopy layerInstCopy;                                        // Temporary storage for Instrument settings
    LayerSongCopy layerSongCopy;                                        // Temporary storage for Sequencer patterns

    /* Real-Time Playback Data ----------------------------------- */

    MetroPlayData metroPlayData;                                        // Current state of metronome playback
    LfoPlayData lfoPlayData[10];                                        // Real-time phase/value for active LFOs
    LayerPlayData layerPlayData[20];   // custom: 0-9 each lane's voice, 10-19 its second voice (stacked hits)
    uint8_t playVoice = 0;             // custom: 1 = the next trigger goes to the lane's second voice
                                    // Sample playback state for instrument layers

    SampleSector sampleSectorLibrary[kSampleSectorLibrarySize];         // SD Card sample indexing
    uint8_t sdReadFailCount = 0;                                        // Consecutive sample-load read failures; triggers SD remount at 3

    volatile uint32_t i2sOvrCount = 0;                                  // I2S3 rx overruns; nonzero means word alignment may have shifted
    volatile uint32_t i2sUdrCount = 0;                                  // I2S3 tx underruns; nonzero means the audio isr missed its deadline

    /* Audio Buffers (I2s Block Processing) ---------------------- */

    float audioReceive[I2S_BLOCK_SIZE];                                 // Incoming audio from Line-In
    float audioReceiveL[I2S_BLOCK_SIZE] = {0};                          // custom: Line In in stereo (monitoring, DRY STEREO)
    float audioReceiveR[I2S_BLOCK_SIZE] = {0};
    float audioMetronome[I2S_BLOCK_SIZE];                               // Metronome click buffer
    bool spOn[kLayerLibrarySize] = {false};                             // custom: SP-1200 character this block
    float audioLayer[kLayerLibrarySize][I2S_BLOCK_SIZE];                // Individual layer audio buffers

    float audioEq[I2S_BLOCK_SIZE];                                      // Post-EQ audio buffer
    float audioFilter[kFilterLibrarySize][I2S_BLOCK_SIZE];              // Post-Filter audio buffers
    float audioEffect[kEffectLibrarySize][I2S_BLOCK_SIZE];              // Post-Effect audio buffers
    float audioReverb_L[I2S_BLOCK_SIZE];                                // Reverb Left channel
    float audioReverb_R[I2S_BLOCK_SIZE];                                // Reverb Right channel
    float audioSend_L[I2S_BLOCK_SIZE];                                  // Final Master Left buffer
    float audioSend_R[I2S_BLOCK_SIZE];                                  // Final Master Right buffer
    float audioPeak_L;                                                  // Peak meter value for Left channel
    float audioPeak_R;                                                  // Peak meter value for Right channel

    /* Navigation & Selection State ------------------------------ */

    int8_t selectedLayerNum;                                            // Currently focused instrument layer
    int8_t selectedBeatNum;                                             // Currently focused sequencer step
    int8_t selectedLfoNum;                                              // Currently focused LFO
    uint8_t activeEncoderBank;                                          // Current mapping for rotary encoders
    uint8_t activeSongBank;                                             // Currently playing pattern bank
    uint8_t targetSongBank;                                             // Bank queued for next transition

    bool bankShiftFlag;                                                 // Indicates bank switch is pending
    bool bankActionFlag;                                                // Trigger for bank transition logic

    /* Menu & UI State ------------------------------------------- */

    Menu menu;                                                          // Current active menu
    Menu preMenu;                                                       // Previous menu for "Back" functionality
    int8_t menuTab;                                                     // Current horizontal tab index
    int8_t preMenuTab;                                                  // Previous tab index

    /* Pattern Recording Presets --------------------------------- */

    int8_t preBeatFillType;                                             
    int8_t preBeatFillPattern;
    int8_t preBeatFillTime;
    int8_t preBeatFillLevel;

    /* Sd Card & Filesystem -------------------------------------- */

    bool sdInsertCheck;                                                 // Hardware detection of SD card presence
    bool loadAction;                                                    // Flag to trigger file loading
    bool saveAction;                                                    // Flag to trigger file saving
    uint16_t fileLibrarySize;                                           // Total projects found on SD
    uint16_t drumkitLibrarySize;                                        // Total drum kits found on SD
    uint16_t instLibrarySize;                                           // Total instruments found on SD
    uint16_t sampleLibrarySize[kInstLibraryMaxSize];                    // Sample count per instrument folder
    uint32_t totalSampleLibrarySize;

    /* Sequencer Timing & Intervals ------------------------------ */

    uint16_t songInterval;                                              // Total samples in the full loop
    uint16_t barInterval;                                               // Total samples in one bar
    uint16_t measureInterval;                                           // Total samples in one measure (beat)
    uint16_t playInterval;                                              // Current sample position in the loop
    uint16_t stopInterval;                                              // Target position for planned stop
    uint16_t resetInterval;                                             // Target position for planned reset

    bool stopFlag;                                                      // Request to stop transport on next boundary
    bool resetFlag;                                                     // Request to reset transport on next boundary

    /* Alerts & Overlays ----------------------------------------- */

    bool alertFlag;                                                     // True if a confirmation dialog is active
    AlertType alertType;                                                // Type of alert (Save?, Overwrite?, etc.)

    /* UI Icons -------------------------------------------------- */

    Icon resetIcon;
    Icon playIcon;
    Icon stopIcon;
    Icon recordIcon;
    bool resetPlayFlag;

    FileStatus fileStatus;                                              // Current operation status of project files
    FileStatus drumkitStatus;                                           // Current operation status of drum kits

    TriggerMode triggerMode;                                            // Quantization setting
    bool playActive;                                                    // Transport status: Playing
    bool recordActive;                                                  // Transport status: Recording
    uint8_t precountPendingVel[kLayerLibrarySize] = {16, 16, 16, 16, 16, 16, 16, 16, 16, 16};   // custom: their velocity
    int8_t pitchPendingPad = -1;                                        // custom: Notes / LEVELS pad played during precount
    int8_t pitchPendingNote = 0;
    uint8_t pitchPendingVel = 16;
    bool precountPendingBeat[kLayerLibrarySize];                        // Layer hits during precount, committed to interval 0 when playback starts
    bool playArmed;                                                     // Slave mode: waiting for master START to play
    bool recordArmed;                                                   // Slave mode: waiting for master START to record
    bool ignoreNextMidiStopAfterSpecialCmd;

    uint32_t playTimerPeriod;                                           // Calculated period for hardware Play Timer
    uint32_t swingTimerPeriod;                                          // Period currently loaded into TIM15 (straight or swung)
    float playPeriodExact = 0.0f;                                       // custom: drift fix - exact sequencer tick (us)
    float playPeriodAcc = 0.0f;                                         // fraction carried to the next tick
    float midiPeriodExact = 0.0f;                                       // exact MIDI clock pulse (us)
    float midiPeriodAcc = 0.0f;
    uint32_t midiPeriodLive = 0;                                        // pulse length now in TIM4
    PageView page = PAGE_NONE;                                          // Custom full-screen page currently shown
    bool pageDirty = false;                                             // Page needs a redraw
    bool pageFullRedraw = false;                                        // Next draw clears and draws static parts
    uint32_t pageLastDrawTick = 0;                                      // Rate limit for page redraws
    uint32_t measureTimerPeriod;                                        // Calculated period for hardware Measure Pulse

    uint32_t midiClockPeriod;                                           // Calculated period for Midi Clock Timer

    /* UI Visuals ------------------------------------------------ */

    uint16_t playX;                                                     // Horizontal pixel position of the playhead
    float playXRatio;                                                   // Normalized 0.0-1.0 position of the playhead
    RGB16Color playColor;                                               // Color of the UI playhead

    /* Action Flags (Handled In Update Loop) --------------------- */   // Logic: 'KeyFlag' detects button hold; 'ActionFlag' executes the logic

    bool lfoCopyKeyFlag, lfoCopyActionFlag;
    bool lfoPasteKeyFlag, lfoPasteActionFlag;
    bool lfoResetKeyFlag, lfoResetActionFlag;
    bool layerInstCopyKeyFlag, layerInstCopyActionFlag;
    bool layerInstPasteKeyFlag, layerInstPasteActionFlag;
    bool layerInstResetKeyFlag, layerInstResetActionFlag;
    bool layerSongCopyKeyFlag, layerSongCopyActionFlag;
    bool layerSongPasteKeyFlag, layerSongPasteActionFlag;
    bool layerSongResetKeyFlag, layerSongResetActionFlag;

    bool layerBeatKeyFlag;
    bool layerFillCopyKeyFlag;
    bool layerFillPasteKeyFlag;

    bool rhythmUnlockKeyFlag, rhythmUnlockActionFlag;
    bool rhythmLockKeyFlag, rhythmLockActionFlag;

    /* Mixer & Amplifier Flags ----------------------------------- */

    bool masterUnmuteKeyFlag, masterUnmuteActionFlag;
    bool masterMuteKeyFlag, masterMuteActionFlag;
    bool hpMuteKeyFlag, hpMuteActionFlag;
    bool hpUnmuteKeyFlag, hpUnmuteActionFlag;
    bool loMuteKeyFlag, loMuteActionFlag;
    bool loUnmuteKeyFlag, loUnmuteActionFlag;
    bool liMuteKeyFlag, liMuteActionFlag;
    bool liUnmuteKeyFlag, liUnmuteActionFlag;

    /* Ui & Notification Flags ----------------------------------- */

    bool textCopyFlag, textPasteFlag, textClearFlag, textArmedFlag;
    bool limitAlertShowFlag, limitAlertClearFlag, limitAlertActive;
    bool limitLayerFlag[kLayerLibrarySize];

    bool systemPresetSaveFlag, systemPresetSaveActive;
    bool encoderPresetSaveFlag, encoderPresetSaveActive;

    FillCopyData fillCopy;              

    int8_t fileMenuCounter;           
    int8_t drumkitMenuCounter;

    /* Transition & Animation Flags ------------------------------ */

    uint8_t transitionShowFlag;
    bool transitionClearFlag;
    bool transitionShowMenu, transitionClearMenu;
    bool transitionShowEncoder[kEncoderSize], transitionClearEncoder[kEncoderSize];

    uint8_t layerBeatKeyStage;                                        

    /* Input Engine Status --------------------------------------- */

    bool keyboardActive;                                                // Gate for processing button presses
    bool encoderActive;                                                 // Gate for processing rotary rotations
    bool encoderFastMode;                                               // High-speed increment modifier
    bool encoderSlowMode;                                               // Fine-tuning increment modifier
    bool upDownKeyLongActive;                                           // Enables long-press repeat behavior

    /* Led Output State ------------------------------------------ */

    bool ledEqPlayMode;                                                 // LED bars act as visualizer
    bool ledLayerPlayMode;                                              // LED pads act as beat indicators
    bool ledEqReadFlag[2], ledEqDrawFlag[2];                            // Peak data exchange flags
    float ledEqReadData[2];                                             // Raw peak values from DSP
    uint16_t ledEqDrawData[2];                                          // Calculated bitmask for I2C LED expanders
    bool ledLayerSelectFlag;                                            // Highlight selected layer on pads
    uint16_t ledLayerSelectData;
    bool ledLayerPlayFlag;                                              // Flash current layer trigger
    uint16_t ledLayerPlayData;

    float ledEqCurrentLevel[2];                                         // Internal smoothing for LED meters
    uint16_t ledEqLastSentData[2];                                      // Previous I2C value (to avoid redundant writes)
    uint8_t ledEqPriorityChannel;                                       // Used for multi-meter balancing

    /* Miscellaneous --------------------------------------------- */

    bool animation;                                                     // Toggle for UI animations
    bool textShow;                                                      // Toggle for descriptive text overlays
    bool sampleFadeOut;                                                 // Triggers volume ramp down on stop
    uint16_t counterA = 0;                                              // General purpose debug counters
    uint16_t counterB = 0;

   public:
    /* Lifecycle ------------------------------------------------- */

    Controller();                                                       // Constructor: Initializes internal variables to zero/default
    ~Controller();                                                      // Destructor: Handles cleanup of dynamic memory or peripherals

    /* Hardware Peripherals -------------------------------------- */

    Lcd lcd;                                                            // Main graphical display controller
    Dac dac;                                                            // High-fidelity audio output interface
    Sd  sd;                                                             // SD card filesystem manager

    /* Input Hardware -------------------------------------------- */

    Keyboard keyboard;                                                  // Button matrix handler (Layers, Left, Right keypads)

    Encoder encoder[kEncoderSize];                                      // Physical rotary encoder instances
    EncoderFunc encoderGlobalFunction[kEncoderBankSize][kEncoderSize] = {};

    uint16_t encCounter;                                                // Global counter for tracking aggregate encoder activity

    /* Visual Output Hardware ------------------------------------ */

    Led ledEqLeft;                                                      // Left-channel LED VU/EQ meter
    Led ledEqRight;                                                     // Right-channel LED VU/EQ meter
    Led ledLayer;                                                       // Multi-color performance pad indicators

    /* State Accessors (Getters) --------------------------------- */

    Io     getIo()    { return io; }                                    // Get MIDI/Sync state
    Mixer  getMixer() { return mixer; }                                 // Get Master audio levels
    Menu   getMenu()  { return menu; }                                  // Get currently active UI screen

    TestMode testMode;                                                  // Current hardware diagnostic sub-mode

    /* Main Functions -------------------------------------------- */

    void initialize();
    void update();
    void faultScreen(const uint32_t* frame_, uint32_t excReturn_, bool stuck_);   // custom: crash / stuck screen
    void test();

    /* Preset Functions ------------------------------------------ */

    void loadSystemPreset();
    void saveSystemPreset();

    void loadEncoderPreset();
    void saveEncoderPreset();

    /* Sync Functions -------------------------------------------- */

    bool enqueueMidiTx(const uint8_t* data, uint8_t len);
    void serviceMidiTx();
    void receiveMidiCommand();

    /* Song Functions -------------------------------------------- */

    void calculateSongInterval();
    uint16_t calculateTriggerInterval();
    void adjustMeasureBarTiming();
    void updatePlayTimerPeriod();
    void swing_updateTimerPeriod();

    /* Keyboard Functions ---------------------------------------- */

    void keyboard_initialize();
    void keyboard_read();
    void keyboard_action();
    void keyboard_test();

    void keyboard_enable();
    void keyboard_disable();

    void keyboard_upLong();
    void keyboard_downLong();

    void keyboard_resetI2C();

    /* Encoder Functions ----------------------------------------- */

    void encoder_initialize();
    void encoder_read();
    void encoder_action();
    void encoder_update();
    void encoder_test();

    void encoder_enable();
    void encoder_disable();

    void encoder_selectBank(uint8_t bankNum_);
    void encoder_setGlobalFunction(uint8_t bankNum_, uint8_t encoderNum_, EncoderFunc function_);

    void encoder_incValue(uint8_t encoderNum_);
    void encoder_decValue(uint8_t encoderNum_);

    /* Led Functions --------------------------------------------- */

    void led_initialize(bool animate_);
    void led_action();

    /* Timer Functions ------------------------------------------- */

    void startMidiClockTimer() { HAL_TIM_Base_Start_IT(&htim4); }
    void stopMidiClockTimer() { HAL_TIM_Base_Stop_IT(&htim4); }
    void startTransitionTimer() { HAL_TIM_Base_Start_IT(&htim5); }
    void stopTransitionTimer() {
        HAL_TIM_Base_Stop_IT(&htim5);
        __HAL_TIM_SET_COUNTER(&htim5, 0);
    }
    void startSystemPresetTimer() { HAL_TIM_Base_Start_IT(&htim6); }
    void stopSystemPresetTimer() {
        HAL_TIM_Base_Stop_IT(&htim6);
        __HAL_TIM_SET_COUNTER(&htim6, 0);
    }
    void startEncoderPresetTimer() { HAL_TIM_Base_Start_IT(&htim7); }
    void stopEncoderPresetTimer() {
        HAL_TIM_Base_Stop_IT(&htim7);
        __HAL_TIM_SET_COUNTER(&htim7, 0);
    }
    void startEqTimer() { HAL_TIM_Base_Start_IT(&htim8); }
    void stopEqTimer() {
        HAL_TIM_Base_Stop_IT(&htim8);
        __HAL_TIM_SET_COUNTER(&htim8, 0);
    }
    void startUpKeyTimer() { HAL_TIM_Base_Start_IT(&htim12); }
    void stopUpKeyTimer() {
        HAL_TIM_Base_Stop_IT(&htim12);
        __HAL_TIM_SET_COUNTER(&htim12, 0);
    }
    void startDownKeyTimer() { HAL_TIM_Base_Start_IT(&htim13); }
    void stopDownKeyTimer() {
        HAL_TIM_Base_Stop_IT(&htim13);
        __HAL_TIM_SET_COUNTER(&htim13, 0);
    }
    void startLongKeyTimer() { HAL_TIM_Base_Start_IT(&htim14); }
    void stopLongKeyTimer() {
        HAL_TIM_Base_Stop_IT(&htim14);
        __HAL_TIM_SET_COUNTER(&htim14, 0);
    }
    void startPlayTimer() { HAL_TIM_Base_Start_IT(&htim15); }
    void stopPlayTimer() { HAL_TIM_Base_Stop_IT(&htim15); }
    void startTextTimer() { HAL_TIM_Base_Start_IT(&htim16); }
    void stopTextTimer() {
        HAL_TIM_Base_Stop_IT(&htim16);
        __HAL_TIM_SET_COUNTER(&htim16, 0);
    }
    void startSdTimer() { HAL_TIM_Base_Start_IT(&htim17); }
    void stopSdTimer() {
        HAL_TIM_Base_Stop_IT(&htim17);
        __HAL_TIM_SET_COUNTER(&htim17, 0);
    }
    void startBeatSyncTimer() { HAL_TIM_Base_Start_IT(&htim23); }
    void stopBeatSyncTimer() {
        HAL_TIM_Base_Stop_IT(&htim23);
        __HAL_TIM_SET_COUNTER(&htim23, 0);
    }
    void startLimitAlertTimer() { HAL_TIM_Base_Start_IT(&htim24); }
    void stopLimitAlertTimer() {
        HAL_TIM_Base_Stop_IT(&htim24);
        __HAL_TIM_SET_COUNTER(&htim24, 0);
    }

    /* Dac Functions --------------------------------------------- */

    void dac_initialize();

    /* Sd Functions ---------------------------------------------- */

    SdResult sd_initialize();
    SdResult sd_reinitialize();
    SdResult sd_detect();
    SdResult sd_mount();
    SdResult sd_unmount();
    SdResult sd_getLabel();
    SdResult sd_setLabel();
    SdResult sd_getSpace();
    SdResult sd_checkFileExist(const char* fileAddress);
    SdResult sd_checkFolderExist(const char* folderAddress);
    SdResult sd_loadImage(char* fileAddress, uint32_t paletteAddress, uint32_t dataAddress, uint16_t paletteSize, uint16_t width, uint16_t height, RGBMode mode);
    bool sd_showPreviews();
    void theme_applyToImages();
    void page_open(PageView page_);
    void page_close();
    void page_toggle(PageView page_);
    void lfo_toggleTarget(uint8_t layerNum_);
    void preview_schedule(uint8_t layerNum_);
    void lcd_drawProjectName();
    int8_t pitch_padNote(uint8_t pad_);
    int8_t eq_matchPreset();
    void eq_stepPreset(int8_t step_);
    void fileKnob(bool kit_, uint8_t tab_, int8_t step_);
    void pitch_knob(uint8_t which_, int8_t step_);
    void pitch_pad(uint8_t pad_);
    void pitch_release(uint8_t pad_);
    void voice_release(uint8_t layer_);
    void gate_tick();
    void lcd_drawIo_PitchData();
    void page_drawPitch();
    void pitch_saveNotes(uint8_t fileNum_);
    void pitch_loadNotes(uint8_t fileNum_);
    void pitch_deleteNotes(uint8_t fileNum_);
    float noteRepeat_step();
    void noteRepeat_tick();
    void noteRepeat_stopped();
    void seq_copy();
    void seq_paste();
    void song_knob(uint8_t which_, int8_t step_);
    void song_pad(uint8_t layerNum_);
    void song_toggle();
    void song_startFromTop();
    void page_drawSong();
    void lcd_drawSongKnobs();
    void song_drawCounter(bool force_);
    char songCounterText[32] = "";
    uint32_t songCounterTick = 0;
    void pitch_buildStrip();
    void pitch_drawStripColumn(uint16_t c_);
    void pitch_drawStrip();
    void pitch_drawCounter();
    void pitch_update();
    void layerSong_noteKnob(int8_t step_);
    void layerSong_gateKnob(int8_t step_);
    void layerSong_bankKnob(int8_t step_);
    void layerSong_fitKnob(int8_t step_);   // custom: HITS knob 4
    void layerSong_recordBeat(uint8_t layerNum_, uint8_t bankTab_, uint16_t interval_, uint8_t fillType_, uint8_t fillPattern_, uint8_t fillTime_, uint8_t fillLevel_, bool selected_);   // custom: live hit, replaces one at the same spot   // custom: pad bank of the selected hit
    void lcd_drawLayerSong_NoteGateData(uint8_t layerNum_);
    uint8_t vel_pad();
    float vel_gain(uint8_t v_) const { return kVelGain[(v_ >= 1 && v_ <= 16) ? v_ : 16]; }
    void page_drawLevels();
    uint8_t levels_padVel(uint8_t pad_);
    void rhythm_stepSwingGrid(bool up_);
    int8_t noteRepeat_pitchPad();
    void noteRepeat_pitchHit(int8_t pad_, bool record_, uint16_t at_);
    // custom: extra reverbs, CPU meter, routing page
    void reverb_setType(uint8_t type_);
    void reverb_stepTypeKnob(bool up_);
    void reverb_configurePlus();
    void processAudioReverbWet(float in_, float& wetL_, float& wetR_);
    void page_drawRoute();
    void route_shift(bool later_);
    void route_pad(uint8_t layerNum_);
    void route_setEntry(uint8_t layerNum_, uint8_t entry_);
    void page_drawCpu(uint16_t x_, uint16_t y_);
    void route_setMode(uint8_t mode_);
    void route_knob(uint8_t slot_, int8_t step_);
    void lcd_drawRoute_Data(uint8_t slot_);
    uint8_t route_laneDest(uint8_t layerNum_);
    MixerInMode route_laneCode(uint8_t layerNum_);
    void sd_encodeProject(uint8_t* data);
    uint32_t project_hash();
    void project_markSaved();
    void project_checkDirty();
    void sample_setEnv(uint8_t which_, int16_t value_);
    void page_drawSample();
    void page_drawSampleKnobs();
    void page_restoreInstMenu();
    void page_drawMain();
    void page_drawPunchMeter(uint8_t effectNum_);
    uint8_t effect_stepType(uint8_t type_, int8_t step_);
    void main_update();
    void main_buildLane(uint8_t lane_);
    void main_renderColumn(uint16_t col_, uint16_t row0_ = 0, uint16_t rows_ = kMainHeight);
    void main_drawStripColumn(uint16_t col_);
    void main_drawLabels(uint8_t lane_);
    void main_drawTransport();
    void main_drawStrip();     // custom
    void main_stripTick();     // custom: the strip on every page
    uint32_t stripSig = 0;     // custom: hits / window signature for main_stripTick
    uint32_t main_laneKey(uint8_t lane_);
    void page_close(bool toStock_);
    uint16_t groove_swingDelay(uint8_t layerNum_, uint16_t interval_);
    uint16_t groove_unswing(uint8_t layerNum_, uint16_t interval_);
    void groove_setDrumSwing(uint8_t layerNum_, int16_t value_);
    void groove_timingCorrect(uint8_t layerNum_);
    void groove_knob(bool drumSwing_, int8_t step_);
    void groove_shift(uint8_t layerNum_, bool later_, bool big_);
    void page_drawGroove();
    void lcd_drawRhythm_GrooveData();
    void lcd_drawMenuLabel(Menu menu_, int16_t num_);
    uint32_t undo_slotAddress(uint8_t pos_);
    void undo_save(uint8_t pos_);
    bool undo_slotEqualsLive(uint8_t pos_);
    void undo_load(uint8_t pos_);
    void undo_reset();
    void undo_checkpoint(UndoKind kind_);
    void undo_undo();
    void undo_redo();
    void undo_cancelShiftActions();
    void undo_showText(const char* text_);
    void tap_tempo();                                                   // custom: ADD + RHYTHM taps the tempo
    // custom: sampling from Line In onto the selected drum (Sample page, REC key)
    void sampling_key();                                                // REC on the Sample page: arm / cancel / stop
    void sampling_put(float x_);                                        // audio interrupt: one Line In sample
    void sampling_update();                                             // main loop: meter, save when done
    void sampling_drawPanel(bool full_);
    bool sampling_save();
    bool sampling_writeWav(const char* path_, const int16_t* src_, uint32_t n_, float gain_, const uint32_t* cues_ = nullptr, uint8_t nCues_ = 0);
    int16_t sampling_libAdd(const char* fileName_);                     // adds to RECORDED, returns the instrument (or -1)
    // custom: Chop page (slice a take onto pads)
    void chop_begin(const char* base_, uint8_t firstPad_);
    bool chop_loadLayer(uint8_t layerNum_);
    bool chop_loadFile(const char* path_, uint32_t sRate, uint16_t nch_, uint16_t bits_, uint32_t dataStart_, uint32_t dataSize_, uint8_t layerNum_, const char* base_);   // custom
    // custom: RE-CHOP (editable chops)
    bool chopRe = false;
    uint8_t chopReLayer = 0;
    void chop_writeInfo(const char* wavPath_, uint32_t start_, uint32_t end_);
    bool chop_reOpen(uint8_t layerNum_);
    void chop_reApply();
    bool chop_key(uint8_t key_);
    void chop_pad(uint8_t pad_);
    void chop_knob(uint8_t which_, int8_t step_);
    void chop_auto();
    void chop_equal();
    void chop_paste();
    void chop_view(uint32_t& start_, uint32_t& len_);
    uint32_t chop_sliceEnd(uint8_t i_);
    void page_drawChop();
    void lcd_drawChopKnobs(bool full_);
    void chop_drawColumn(uint16_t c_, uint32_t vs_, uint32_t vl_);
    void chop_drawTags(uint32_t vs_, uint32_t vl_);
    void chop_updateHead();
    int16_t chopHeadCol = -1;
    bool chopActive = false;
    uint32_t chopLen = 0;                                               // samples in the take
    uint32_t chopEnd = 0;                                               // end of the last slice
    uint32_t chopMark[kChopMaxSlices] = {0};                            // slice starts (sorted)
    uint8_t chopVZoom = 0;   // custom: Chop page HEIGHT (vertical zoom, 1 << n)
    bool chopSeam = false;   // custom: Chop page LOOP SEAM view
    uint8_t chopN = 1, chopSel = 0, chopZoom = 0, chopFirstPad = 0, chopAutoSens = 0, chopEqualIdx = 0;
    float chopGain = 1.0f, chopPeak = 1.0f;
    char chopBase[24] = "";
    char chopStem[24] = "";                                             // file name stem once the first slice is saved
    int8_t chopPadOf[kChopMaxSlices];                                   // pad each slice was put on (-1: none)
    int16_t chopSavedIdx[kChopMaxSlices];                               // its entry in the RECORDED list (-1: not saved)
    uint8_t chopGroup = 0;                                              // mute group the slices of this take share
    bool chop_putSlice(uint8_t i_, uint8_t pad_);
    void chop_truncate();
    bool chopFromTake = false;                                          // the take is our own recording (its file may be rewritten)
    char chopTakePath[64] = "";
    uint8_t chopTakeLayer = 0;
    void choke(uint8_t layerNum_);                                      // custom: mute groups
    // custom: POLY ring-out voices (see kPolyTails)
    // (the voices themselves: polyTail in Controller.cpp, in D2 RAM)
    uint8_t polyTailLayer[kPolyTails] = {0};
    uint32_t polyTailAge[kPolyTails] = {0};
    uint32_t polyAge = 0;
    int8_t playBankTag = -1;                                            // custom: bank of the hit layer_playBank is playing (-1: the live one)
    uint8_t playNoteTag = 0;                                            // Notes pad (1-10) starting the hit being played, 0: none
    void poly_toTail(uint8_t layer_, uint8_t newBank_);
    void poly_cut(uint8_t layer_, uint8_t tag_, int8_t bank_ = -1);
    void poly_release(uint8_t layer_, uint8_t tag_);
    void poly_killAll();
    void voices_step(int8_t dir_);
    bool bankMuted(uint8_t l_, uint8_t b_) const { return (layerLibrary[l_].muteBanks >> (b_ & 3)) & 1; }   // custom
    // Custom (after Randomwaves V1.10): SOLO. STYLE + pad solos that pad in the bank you're on; while any pad is
    // soloed, every other pad / bank is silent. Not saved. (The P / STYLE switch moved to ADD + STYLE + pad.)
    bool soloActive = false;
    bool bankSolo(uint8_t l_, uint8_t b_) const { return (layerLibrary[l_].soloBanks >> (b_ & 3)) & 1; }
    bool bankSilent(uint8_t l_, uint8_t b_) const { return bankMuted(l_, b_) || (soloActive && !bankSolo(l_, b_)); }
    bool liveSilent(uint8_t l_) const { return layerLibrary[l_].mute || (soloActive && !bankSolo(l_, liveBank)); }
    void solo_toggle(uint8_t l_);
    void solo_clearAll();
    void layerInst_setMuteAll(uint8_t layerNum_, bool mute_);           // custom: every bank of the pad
    void mute_afterLoad();                                              // custom: muted banks from the file (or the old one-for-all mute)
    bool extMuteValid = false;
    uint8_t extMuteBanks[kLayerLibrarySize] = {0};
    // custom: SP page (RESOLUTION = SP-1200) and the file extension area
    bool spKnobsDrawn = false;
    // Custom: SYNTH pads (after Randomwaves V1.10) - Global/Synth.h, settings and voices in SDRAM
#ifndef DB1200_BUILD
    bool synth_on(uint8_t l_, uint8_t b_);
    uint32_t synth_laneSig(uint8_t l_);                                 // custom: lane key part (engine, preset, pitch)
    bool synth_laneName(uint8_t l_, char* out_, uint8_t n_, char* detail_, uint8_t dn_);   // custom: lane label of a SYNTH pad
    void synth_init();
    void synth_resetAll();
    void synth_trigger(uint8_t l_, float gain_, uint8_t b_);
    void synth_release(uint8_t l_);
    bool synth_render(uint8_t i_, float* out_);
    bool synth_renderSlot(void* slot_, float* line_, uint8_t pad_, bool own_, float* out_);   // custom: one voice (pad or CHORD pool)
    bool padPlayable(uint8_t l_) { return layerLibrary[l_].samplePlay || synth_on(l_, layerLive[l_]); }
    void synth_knob(uint8_t k_, int8_t dir_);
    void synth_drawKnobs();
    void page_drawSynth();
    void synth_save(bool kit_, uint8_t num_);
    void synth_load(bool kit_, uint8_t num_);
    bool synthKnobsDrawn = false;
    void synth_presetsLoad();
    void synth_presetsSave();
    void synth_presetApply(int16_t i_);
    bool synth_key(uint8_t key_);
    void synth_drawPresetLine();
#else
    // DB1200 build: no SYNTH pads (flash). Empty stand-ins, so the callers' synth branches fold away.
    bool synth_on(uint8_t, uint8_t) { return false; }
    uint32_t synth_laneSig(uint8_t) { return 0; }
    bool synth_laneName(uint8_t, char*, uint8_t, char*, uint8_t) { return false; }
    void synth_init() {}
    void synth_resetAll() {}
    void synth_trigger(uint8_t, float, uint8_t) {}
    void synth_release(uint8_t) {}
    bool synth_render(uint8_t, float*) { return false; }
    bool padPlayable(uint8_t l_) { return layerLibrary[l_].samplePlay; }
    void synth_knob(uint8_t, int8_t) {}
    void synth_drawKnobs() {}
    void page_drawSynth() {}
    void synth_save(bool, uint8_t) {}
    void synth_load(bool, uint8_t) {}
    bool synthKnobsDrawn = false;
    void synth_presetsLoad() {}
    void synth_presetsSave() {}
    void synth_presetApply(int16_t) {}
    bool synth_key(uint8_t) { return false; }
    void synth_drawPresetLine() {}
#endif
    int8_t spShownDrum = -1;
    void sp_watch();
    void sp_knob(uint8_t enc_, int8_t dir_);
    void sp_drawKnobs();
    void page_drawSp();
#ifdef DB1200_BUILD
    // DB1200 build, step 2: chop by ear (Db1200/Db1200Chop.cpp)
    volatile int8_t earLoop = -1;                                       // the drum whose chop loops now (-1: none)
    int8_t earDrum = -1;                                                // the drum the page shows
    bool earKnobsDrawn = false;
    uint32_t earTurnTick[4] = {0, 0, 0, 0};                             // knob speed (faster turns, bigger steps)
    uint32_t earLastDraw = 0;
    void ear_watch();
    void ear_knob(uint8_t enc_, int8_t dir_);
    void ear_drawKnobs();
    void ear_restoreKnobs();
    void ear_loop(bool on_);
    void ear_follow(uint8_t l_);
    void page_drawEar();
    void db_chopApply(uint8_t l_, BeatPlayData& b_);
    void db_chopReset(uint8_t l_);
    // DB1200 build, step 3: SP output filters (Db1200/Db1200Filter.cpp) and per-pad DECAY (knob 8, Db1200.cpp)
    void db_outputFilters();
    uint8_t db_decay(uint8_t l_) const;
    void db_decayStep(uint8_t l_, int8_t dir_);
    void db_drawDecay(uint8_t l_);
    // DB1200 build, step 4: the sequencer (Db1200/Db1200Seq.cpp)
    void db_seqInit();
    uint16_t db_segLen(uint8_t b_) const;                               // a segment's length in ticks
    void db_segUse(bool isr_);                                          // rhythm.bar / songInterval = the active segment's
    void db_segSet(uint8_t b_, bool isr_);                              // switch to segment b_ now (also the same one)
    void db_segRedraw();                                                // its bar lines and lanes
    void db_segClamp();                                                 // after a MEASURE change: every segment still fits
    void db_seqEncode(uint8_t* d_);
    void db_seqDecode(const uint8_t* d_);
    uint32_t db_songTicks(uint8_t upTo_, uint32_t* bars_) const;        // song steps 0..upTo_-1: ticks (and bars)
    void db_swingStep(int8_t dir_);
    uint8_t db_quantStep(uint8_t q_, bool up_) const;
    void db_tapToggle();
    void db_tapHit();
    // DB1200 build, step 5: the display. The frame and owning the display (Db1200/Db1200Frame.cpp)
    bool db_ownWanted() const;                                          // HOME or SOUND is up: a DB1200 screen owns the display
    void db_frameSync();                                                // take the display / give it back
    void db_ownRelease();                                               // the stock screen, drawn whole again
    void db_refillKnobs();                                              // catch the menu's knob texts again
    uint8_t db_focusPad() const;
    void db_padName(uint8_t l_, char* out_, uint8_t n_);
    bool db_drawFrame(uint8_t mode_);                                   // status line, knob boxes, tabs (true: drawn whole)
    void db_drawStatus();
    void db_drawKnob(uint8_t k_);
    void db_drawTabs(uint8_t mode_);
    // HOME (Db1200/Db1200Screen.cpp)
    void db_screenInit();
    bool db_mainShown() const;                                          // the page shows the DB1200 screen (not the lanes)
    void db_mainCycle();                                                // ADD + FILL on the main screen
    void db_drawMain();
    void db_drawLcd(bool full_);
    void db_drawSide(bool full_);                                       // the boxes either side of the LCD
    void db_stepMeters();                                               // the pads' levels (about 30 times a second)
    void db_stepCritters();                                             // hop physics (every frame)
    void db_drawPads(bool full_);                                       // a column per pad: LED meter + character
    void db_drawRuler(bool full_);
    // SOUND, sound assign (Db1200/Db1200Sound.cpp)
    void db_soundOpen();                                                // INST on HOME: for the last pad played
    bool db_soundKey(uint8_t key_);
    void db_soundPad(uint8_t l_);
    void db_soundSwitch(uint8_t l_);                                    // INST + pad on SOUND: assign that pad (each keeps the sound it's trying)
    void db_soundTry(uint8_t l_);                                       // play the sound being tried on the pad (from the preview buffer when it has it)
    void db_soundClose();                                               // INST on SOUND: back HOME, tried sounds let go
    void db_previewAgain(uint8_t l_);
    void db_resetGraph(uint8_t l_);                                     // resetLayerInstGraphCache, in Controller.cpp's copy                                       // a pad: assign that one instead (and hear it)
    void db_drawSound();
    void db_drawSoundPanel(bool full_, bool inst_ = false);         // (inst_: the INST page's)
    void db_tuneInit();                                                 // PITCH: semitones + cents (Db1200Tune.cpp)
    int16_t db_cents(uint8_t l_) const;
    void db_tuneSet(uint8_t l_, int16_t cents_);
    void db_tuneStep(uint8_t l_, int8_t dir_, bool fine_);
    void db_tuneReset(uint8_t l_);
    void db_pitchLoad(uint8_t l_, uint8_t raw_);
    uint8_t db_pitchConvert(uint8_t raw_) const;
    void db_tuneEncode(uint8_t* d_);
    void db_tuneDecode(const uint8_t* d_, bool ext_);
    void db_drawPitch(uint8_t l_);
    void db_drawTape();                                                 // CHOP BY EAR as a tape loop (Db1200Tape.cpp)
    void db_drawInst();                                                 // INST: a pad's own page (the SP page, Db1200Inst.cpp)
    void db_drawInstSlice(bool full_);
    void db_drawInstCard(uint8_t i_, bool full_);
    void db_drawInstSide(bool full_);
    void db_drawSoundLists(bool full_);
    void db_drawSoundChips(bool full_);
    // the INST page's rows (VOICE / SLICE / ENV / FEEL) and ENV's SUSTAIN / RELEASE (Db1200/Db1200Rows.cpp)
    void db_envInit();
    void db_envReset(uint8_t l_);
    void db_envEncode(uint8_t* d_);
    void db_envDecode(const uint8_t* d_, bool ext_);
    bool db_releaseBlock(uint8_t i, LayerPlayData& lD, float* out_);   // (Db1200.cpp, the audio interrupt)
    uint8_t db_attack(uint8_t l_) const;                                // ATTACK step 0..kAtkMax
    void db_rowSet(uint8_t row_);
    void db_rowStep(int8_t dir_, bool wrap_);                           // UP / DOWN (INST + pad again: wraps)
    void db_rowChop();                                                  // ADD + INST: the SLICE row (and back)
    void db_rowKnob(uint8_t k_, int8_t dir_);                           // knobs 5-8 on SLICE / ENV / FEEL
    void db_rowFillKnobs();                                             // their knob boxes
    void db_drawRowCard(uint8_t i_, bool full_);
    void db_drawEnvWindow(bool full_);                                  // ENV: one envelope window with a playhead
#endif
    void vinyl_set(uint8_t effect_, uint8_t k_, uint8_t v_);
    void ext_encode(uint8_t* d_, bool project_);
    void ext_decode(const uint8_t* d_, bool project_);
    void ext_decodeVinyl(const uint8_t* d_);
    uint32_t sectorAddr(uint8_t s_) const { return RAM_SAMPLE_ADDRESS + (uint32_t)sampleSectorLibrary[s_].startBlock * kSampleBlockBytes; }   // custom: sample pool
    int8_t sample_allocSlot(uint32_t samples_);                         // custom: a free slot + enough free blocks, or -1
    // custom: pad banks A-D
    int8_t loadBank = -1;                                               // custom: pad bank for hits put back by a file load
    bool loadPartial = false;                                           // custom: a project loaded with some samples missing
    uint8_t liveBank = 0;                                               // bank the pads play (and the screens edit)
    uint8_t layerLive[kLayerLibrarySize] = {0};                         // bank whose sound is in each Layer right now
    bool padBankKeyPress = false, padBankKeyUsed = false;
    Sound* bank_sound(uint8_t l_, uint8_t b_) const { return reinterpret_cast<Sound*>(RAM_BANKSOUND_ADDRESS) + (l_ * kPadBankCount) + b_; }
    void sound_fromLayer(const Layer& L_, Sound& S_);
    void sound_toLayer(const Sound& S_, Layer& L_);
    void bank_swapLayer(uint8_t l_, uint8_t b_);
    void bank_set(uint8_t b_);
    void bank_initAll();
    void bank_freeSound(uint8_t l_, uint8_t b_);
    void bank_clearOthers();
    void layer_playBank(uint8_t l_, float gain_, uint8_t b_);
    bool bank_samplePlay(uint8_t l_, uint8_t b_);
    void lcd_drawBank();
    void bank_sidecarName(char* out_, size_t n_, bool kit_, uint8_t num_);
    void bank_saveSidecar(bool kit_, uint8_t num_);
    void bank_loadSidecar(bool kit_, uint8_t num_);
    bool bank_loadByName(uint8_t l_, const char* inst_, const char* sample_);
    // custom: slicer drums (a sample with cue markers: each hit plays one slice)
    bool slicerOn(uint8_t l_) const { return (layerLibrary[l_].sliceCount > 0) && !layerLibrary[l_].sliceOff; }
    uint8_t wav_readCues(const char* path_, const WavData& wav_, uint32_t* out_, uint8_t max_, uint32_t limit_);
    void chop_pasteLoop();
    void chop_stretch();
    uint8_t chop_beats(uint32_t len_);                                  // beats a loop of len_ samples most likely is at the current tempo
    uint8_t slice_beats(uint8_t l_);                                    // slicer drum's loop length in beats
    volatile bool chopPlay = false;                                     // the take is playing (REC on the Chop page)
    volatile uint32_t chopPlayPos = 0;
    volatile uint32_t chopPlayStop = 0;                                 // where the chop player stops
    bool chopTap = false;                                               // pads drop slice starts while it plays
    uint32_t chopPlayTick = 0;
    void chop_ensureStem();
    volatile int16_t pendingStep[kLayerLibrarySize] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};   // sequencer step of the hit being triggered
    uint8_t sampThresh = 0;      // custom (V4.50): THRESHOLD step (0 OFF)
    uint8_t sampPreIdx = 2;      // PRE-ROLL (kSampPreMs index): 20 ms
    uint8_t sampLenMode = 0;     // LENGTH: FREE / SEQ / SYNC
    bool sampMonitor = true;     // MONITOR: hear Line In while armed / recording
    uint16_t sampPreN = 882;
    uint32_t sampTotal = 0;      // pre-roll + take, once put in order     // pre-roll samples kept in this take
    volatile uint32_t sampLimit = kSampMaxLength;   // this take's longest (SEQ / SYNC: one pass of the song)
    void sampling_begin();
    void sampling_drawStatus();
    // custom (V4.51): the KEEP screen - name, pad, normalize, trim silence, then edit or not
    char sampName[11] = {0};
    uint8_t sampNameCur = 0;
    bool sampNorm = true, sampTrim = true, sampThenEdit = true;
    float sampNormGain = 1.0f;
    uint32_t sampTrimEnd = 0;
    bool sampKeepOnly = false;   // ADD + CENTER: keep, don't open the editor
    void sampling_keepPad(uint8_t pad_);
    void sampling_keepDraw(bool full_);
    void sampling_keepKnobs();
    bool sampStatusDirty = false;       // the take starts (REC, the threshold, or PLAY for SYNC)
    uint8_t sampSpeed = 0;                                              // custom: 0 normal, 1 45 played at 33, 2 half rate
    float sampFrac = 0.0f;
    int16_t sampPrev = 0, sampHeld = 0;
    uint8_t sampHalf = 0;
    void sampling_speedKnob(int8_t step_);
    void sampling_knob(uint8_t function_, int8_t step_);
    void sampling_drawKnobs(bool full_ = true);
    void sampling_prepare();
    void sampling_listen();
    bool sampKnobsShown = false;
    void sampling_arm();
    void chop_drawHints();
    void newSong_open();
    uint8_t env_step();
    void browse_open();
    void browse_close(bool keep_);
    bool browse_key(uint8_t key_);
    // custom: Mix / Sync page
    uint8_t mixSel = 0;           // selected item 0-13
    void page_drawMix();
    // custom: PERFORM (hold FILL + pads): glitch, tape stop, lowpass on the whole mix, live only
    uint16_t perfHeld = 0;                  // pads held for an effect
    uint16_t perfLatch = 0;                 // pads latched on (ADD + pad)
    int8_t perfOn = -1;                     // glitch / tape effect running (pad 0-8), -1 none
    volatile int8_t perfReq = -2;           // to the audio: -2 nothing, -1 stop, 0-8 start that pad's effect
    volatile bool perfLp = false;           // pad 10: lowpass closed
    volatile bool perfBusy = false;         // audio is using the shared buffer
    volatile float perfMeter = 0.0f;        // 0-1: position in the slice / tape speed (for the strip)
    uint32_t perfFillTick = 0;              // when FILL went down
    PageView perfPrevPage = PAGE_NONE;      // page to go back to when FILL is let go
    void perform_pad(uint8_t pad_, bool press_);
    void perform_fillUp();
    void perform_update();
    void page_drawPerform();
    void processAudioPerform();
    // custom: PERFORM settings per pad (knobs while FILL is held change the last pad pressed)
    struct PerfSet { int8_t a, b, c, d, mix, atk, rel, filt; };
    PerfSet perfSet[10];
    int8_t perfEdit = 0;                    // pad the knobs change
    volatile bool perfInit = false;          // settings filled in
    bool perfKnobsDrawn = false;
    bool perfSticky = false;               // page opened with a tap of FILL: stays until FILL is tapped again
    void perform_defaults();
    void perform_knob(uint8_t k_, int8_t step_);
    void perform_drawKnobs(bool full_);
    void perform_restoreKnobs();
    // custom: ECHO (REVERB key three times): tempo tape echo with per-drum sends
    struct EchoSet { int8_t time, fb, tone, wobble, mix, intoRev, width; };
    EchoSet echoSet = {3, 9, 3, 2, 6, 0, 4};   // 1/8 dotted, 45%, dark 3, a little wobble
    int8_t echoDrum = 0;                         // drum the DRUM SEND knob changes
    volatile bool echoCleared = false;           // echo buffer zeroed (main loop, once)
    bool echoKnobsDrawn = false;
    int8_t kitSel = 0;              // custom: KIT table - the picked drum
    bool kitKnobsDrawn = false;     // custom: KIT table knob boxes drawn
    void kit_knob(uint8_t k_, int8_t step_);
    void kit_drawKnobs(bool full_);
    void page_drawKit();
    // custom (V4.40): MASTER page - the signal path, master EQ and limiter
    MasterSet master = kMasterDefault;
    bool masterKnobsDrawn = false;
    uint32_t masterMeterTick = 0;
    volatile uint8_t limitRel = kLimitRelDefault;
    uint8_t wideW = 0, wideTime = kWideTimeDefault, wideBass = kWideBassDefault;   // custom (V4.45): master widener
    void metro_addLayerRedraw();   // custom (V4.41): limiter RELEASE (kLimitRelName)
#ifndef DB1200_BUILD
    void master_knob(uint8_t k_, int8_t step_);
    void master_drawKnobs(bool full_);
#else
    // DB1200 build: no MASTER page (flash). The limiter (master_process) stays.
    void master_knob(uint8_t, int8_t) {}
    void master_drawKnobs(bool) {}
#endif
    void master_calc();
    void master_process();
#ifndef DB1200_BUILD
    void page_drawMaster();
#else
    void page_drawMaster() {}
#endif
    void voices_stepLayer(uint8_t l_, int8_t dir_);
    // custom: RENAME
    char renBuf[11] = {0};
    uint8_t renCur = 0, renDrum = 0, renPad = 0xFF, renTap = 0;
    bool renTyped = false, renKnobsDrawn = false;
    uint32_t renTick = 0;
    uint16_t name_tag(uint8_t l_);
    bool name_get(uint8_t l_, char* out_);
    void name_put(uint8_t l_, const char* in_);
    void names_save(bool kit_, uint8_t num_);
    void names_load(bool kit_, uint8_t num_);
    void rename_open(uint8_t l_);
    void rename_close(bool keep_);
    void rename_setChar(char c_);
    void rename_knob(uint8_t k_, int8_t step_);
    void rename_pad(uint8_t pad_);
    bool rename_key(uint8_t key_);
    void rename_drawKnobs(bool full_);
    void page_drawRename();
    volatile uint8_t liSide = 0;                 // custom: Line In - 0 L + R (mono), 1 LEFT only, 2 RIGHT only, 3 RESAMPLE (the Drumboy's own output)
    bool resampPlay = false;                     // custom: RESAMPLE started the song (STOP ends the take)
    void echo_knob(uint8_t k_, int8_t step_);
    void echo_drawKnobs(bool full_);
    void page_drawEcho();
    void echo_defaults();
    bool mix_key(uint8_t key_);
    void mix_change(int8_t step_);
    void mix_item(uint8_t k_, char* label_, char* value_, float* level_);
    bool browse_readName(const char* lib_, uint16_t idx_, char* out_);
    void page_drawBrowse();
    PageView browsePrev = PAGE_NONE;
    uint16_t browseInstTop = 0xFFFF, browseSmpTop = 0xFFFF;
    int16_t browseListInst = -2;
    char browseInstName[9][24], browseSmpName[9][24];
    uint8_t browseDrawn[18];
    uint32_t browseLastSel = 0xFFFFFFFF;
    void newSong_key(uint8_t key_);
    void page_drawNew();
    uint8_t newSongSel = 0;
    char newSongMsg[48] = "";
    static const uint16_t kTipsLastY = 418;   // custom: the lowest a row of tips goes (lower is cut off)
    void page_drawTips(const char* const* tips_, uint8_t n_, uint16_t y_ = 418);
    uint16_t page_tipsLayout(const char* const* tips_, uint8_t n_, uint16_t* xs_, uint16_t* ys_, uint16_t y_);
    void chop_cutAt(uint32_t at_);
    bool chopHintShift = false;
    uint8_t chopStep = 0;        // custom editor: 0 TRIM, 1 CHOP, 2 PADS, 3 PROCESS (V4.52)
    // custom (V4.52): PROCESS (baked into each chop put on a pad), CHOP's BEATS, and listening across a moved marker
    bool chopReverse = false, chopNormEach = false;
    uint8_t chopFadeIn = 0;      // kChopFadeInMs index
    int8_t chopGainDb = 0;       // -12 .. +12
    uint8_t chopBeats = 0;       // kChopBeatsName index
    int32_t chopPreviewAt = -1;  // a marker just moved: play across it when the knob rests
    uint32_t chopPreviewTick = 0;
    bool writeReverse = false, writeNorm = false;
    uint32_t writeFadeIn = 0;
    void chop_snap();
    void chop_beatsApply();
    void chop_procWrite(bool on_, uint32_t n_);
    uint8_t chopTrimFocus = 0;   // TRIM: zoom on 0 start / 1 end
    int8_t chopTarget = -1;      // PADS: the PAD knob's pad
    uint16_t chopFitTempo = 0;   // tempo the take was last fitted to
    char chopMsg[72] = "";     // PADS: a message line (replace? / did not fit)
    uint8_t chopRelease = 2;            // custom: RELEASE fade on chops put on pads (kChopReleaseMs index)
    uint32_t writeFadeOut = 0;          // custom: sampling_writeWav fades its last n samples
    uint8_t chopLowCut = 0, chopHighCut = 0;   // editor LOW / HIGH CUT (table indexes)
    float chopCut[4][5] = {{1,0,0,0,0},{1,0,0,0,0},{1,0,0,0,0},{1,0,0,0,0}};
    volatile bool chopCutOn = false;
    bool writeCut = false;
    bool chopPlayWas = false;
    uint16_t chopCurveKey = 0xFFFF; bool chopCurveForce = true;
    uint8_t chopTileKey[10], chopPadKey[10], chopTileN = 0xFF;   // PADS: what each tile / pad box shows now
    void chop_cutSetup();
    float chop_cutRun(float x_, float (*z_)[2]);
    bool chop_padFree(uint8_t pad_);
    void chop_padName(uint8_t pad_, char* out_, size_t n_);
    void chop_unplace(uint8_t k_);
    void sampling_restart();       // custom: CLEAR while recording - throw it away, armed again
    void chop_discardTake();       // custom: ADD + COPY on the Chop page - delete the take, drum as before, armed again
    int16_t sampPrevInst = -1, sampPrevSample = -1, sampRecInst = -1, sampRecIdx = -1;
    uint8_t sampPrevStart = 0, sampPrevEnd = 0;
    volatile uint8_t sampState = 0;                                     // 0 idle, 1 ready, 2 recording, 3 stopped, 5 keep or discard?, 6 keep, 4 saving
    uint8_t sampLayer = 0;
    volatile uint32_t sampCount = 0;                                    // samples recorded after the trigger
    volatile uint16_t sampRing = 0;                                     // pre-roll ring write position
    volatile float sampPeak = 0.0f;                                     // input peak since the meter last looked
    float sampMeter = 0.0f;                                             // meter value shown (with fall-off)
    uint32_t sampDrawTick = 0;
    uint8_t sampShown = 0xFF;                                           // state the panel was last drawn for
    char sampMessage[48] = "";                                          // last result (saved as ... / error)
    uint32_t tapTick[5] = {0};                                          // custom: last tap times (ms)
    uint8_t tapCount = 0;
    void preview_update();
    void preview_stopVoices();
    void preview_play(uint8_t layerNum_);
    void lfo_stepTarget(int8_t step_);
    void page_markDirty(PageView page_);
    void page_update();
    void page_draw();
    void page_drawSummary(const char* text_, uint8_t accentChars_ = 0, RGB16Color accent_ = kThemeAmber);
    void page_drawReverb();
    void page_drawFilter(uint8_t filterNum_);
    void page_drawEq();
    void page_drawEffect(uint8_t effectNum_);
    void page_drawLfo();
    void layerInst_lfoGesture(uint8_t layerNum_, uint8_t lfo_);
    uint8_t undoBase = 0, undoPos = 0, undoMax = 0;                     // undo timeline (see undo_checkpoint)
    UndoKind undoLastKind = UNDO_NONE;
    uint32_t undoLastTick = 0;
    bool undoTakeSaved = false;                                         // one undo step per recording take
    bool textUndoFlag = false;
    char undoText[6] = "UNDO ";
    int16_t currentFileNum = -1;                                        // project shown top-right (-1 = new, unsaved)
    // Custom main screen state
    uint32_t mainKey = 0;                                               // layout/window fingerprint (change = full redraw)
    uint8_t mainStyle = 1;                                              // custom: main screen hits - 0 decay shapes, 1 step grid (tap FILL)
    bool fillKeyUsed = false;                                           // custom: FILL held with pads (so the release is not a tap)
    volatile int16_t pitchPlayNote = -128;                              // custom: note the sequencer just played on the Notes drum
    uint32_t mainLaneKey[kLayerLibrarySize] = {0};                      // per-lane fingerprint (change = redraw that lane)
    uint32_t mainLastTick = 0;
    int16_t mainPlayCol = -1;                                           // column the playhead is drawn in (-1 = none)
    uint32_t mainViewStart = 0;                                         // first tick on screen
    uint32_t mainViewLen = 1;                                           // ticks on screen
    int8_t mainExpanded = -1;
    uint16_t mainLaneY[kLayerLibrarySize] = {0};
    uint16_t mainLaneH[kLayerLibrarySize] = {0};
    char mainCounter[24] = "";
    bool pitchGate = false;                                              // Notes: note lasts while the pad is held
    int8_t pitchHeldPad = -1;                                           // pad currently sounding in Notes
    int32_t pitchRecTick = -1;                                          // raw tick the held note was recorded at
    int32_t pitchRecStart = -1;                                         // stored start of that note
    volatile bool gateArmed[kLayerLibrarySize] = {false};               // playback: a gated note is sounding
    volatile uint16_t gateOff[kLayerLibrarySize] = {0};                 // playback: tick to end it on
    int8_t eqPresetPos = 1;                                             // EQ preset knob position (0 = OFF)
    uint8_t lastPadLayer = 0xFF;                                        // last pad played normally (Notes focus)
    uint8_t pitchLayer = 0;                                             // Pitch mode: which drum the pads play
    uint8_t pitchRootPad = 0;                                           // which pad (0-9) plays the root
    uint8_t pitchRoot = 0;                                              // 0 = C .. 11 = B
    uint8_t pitchScale = 2;                                             // minor pentatonic
    int8_t pitchOctave = 0;                                             // -2 .. +2
    int8_t pitchLastPad = -1;                                           // last pad played (highlighted)
    int8_t recordNote = 0;                                              // note stamped on hits written by layerSong_setBeat
    uint8_t recordChord = 0;                                            // custom: chord stamped with it (Notes CHORD)
    uint8_t pitchChord = 0;                                             // custom: Notes CHORD - 0 OFF, 1 TRIAD, 2 7TH, 3 9TH
    uint8_t pitchStrum = 0;                                             // custom: Notes STRUM (kStrumMs index, 0 = all at once)
    uint8_t pitchStrumOrder = STRUM_UP;                                 // custom: UP / DOWN / UP-DOWN / RANDOM
    bool strumFlip = false;                                             // UP-DOWN: the next chord goes the other way
    uint32_t strumRng = 0x9E3779B9u;                                    // RANDOM order and looser timing
    uint32_t strum_rand();
    uint8_t pendingChord[kLayerLibrarySize] = {0};
    uint8_t pendingSynth[kLayerLibrarySize] = {0};                      // custom: the hit's SYNTH ACCENT / SLIDE / ARP bits (Beat::getSynthFx)                      // custom: chord for the hit being triggered
    int16_t pitch_degNote(int16_t d_);
    uint8_t pitch_chordNow();
    uint8_t chord_offsets(int8_t root_, uint8_t size_, int8_t* offs_);
    void chord_name(int8_t root_, uint8_t size_, char* out_, uint8_t n_);
    void chord_spawn(uint8_t layer_, LayerPlayData& lD_, BeatPlayData& tBD_, int8_t root_, uint8_t size_);
    int8_t poly_slot(uint8_t layer_);
    volatile int8_t pendingNote[kLayerLibrarySize] = {0};               // note for the hit being triggered
    rvp::Engine& verbPlus = *reinterpret_cast<rvp::Engine*>(RAM_VERB_ENGINE_ADDRESS);   // VINTAGE / PLATE / ROOM / NONLIN (in DTCM)
    volatile bool verbHold = false;                                     // main thread is switching reverb type
    volatile bool verbIdle = false;                                     // audio has faded the wet path out and stopped
    float verbWetGain = 1.0f;                                           // wet fade used while switching
    volatile float cpuLoad = 0.0f;                                      // audio CPU use, 0..1 (smoothed)
    volatile float cpuPeak = 0.0f;                                      // audio CPU peak, slowly falling
    uint8_t routeLayer = 0;                                             // Routing page: selected drum
#ifndef DB1200_BUILD
    volatile uint8_t routeMode = ROUTE_CHAIN;                           // CHAIN (stock) or 2 LANES
#else
    static constexpr uint8_t routeMode = ROUTE_CHAIN;                   // DB1200 build: no SENDS (flash) - every SENDS branch folds away
#endif
    volatile uint8_t routeLaneRev = 0;                                  // 2 LANES reverb: 0 A+B, 1 A only, 2 B only, 3 none
    bool routeSendsBlock = false;                                       // audio: this block uses SENDS
    bool routeSendsSet = false;                                         // custom: the project's sends are set (else made from its routing)
    void processAudioSends();
#ifdef DB1200_BUILD
    void processVoiceDb(uint8_t i, LayerPlayData& lD, float* out_);   // DB1200 build: Db1200/Db1200.cpp
    SdResult db_enterSdFolder();
#endif
    void page_drawSends();
    float effect_dryNow(uint8_t e_);
    // custom (V4.47): erase while it plays - hold CLEAR and a pad: its hits go as the playhead passes
    uint16_t eraseHeld = 0, erasePrev = 0;
    bool eraseUndoDone = false;
    void erase_padDown(uint8_t l_);
    void erase_tick();
    void erase_beat(uint8_t l_, uint8_t bk_, int16_t b_);
    // custom (V4.49): MIDI NOTES - one drum sends its real notes (and every note of its chords) out
    // on a channel of its own, to play a synth (an M-VAVE FM-1 ...) from the Notes page and the beat.
    uint8_t midiNoteDrum = 0;      // 0 off, 1-10
    uint8_t midiNoteCh = 1;        // 0-15 (shown 1-16)
    bool midiNoteSound = true;     // the drum's own sound (OFF: only the synth plays)
    bool midiSeqHit = false;       // the sequencer is triggering (its gate is midiSeqGate)
    uint16_t midiSeqGate = 0;
    bool midiWasPlaying = false;
    void midiNote_hit(uint8_t l_, int8_t note_, uint8_t chord_, uint8_t vel_, uint16_t delayTicks_, uint16_t gateTicks_, uint8_t tag_);
    void midiNote_release(uint8_t tag_);
    void midiNote_allOff();
    void midiNote_tick();
    uint8_t chord_strumAt(uint8_t n_, uint16_t* at_);
    uint8_t strumCacheN = 0xFF;    // a chord's strum, rolled once for both MIDI and the sample
    uint16_t strumCacheAt[5] = {0, 0, 0, 0, 0};
    void seq_ask(bool double_);
    void tail_knob(bool loop_, int8_t step_);   // custom (V4.48): SAMPLE TAIL (ADD / LFO + VOICES knob)
    void xtra_save(bool kit_, uint8_t num_);    // custom (V4.48): per-drum extras next to the project (.rwx)
    void xtra_load(bool kit_, uint8_t num_);   // custom (V4.46): HALF / DOUBLE the sequence
    void seq_double();
    void seq_half();
    char seqAlertText[28] = {0};
    void route_sendLfoStep(uint8_t which_, int8_t step_);   // custom (V4.44): hold LFO + a send knob
    void route_sendStep(uint8_t which_, int8_t step_);
    void route_sendsFrom(bool lanes_);
    float laneEqRev[I2S_BLOCK_SIZE] = {0};                              // 2 LANES: EQ'd drums going to the reverb only
    float laneEqDry[I2S_BLOCK_SIZE] = {0};                              // 2 LANES: EQ'd drums going straight out
    uint32_t routeCpuTick = 0;
    volatile int8_t noteRepeatPitchPad = -1;                            // Notes: pad the roll plays
    bool mainFollowHit = false;                                         // main screen follows the selected hit (HITS menu, stopped)
    int16_t pitchStripPlay = -1;                                        // Notes / Levels strip: playhead column
    uint32_t pitchStripKey = 0;                                         // hits fingerprint the strip was built from
    uint32_t pitchStripTick = 0;
    char pitchCounter[24] = "";
    int8_t pitchStripLo = 0, pitchStripHi = 0;                          // note range shown in the strip
    bool seqClipValid = false;                                          // a sequence was copied
    uint8_t seqClipFrom = 0;
    uint8_t midiTxVel[kLayerLibrarySize] = {100, 100, 100, 100, 100, 100, 100, 100, 100, 100};   // MIDI out velocity per drum
    uint8_t padVelocity = 16;                                           // velocity of pad hits (1..16)
    uint8_t humanize = 0;                                               // random +- levels on pad hits
    uint8_t levelsSoftest = 4;                                          // LEVELS mode: velocity of pad 1
    bool levelsMode = false;                                            // Sync key twice: pads = velocity levels
    uint8_t recordVel = 16;                                             // velocity stamped on hits written by layerSong_setBeat
    uint32_t velRand = 0x12345678u;
    volatile bool noteRepeatHeld = false;                               // Metronome key held = Note Repeat
    volatile uint16_t noteRepeatPads = 0;                               // pads currently held (bit per drum)
    volatile int32_t noteRepeatLast[kLayerLibrarySize] = {0};           // last tick each drum repeated on
    uint32_t noteRepeatStopTick[kLayerLibrarySize] = {0};               // (stopped transport) next repeat time
    uint32_t savedHash = 0;                                             // unsaved-changes marker: project hash at last load/save/new
    bool savedHashValid = false;
    bool projectDirty = false;
    uint32_t dirtyCheckTick = 0;
    bool instKeyUsed = false;                                           // Layer Inst key was combined with a pad
    uint8_t grooveLayer = 0;                                            // Groove page: selected drum
    int32_t grooveShiftTotal[kLayerLibrarySize] = {0};                  // Groove page: net shift per drum this session (ticks)
    uint8_t grooveCorrect = kInitialCorrect;                            // Timing Correct strength %
    uint8_t grooveGrid = 2;                                             // custom: Timing Correct grid (its own, 1:16), not QUANTIZE
    uint8_t grooveFrom = 1, grooveTo = 0;                               // custom: bars it corrects (0 = to the last bar)
    bool grooveKnobsShown = false;                                      // custom: knob boxes are the Groove page's
    void groove_pageKnob(uint8_t k_, int8_t step_);
    void groove_drawKnobs(bool full_);
    void groove_drawLane(bool force_);
    uint16_t groove_snap(uint16_t interval_);
    char grooveMessage[48] = "";                                        // Groove page status line
    volatile uint16_t swingDelayTicks[kLayerLibrarySize] = {0};         // per-drum swing delay for the hit being triggered
    bool previewPending = false;                                        // sample preview waiting for the knob to settle
    uint8_t previewLayer = 0;
    uint32_t previewTick = 0;
    uint8_t lfoTargetParam = 1;                                         // LFO page: selected target row (0 LEVEL .. 7 PROBABILITY)
    bool songKeyUsed = false;                                           // Song key was combined with a pad
    uint8_t songSteps[kSongMaxSteps] = {0};                             // Song mode: [3:0] bank 0-4, [7:4] repeats - 1
    uint8_t songCount = 0;                                              // steps in the song
    bool songMode = false;                                              // play the song instead of one bank
    bool songLoop = false;                                              // at the end: loop (true) or stop (default: stop)
    uint8_t songCursor = 0;                                             // Song page: step being edited
    volatile uint8_t songPlayStep = 0;                                  // step playing now
    volatile uint8_t songRepLeft = 0;                                   // repeats left of that step (incl. this one)
    bool lfoKeyUsed = false;                                            // LFO key was combined with a pad
    void sd_getLibraries();
    SdResult sd_getFileLibrary();
    SdResult sd_getDrumkitLibrary();
    void sd_getInstLibrary();
    void sd_getSampleLibrary();
    SdResult sd_checkFile(uint8_t fileNum_);
    SdResult sd_loadFile(uint8_t fileNum_);
    SdResult sd_saveFile(uint8_t fileNum_);
    SdResult sd_clearFile(uint8_t fileNum_);
    SdResult sd_checkDrumkit(uint8_t kitNum_);
    SdResult sd_loadDrumkit(uint8_t kitNum_);
    SdResult sd_saveDrumkit(uint8_t kitNum_);
    SdResult sd_clearDrumkit(uint8_t kitNum_);
    SdResult sd_checkSamplesInUse();
    int16_t sd_findInLibrary(uint16_t count_, int16_t hint_, const char* name_);   // custom (V4.54)
    FRESULT sd_createDirectory(const char* path);
    FRESULT sd_deleteDirectory(const char* path);
    void sd_debug(const char* msg, FRESULT res);

    static inline int compareWords(const void* str1, const void* str2) { return strcmp(*(char**)str1, *(char**)str2); }
    static inline void sortWords(char* words[], int count) { qsort(words, count, sizeof(words[0]), compareWords); }

    /* Sdram Functions ------------------------------------------- */

    void sdram_fadeOutAudio(uint32_t ramAddress_, uint32_t sampleSize_, uint16_t fadeOutSize_);

    /* Lcd Functions --------------------------------------------- */

    void lcd_initialize();
    void lcd_test(TestMode mode_);
    void lcd_update();
    void lcd_drawLogo(bool animate_);
    void lcd_clearLogo(bool animate_);
    void lcd_drawPage(bool animate_);
    void lcd_clearPage();
    // Alert functions
    void lcd_drawAlert();
    void lcd_drawAlertBox();   // custom: the stock alert drawing
    void lcd_clearAlert();
    // Limit functions
    void lcd_drawLimitAlert();
    // Sd functions
    void lcd_drawSdDataIntro();
    void lcd_drawSdData();
    void lcd_clearSdData();
    void lcd_drawSdAlert(SdResult result_);
    void lcd_clearSdAlert();
    void lcd_drawInitSdAlert(SdResult result_);
    void lcd_clearInitSdAlert();
    // Song functions
    void lcd_drawEncoderBankTab();
    void lcd_drawSongBankTab(uint8_t bankNum_, bool mode_);
    void lcd_drawSongBankShift();
    // Menu functions
    void lcd_drawMenuIcon(Menu menu_);
    void lcd_drawEncoderBox(uint8_t encoderNum_);
    void lcd_drawFileBox(uint8_t menuTab_, FileStatus status_);
    void lcd_clearMenuTab(uint8_t menuTab_);
    void lcd_clearHeader(uint8_t menuTab_);
    void lcd_clearData(uint8_t menuTab_);
    void lcd_clearEncoderBox(uint8_t encoderNum_);
    void lcd_clearFileBox(uint8_t menuTab_);
    void lcd_clearTextBox(uint8_t menuTab_);
    void lcd_clearSignBox(uint8_t menuTab_);
    void lcd_transitionMenu();
    void lcd_transitionSelect();
    void lcd_setMenuHeaderState(RGB16Color color_);
    void lcd_setMenuDataState(RGB16Color color_);
    void lcd_setMenuNumState(RGB16Color color_);
    void lcd_setMenuTextState(RGB16Color color_);
    void lcd_setMenuSignState(RGB16Color color_);
    void lcd_setLayerTabState(uint8_t layerNum_);
    // Global menu functions
    void lcd_drawGlobalMenu();
    void lcd_drawGlobalMenuFunction(uint8_t encoderNum_);
    void lcd_drawGlobalMenuData(uint8_t encoderNum_);
    void lcd_updateGlobalMenuFunction(EncoderFunc function_);
    void lcd_updateGlobalMenuData(EncoderFunc function_);
    // File menu functions
    void lcd_drawFileMenu();
    void lcd_drawFile_NewData();
    void lcd_drawFile_LoadData();
    void lcd_drawFile_SaveData();
    void lcd_drawFile_ClearData();
    // Drumkit menu functions
    void lcd_drawDrumkitMenu();
    void lcd_drawDrumkit_NewData();
    void lcd_drawDrumkit_LoadData();
    void lcd_drawDrumkit_SaveData();
    void lcd_drawDrumkit_ClearData();
    // Mixer menu functions
    void lcd_drawMixerMenu();
    void lcd_drawMixer_MasterVolumeData();
    void lcd_drawMixer_HpVolumeData();
    void lcd_drawMixer_LoVolumeData();
    void lcd_drawMixer_LiVolumeData();
    void lcd_drawMixer_LiInData();
    void lcd_drawMixer_PanData();
    void lcd_drawMixer_LimiterData();
    void lcd_drawMixer_NormalizeData();
    // Rhythm menu functions
    void lcd_drawRhythmMenu();
    void lcd_drawRhythm_TempoData();
    void lcd_drawRhythm_MeasureData();
    void lcd_drawRhythm_BarData();
    void lcd_drawRhythm_QuantizeData();
    void lcd_drawRhythm_SwingData();
    void lcd_drawRhythm_SwingGridData();
    // Metronome menu functions
    void lcd_drawMetroMenu();
    void lcd_drawMetro_ActiveData();
    void lcd_drawMetro_PrecountData();
    void lcd_drawMetro_SampleData();
    void lcd_drawMetro_VolumeData();
    // Io menu functions
    void lcd_drawIoMenu();
    void lcd_drawIo_SyncInData();
    void lcd_drawIo_SyncOutData();
    void lcd_drawIo_SyncInPpqnData();
    void lcd_drawIo_SyncOutPpqnData();
    void lcd_drawIo_MidiInData();
    void lcd_drawIo_MidiOutData();
    // Eq menu functions
    void lcd_drawEqMenu();
    void lcd_drawEq_ActiveData();
    void lcd_drawEq_QData();
    void lcd_drawEq_LowShelfData();
    void lcd_drawEq_HighShelfData();
    void lcd_drawEq_PeakData(uint8_t peakNum_);
    // Filter menu functions
    void lcd_drawFilterMenu(uint8_t filterNum_);
    void lcd_drawFilter_ActiveData(uint8_t filterNum_);
    void lcd_drawFilter_TypeData(uint8_t filterNum_);
    void lcd_drawFilter_SlopeData(uint8_t filterNum_);
    void lcd_drawFilter_FrequencyData(uint8_t filterNum_);
    void lcd_drawFilter_ResonanceData(uint8_t filterNum_);
    void lcd_drawFilter_DriveData(uint8_t filterNum_);
    void lcd_drawFilter_DryData(uint8_t filterNum_);
    void lcd_drawFilter_WetData(uint8_t filterNum_);
    // Effect menu functions
    void lcd_drawEffectMenu(uint8_t effectNum_);
    void lcd_drawEffect_ActiveData(uint8_t effectNum_);
    void lcd_drawEffect_TypeData(uint8_t effectNum_);
    void lcd_drawEffect_AData(uint8_t effectNum_);
    void lcd_drawEffect_BData(uint8_t effectNum_);
    void lcd_drawEffect_CData(uint8_t effectNum_);
    void lcd_drawEffect_DData(uint8_t effectNum_);
    void lcd_drawEffect_EData(uint8_t effectNum_);
    void lcd_drawEffect_FData(uint8_t effectNum_);
    // Reverb menu functions
    void lcd_drawReverbMenu();
    void lcd_drawReverb_ActiveData();
    void lcd_drawReverb_SizeData();
    void lcd_drawReverb_DecayData();
    void lcd_drawReverb_DampingData();
    void lcd_drawReverb_PreDelayData();
    void lcd_drawReverb_SurroundData();
    void lcd_drawReverb_DryData();
    void lcd_drawReverb_WetData();
    // Lfo menu functions
    void lcd_drawLfoMenu(uint8_t lfoNum_);
    void lcd_drawLfo_ActiveData(uint8_t lfoNum_);
    void lcd_drawLfo_TypeData(uint8_t lfoNum_);
    void lcd_drawLfo_GraphData(uint8_t lfoNum_);
    void lcd_drawLfo_RateData(uint8_t lfoNum_);
    void lcd_drawLfo_PhaseData(uint8_t lfoNum_);
    void lcd_drawLfo_InvertData(uint8_t lfoNum_);
    void lcd_drawLfo_DepthData(uint8_t lfoNum_);
    // Layer inst menu functions
    void lcd_drawLayerInst0Menu(uint8_t layerNum_, bool graph_);
    void lcd_drawLayerInst1Menu(uint8_t layerNum_);
    void lcd_drawLayerInst2Menu(uint8_t layerNum_);
    void lcd_drawLayerInst_InstData(uint8_t layerNum_);
    void lcd_drawLayerInst_SampleData(uint8_t layerNum_);
    void lcd_drawLayerInst_GraphData(uint8_t layerNum_);
    void lcd_drawLayerInst_LevelData(uint8_t layerNum_);
    void lcd_drawLayerInst_PitchData(uint8_t layerNum_);
    void lcd_drawLayerInst_DirectionData(uint8_t layerNum_);
    void lcd_drawLayerInst_ResolutionData(uint8_t layerNum_);
    void lcd_drawLayerInst_StartData(uint8_t layerNum_);
    void lcd_drawLayerInst_EndData(uint8_t layerNum_);
    void lcd_drawLayerInst_TimingData(uint8_t layerNum_);
    void lcd_drawLayerInst_ProbabilityData(uint8_t layerNum_);
    void lcd_drawLayerInst_EqData(uint8_t layerNum_);
    void lcd_drawLayerInst_FilterData(uint8_t layerNum_);
    void lcd_drawLayerInst_EffectData(uint8_t layerNum_);
    void lcd_drawLayerInst_ReverbData(uint8_t layerNum_);
    // Layer song menu functions
    void lcd_drawLayerSongMenu(uint8_t layerNum_);
    void lcd_drawLayerSong_BeatFillTypeData(uint8_t layerNum_);
    void lcd_drawLayerSong_BeatFillPatternData(uint8_t layerNum_);
    void lcd_drawLayerSong_BeatFillTimeData(uint8_t layerNum_);
    void lcd_drawLayerSong_BeatFillLevelData(uint8_t layerNum_);
    void lcd_drawLayerSong_BeatFillGraphData(uint8_t layerNum_);
    // Layer tab functions
    void lcd_drawLayerTab(uint8_t layerNum_);
    void lcd_drawLayerBox(uint8_t layerNum_);
    void lcd_drawLayerTab_NumData(uint8_t layerNum_);
    void lcd_drawLayerTab_InstData(uint8_t layerNum_);
    void lcd_drawLayerTab_Mute(uint8_t layerNum_);
    void lcd_drawLayerTab_Fill(uint8_t layerNum_);
    void lcd_drawLayerTab_Style(uint8_t layerNum_);
    // Transition functions
    void lcd_drawTransition();
    void checkMenuTransition(Menu menu_, bool mode_);
    void checkEncoderTransition(EncoderFunc function_, bool mode_);
    // Play functions
    void lcd_drawPlay();
    void lcd_drawIcon();
    void lcd_drawCopyPaste();
    void lcd_drawCountDown();
    void lcd_clearCountDown();
    void lcd_restartPlay();
    void lcd_resetPlay();
    void lcd_redrawPlay();
    void lcd_cleanEndPlay();
    void lcd_invertPlayColor();
    void lcd_resetPlayColor();
    // Song functions
    void lcd_calculateSongX();
    void lcd_drawMeasureBar();
    void lcd_drawBeat(uint8_t layerNum_, uint8_t bankNum_, uint8_t beatNum_, bool selected_);
    void lcd_clearBeat(uint8_t layerNum_, uint8_t bankNum_, uint8_t beatNum_);
    void lcd_drawSong(uint8_t layerNum_, uint8_t bankNum);
    void lcd_clearSong(uint8_t layerNum_, uint8_t bankNum);
    void lcd_clearInterval(uint8_t layerNum_, uint8_t bankNum, uint16_t startInterval_, uint16_t endInterval_);

    /* Menu Functions -------------------------------------------- */

    void preMenuLayerClear();

    /* Global Functions ------------------------------------------ */

    void global_select();

    /* File Functions -------------------------------------------- */

    void file_select();

    void file_menuRight();
    void file_menuLeft();
    void file_menuUp();
    void file_menuDown();

    void file_newSelect();
    void file_newAction();
    void file_loadSelect();
    void file_loadAction();
    void file_saveSelect();
    void file_saveAction();
    void file_clearSelect();
    void file_clearAction();

    /* Drumkit Functions ----------------------------------------- */

    void drumkit_select();

    void drumkit_menuRight();
    void drumkit_menuLeft();
    void drumkit_menuUp();
    void drumkit_menuDown();

    void drumkit_newSelect();
    void drumkit_newAction();
    void drumkit_loadSelect();
    void drumkit_loadAction();
    void drumkit_saveSelect();
    void drumkit_saveAction();
    void drumkit_clearSelect();
    void drumkit_clearAction();

    /* Rhythm Functions ------------------------------------------ */

    void rhythm_select();
    void rhythm_reset();

    void rhythm_menuRight();
    void rhythm_menuLeft();
    void rhythm_menuUp();
    void rhythm_menuDown();

    void rhythm_setTempo(uint8_t tempo_);
    void rhythm_setMeasure(uint8_t measure_);
    void rhythm_setBar(uint8_t bar_);
    void rhythm_setQuantize(uint8_t quantize_);
    void rhythm_setSwing(uint8_t swing_);
    uint8_t rhythm_stepQuantize(uint8_t quantize_, bool up_);
    uint16_t rhythm_snapToGrid(uint16_t interval_, int8_t stepOffset_ = 0);
    void rhythm_setSwingGrid(uint8_t swingGrid_);

    /* Mixer Functions ------------------------------------------- */

    void mixer_select();
    void mixer_reset();

    void mixer_menuRight();
    void mixer_menuLeft();
    void mixer_menuUp();
    void mixer_menuDown();

    void mixer_setMasterVolume(uint8_t volume_);
    void mixer_setHpVolume(uint8_t volume_);
    void mixer_setLoVolume(uint8_t volume_);
    void mixer_setLiVolume(uint8_t volume_);
    void mixer_setLiIn(uint8_t mode_);
    void mixer_setPan(uint8_t pan_);
    void mixer_setLimiter(uint8_t limiter_);
    void mixer_setNormalize(bool active_);

    void mixer_setMasterMute(bool mute_);
    void mixer_setHpMute(bool mute_);
    void mixer_setLoMute(bool mute_);
    void mixer_setLiMute(bool mute_);

    void mixer_masterVolumeTransition(float volumeFloat_);
    void mixer_panTransition(float volumeLeftFloat_, float volumeRightFloat_);
    void mixer_calculateMasterVolumeTransition();
    void mixer_calculatePanTransition();

    /* Metronome Functions --------------------------------------- */

    void metro_select();
    void metro_reset();

    void metro_menuRight();
    void metro_menuLeft();
    void metro_menuUp();
    void metro_menuDown();

    void metro_setActive(uint8_t active_);
    void metro_setPrecount(uint8_t precount_);
    void metro_setAccent(uint8_t accent_);                              // custom (V1.10): ACCENT / RATE / PITCH (ADD + knobs 4 / 1 / 3)
    void metro_setRate(uint8_t rate_);
    void metro_setPitch(uint8_t pitch_);
    bool metro_tick(uint32_t position_);
    // Custom (after Randomwaves V1.10): HITS grid cursor. LEFT / RIGHT move it a grid cell (RHYTHM QUANTIZE; OFF = 1:16),
    // the hit in that cell is selected (none on an empty cell); ADD tap puts a hit there, CLEAR tap takes it away;
    // + / - jump to the next / previous hit; ADD + LEFT / RIGHT nudge the selected hit (the cursor goes with it).
    uint16_t hitCursor = 0;
    uint32_t addReleaseTick = 0;
    bool pageSwap = false;   // custom: a menu change about to open another page - closing the old one skips the lanes redraw   // custom: when ADD was let go (FIT TO TEMPO ignores knob 4 just after ADD + knob 4)
    void layerSong_drawKnob4Header();
    bool layerSong_synthHit();
#ifndef DB1200_BUILD
    int8_t synth_engineOf(uint8_t l_, uint8_t b_);
#else
    int8_t synth_engineOf(uint8_t, uint8_t) { return -1; }
#endif
    bool songAddTap = false;
    uint32_t songAddTick = 0;
    float song_grid() const;
    uint16_t song_cellOf(uint32_t t_) const;
    uint16_t song_cellStart(uint32_t k_) const;
    int16_t layerSong_beatInCell(uint16_t k_);
    void layerSong_cursorMove(int8_t dir_);
    void layerSong_cursorChanged();
    void layerSong_cursorFollow();
    void layerSong_beatJump(bool right_);
    void layerSong_addAtCursor();
    void layerSong_deleteAtCursor();
    void layerSong_refreshData();
    void lcd_openSlotMap();                                             // custom: FILE / DRUMKIT slot map
    void lcd_closeSlotMap();
    void lcd_refreshSlotMap();
    void metro_trigger(bool beat_, float gain_);
    void metro_step(uint8_t tab_, int8_t dir_);
    void metro_setSample(uint8_t sample_);
    void metro_setVolume(uint8_t volume_);

    void metro_volumeTransition(float volumeFloat);
    void metro_calculateVolumeTransition();

    /* Io Functions ---------------------------------------------- */

    void io_select();
    void io_reset();

    void io_menuRight();
    void io_menuLeft();
    void io_menuUp();
    void io_menuDown();

    void io_setSyncIn(uint8_t mode_);
    void io_setSyncOut(uint8_t mode_);
    void io_setSyncInPpqn(uint8_t ppqnIdx_);
    void io_setSyncOutPpqn(uint8_t ppqnIdx_);
    void io_setMidiIn(uint8_t mode_);
    void io_setMidiOut(uint8_t mode_);
    void io_setMidiInChannel(uint8_t channel_);
    void io_setMidiOutChannel(uint8_t channel_);

    /* Eq Functions ---------------------------------------------- */

    void eq_select();
    void eq_reset();

    void eq_menuRight();
    void eq_menuLeft();
    void eq_menuUp();
    void eq_menuDown();

    void eq_setActive(bool active_);
    void eq_setQ(uint8_t q_);
    void eq_setFreqLowShelf(uint8_t freq_);
    void eq_setGainLowShelf(uint8_t gain_);
    void eq_setFreqHighShelf(uint8_t freq_);
    void eq_setGainHighShelf(uint8_t gain_);
    void eq_setFreqPeak(uint8_t peakNum_, uint8_t freq_);
    void eq_setGainPeak(uint8_t peakNum_, uint8_t gain_);

    void eq_genTransition(EqTransitionMode mode_, bool activeActive_, bool targetActive_);
    void eq_calculateActiveTransition();

    /* Filter Functions ------------------------------------------ */

    void filter_select(uint8_t filterNum_);
    void filter_reset(uint8_t filterNum_);

    void filter_menuRight();
    void filter_menuLeft();
    void filter_menuUp();
    void filter_menuDown();

    void filter_setActive(uint8_t filterNum_, bool active_);
    void filter_setType(uint8_t filterNum_, uint8_t type_);
    void filter_setSlope(uint8_t filterNum_, uint8_t slope_);
    void filter_setFrequency(uint8_t filterNum_, uint8_t freq_);
    void filter_setResonance(uint8_t filterNum_, uint8_t res_);
    void filter_setDrive(uint8_t filterNum_, uint8_t drive_);
    void filter_setDry(uint8_t filterNum_, uint8_t dry_);
    void filter_setWet(uint8_t filterNum_, uint8_t wet_);

    void filter_genTransition(uint8_t filterNum_, FilterTransitionMode mode_, bool activeActive_, bool targetActive_, uint8_t activeType_, uint8_t targetType_);
    void filter_mixTransition(uint8_t filterNum_, float dryFloat, float wetFloat);
    void filter_calculateGenTransition(uint8_t filterNum_);
    void filter_calculateMixTransition(uint8_t filterNum_);

    /* Effect Functions ------------------------------------------ */

    void effect_select(uint8_t effectNum_);
    void effect_reset(uint8_t effectNum_);

    void effect_menuRight();
    void effect_menuLeft();
    void effect_menuUp();
    void effect_menuDown();

    void effect_setActive(uint8_t effectNum_, bool active_);
    void effect_setType(uint8_t effectNum_, uint8_t type_);
    void effect_setAData(uint8_t effectNum_, uint8_t subEffectNum_, uint8_t aData_);
    void effect_setBData(uint8_t effectNum_, uint8_t subEffectNum_, uint8_t bData_);
    void effect_setCData(uint8_t effectNum_, uint8_t subEffectNum_, uint8_t cData_);
    void effect_setDData(uint8_t effectNum_, uint8_t subEffectNum_, uint8_t dData_);
    void effect_setEData(uint8_t effectNum_, uint8_t subEffectNum_, uint8_t eData_);
    void effect_setFData(uint8_t effectNum_, uint8_t subEffectNum_, uint8_t fData_);

    void effect_genTransition(uint8_t effectNum_, EffectTransitionMode mode_, bool activeActive_, bool targetActive_, uint8_t activeType_, uint8_t targetType_);
    void effect_mixTransition(uint8_t effectNum_, float dryFloat_, float wetFloat_);
    void effect_calculateGenTransition(uint8_t effectNum_);
    void effect_calculateMixTransition(uint8_t effectNum_);
    void effect_updateMixFloats(uint8_t effectNum_);

    void effect_cleanMemory(uint8_t effectNum_, uint8_t type_);

    /* Reverb Functions ------------------------------------------ */

    void reverb_select();
    void reverb_reset();

    void reverb_menuRight();
    void reverb_menuLeft();
    void reverb_menuUp();
    void reverb_menuDown();

    void reverb_setActive(bool active_);
    void reverb_setSize(uint8_t size_);
    void reverb_setDecay(uint8_t decay_);
    void reverb_setDamping(uint8_t damping_);
    void reverb_setPreDelay(uint8_t preDelay_);
    void reverb_setSurround(uint8_t surround_);
    void reverb_setDry(uint8_t dry_);
    void reverb_setWet(uint8_t wet_);

    void reverb_genTransition(ReverbTransitionMode mode_, bool activeActive_, bool targetActive_);
    void reverb_mixTransition(float dryFloat, float wetFloat);
    void reverb_calculateGenTransition();
    void reverb_calculateMixTransition();

    /* Lfo Functions --------------------------------------------- */

    void lfo_select(uint8_t lfoNum_);
    void lfo_reset(uint8_t lfoNum_);

    void lfo_menuRight();
    void lfo_menuLeft();
    void lfo_menuUp();
    void lfo_menuDown();

    void lfo_setActive(uint8_t lfoNum_, uint8_t active_);
    void lfo_setType(uint8_t lfoNum_, uint8_t type_);
    void lfo_setRate(uint8_t lfoNum_, uint8_t rate_);
    void lfo_setPhase(uint8_t lfoNum_, uint8_t phase_);
    void lfo_setInvert(uint8_t lfoNum_, bool invert_);
    void lfo_setDepth(uint8_t lfoNum_, uint8_t depth_);

    void lfo_copy();
    void lfo_paste();

    /* Layer Functions ------------------------------------------- */

    void layer_playBeat(uint8_t layerNum_, float fillVolMultiplier_);

    /* Layer Inst Functions -------------------------------------- */

    void layerInst_select(uint8_t layerNum_);
    void layerInst_reset(uint8_t layerNum_);

    void layerInst_menuRight();
    void layerInst_menuLeft();
    void layerInst_menuUp();
    void layerInst_menuDown();

    void layerInst_setInstSelected(uint8_t layerNum_, int16_t inst_);
    void layerInst_setInstLoaded(uint8_t layerNum_);
    void layerInst_setSampleSelected(uint8_t layerNum_, int16_t sample_);
    void layerInst_setSampleLoaded(uint8_t layerNum_);
    void layerInst_clearSampleSector(uint8_t sectorNum_);

    void layerInst_setLevel(uint8_t layerNum_, uint8_t level_);
    void layerInst_setPitch(uint8_t layerNum_, uint8_t pitch_);
    void layerInst_setDirection(uint8_t layerNum_, uint8_t direction_);
    void layerInst_setResolution(uint8_t layerNum_, uint8_t resolution_);
    void layerInst_setStart(uint8_t layerNum_, uint8_t start_);
    void layerInst_setEnd(uint8_t layerNum_, uint8_t end_);
    void layerInst_setTiming(uint8_t layerNum_, uint8_t timing_);
    void layerInst_setProbability(uint8_t layerNum_, uint8_t probability_);

    void layerInst_setLfoLevel(uint8_t layerNum_, uint8_t lfo_);
    void layerInst_setLfoPitch(uint8_t layerNum_, uint8_t lfo_);
    void layerInst_setLfoDirection(uint8_t layerNum_, uint8_t lfo_);
    void layerInst_setLfoResolution(uint8_t layerNum_, uint8_t lfo_);
    void layerInst_setLfoStart(uint8_t layerNum_, uint8_t lfo_);
    void layerInst_setLfoEnd(uint8_t layerNum_, uint8_t lfo_);
    void layerInst_setLfoTiming(uint8_t layerNum_, uint8_t lfo_);
    void layerInst_setLfoProbability(uint8_t layerNum_, uint8_t lfo_);

    void layerInst_setEq(uint8_t layerNum_, uint8_t eq_);
    void layerInst_setFilter(uint8_t layerNum_, uint8_t filter_);
    void layerInst_setEffect(uint8_t layerNum_, uint8_t effect_);
    void layerInst_setReverb(uint8_t layerNum_, uint8_t reverb_);

    void layerInst_calculateMixMode(uint8_t layerNum_);

    void layerInst_setMute(uint8_t layerNum_, bool mute_);
    void layerInst_setFill(uint8_t layerNum_, bool fill_);
    void layerInst_setStyle(uint8_t layerNum_, bool style_);

    void layerInst_copy();
    void layerInst_paste();

    /* Layer Song Functions -------------------------------------- */

    void layerSong_select(uint8_t layerNum_, uint8_t bankNum_);
    void layerSong_reset(uint8_t layerNum_, uint8_t bankNum_);

    void layerSong_menuRight();
    void layerSong_menuLeft();
    void layerSong_menuUp(uint8_t tab_);
    void layerSong_menuDown(uint8_t tab_);

    void layerSong_beatRight();
    void layerSong_beatLeft();

    void layerSong_setBeat(uint8_t layerNum_, uint8_t bankNum_, uint16_t interval_, uint8_t fillType_, uint8_t fillPattern_, uint8_t fillTime_, uint8_t fillLevel_, bool selected_);
    void layerSong_setSelectedBeatFill(uint8_t fillType_, uint8_t fillPattern_, uint8_t fillTime_, uint8_t fillLevel_);
    void layerSong_setSelectedBeatFillTime(uint8_t fillTime_);
    void layerSong_setSelectedBeatFillLevel(uint8_t fillLevel_);
    void layerSong_generateBeat(uint8_t type);
    void layerSong_shiftSelectedBeat(bool direction_);
    void layerSong_resetSelectedBeat();
    void layerSong_resetBeats(uint8_t layerNum_, uint8_t bankNum_, uint16_t startInterval_);
    void layerSong_resetAllBeats(uint8_t layerNum_, uint8_t bankNum_);
    void layerSong_resetPadBank(uint8_t layerNum_, uint8_t bankTab_, uint8_t padBank_);   // custom
    void layerSong_quantizeActiveBeats(uint8_t layerNum_, uint8_t bankNum_);
    void layerSong_arrangeActiveBeats(uint8_t layerNum_, uint8_t bankNum_, bool duplicate_, bool collect_, bool sort_, bool lastFill_);
    void layerSong_calculateLastActiveBeatNum(uint8_t layerNum_, uint8_t bankNum_);
    void layerSong_calculatePlayBeatNum(uint8_t layerNum_, uint8_t bankNum_, uint16_t playInterval_);
    void layerSong_calculateBeatFill(uint8_t layerNum_, uint8_t bankNum_, uint8_t beatNum_, uint8_t fillType_, uint8_t fillPattern, uint8_t fillTime_, uint8_t fillLevel_);
    void layerSong_calculateBeatFillTime(uint8_t layerNum_, uint8_t bankTab_, uint8_t beatNum_, uint8_t fillTime_);
    void layerSong_calculateBeatFillLevel(uint8_t layerNum_, uint8_t bankTab_, uint8_t beatNum_, uint8_t fillLevel_);

    void layerSong_copy();
    void layerSong_paste();

    void layerSong_selectBank(uint8_t bankNum_);
    void layerSong_triggerBank(uint8_t bankNum_);

    /* Play Functions -------------------------------------------- */

    void record();
    void play();
    void stop();
    void reset();

    void triggerStop();
    void triggerReset();

    /* Audio Functions ------------------------------------------- */

    void processAudioBlock(uint32_t* inputBuffer_, uint32_t* outputBuffer_);

    void processAudioReceive(uint32_t* inputtBuffer);
    void processAudioMetronome();
    void processAudioLayer();
    void processVoice(uint8_t i, LayerPlayData& lD, float* targetBuffer);   // custom: one voice of a lane
    void processAudioEq();
    void processAudioFilter();
    void processAudioEffect();
    void processAudioReverb();
    void processAudioSend(uint32_t* outputBuffer);

    float processAudioFilterHelper(uint8_t filterNum_, float audio_);
    float processAudioEffectHelper(uint8_t effectNum_, float audio_);
    float processAudioLpfHelper(uint8_t lpfNum_, float audio_);

    /* Interrupt Functions --------------------------------------- */

    void interruptPlay();

    void interruptMidiTxClock();
    void startMidiTx();

    void interruptSyncInPulse();
    void interruptSyncInGate();

    void interruptTransition();

    void interruptSystemPreset();
    void interruptEncoderPreset();

    void interruptEncoderRead(uint8_t encoder_);

    void interruptFuncButtonRead();

    void interruptLayerKeypadRead();
    void interruptLeftKeypadRead();
    void interruptRightKeypadRead();

    void interruptUpKeyRead();
    void interruptDownKeyRead();
    void interruptLongKeyRead();

    void interruptText();
    void interruptLedEq();
    void interruptSd();
    void interruptBeatSync();
    void interruptLimitAlert();

    /* Debug Functions ------------------------------------------- */

    inline void check(int32_t num_, bool side_, uint8_t line_) {
        uint16_t xPos;
        uint16_t yPos = 30 + (line_ * 10);

        switch (side_) {
            case 0:
                lcd.setAlignment(LEFT);
                xPos = 30;
                break;

            case 1:
                lcd.setAlignment(RIGHT);
                xPos = 930;
                break;
        }

        lcd.setFont(FONT_05x07);
        lcd.setForeColor(WHITE);
        lcd.setBackColor(BLACK);

        lcd.drawNumber(num_, 8, xPos, yPos);
    }
};

// clang-format on

#endif
