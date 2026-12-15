// DB1200 build, step 4: the sequencer, with the SP-1200's feel. Compiles to nothing in the main
// firmware (no DB1200_BUILD).
//
// It is the Drumboy's own sequencer (recording, overdub, note repeat, song mode, files) with the
// SP's ways on top. See Db1200.h for the list. The parts here:
//   - SEGMENTS: the 5 sequences each keep their own length in bars. rhythm.bar and songInterval
//     always belong to the segment on screen (activeSongBank), so everything that reads them
//     (drawing, recording, the loop end) follows it. Switching segments (SONG + pad, song mode,
//     loading) sets them; the bars of all 5 are saved in the project file.
//   - SP SWING and AUTO-CORRECT: the knobs step through the SP's settings only.
//   - TAP / REPEAT: the SP's button, on the REPT key.
#ifdef DB1200_BUILD

#include "Controller.h"
#include "Db1200.h"

static_assert(db::kSegCount == kBankLibrarySize, "one DB1200 segment per sequence");
static_assert(kExtMaster + 2 + db::kSegCount <= kExtUsed, "segment bars fit the extension area");
static_assert(kMaxBar <= 15, "segment bars fit a byte check");

namespace db {
// In RAM_D2 (RAM_D1 is full). NOLOAD: set up by db_seqInit at start-up.
__attribute__((section(".RAM_D2"))) Seq seq;
}  // namespace db

void Controller::db_seqInit() {
    for (uint8_t b = 0; b < db::kSegCount; b++) db::seq.bars[b] = rhythm.bar;
    db::seq.tap = 0;
    db::seq.toggled = 0;
}

static uint8_t segBarsOk(uint8_t v_, uint8_t measure_, uint8_t fallback_) {
    /// @brief A segment length that the sequencer can hold (1..kMaxBar, and no more measures than the cap).
    if ((v_ < kMinBar) || (v_ > kMaxBar) || ((uint16_t)v_ * measure_ > kMaxSongMeasureTotal)) return fallback_;
    return v_;
}

uint16_t Controller::db_segLen(uint8_t b_) const {
    const uint8_t bars = (b_ < db::kSegCount) ? db::seq.bars[b_] : rhythm.bar;
    return (uint16_t)(kMeasureInterval * rhythm.measure * bars);
}

void Controller::db_segUse(bool isr_) {
    /// @brief rhythm.bar and songInterval follow the active segment. Safe in the sequencer interrupt
    /// (only numbers change); the main loop redraws. The last hit of each drum in this segment
    /// ends at the segment's end (fills and drawing use it).
    (void)isr_;
    const uint8_t b = (activeSongBank < db::kSegCount) ? activeSongBank : 0;
    const uint8_t bars = segBarsOk(db::seq.bars[b], rhythm.measure, rhythm.bar);
    db::seq.bars[b] = bars;
    rhythm.bar = bars;
    calculateSongInterval();
    lcd_calculateSongX();
    for (uint8_t l = 0; l < kLayerLibrarySize; l++) {
        Bank& bank = layerLibrary[l].bankLibrary[b];
        if (bank.lastActiveBeatNum >= 0) bank.beatLibrary[bank.lastActiveBeatNum].setEndInterval(songInterval);
    }
}

void Controller::db_segSet(uint8_t b_, bool isr_) {
    /// @brief Main loop: segment b_ becomes the one that plays and shows (layerSong_selectBank calls
    /// this first; it then redraws the lanes when the segment is another one).
    (void)isr_;
    if (b_ >= db::kSegCount) return;
    const uint16_t was = songInterval;
    const uint8_t keep = activeSongBank;
    HAL_NVIC_DisableIRQ(TIM15_IRQn);
    activeSongBank = b_;
    db_segUse(false);
    if (playInterval >= songInterval) playInterval = (uint16_t)(playInterval % songInterval);   // a shorter segment: same place in its bar
    activeSongBank = keep;   // layerSong_selectBank switches it (and redraws) itself
    HAL_NVIC_EnableIRQ(TIM15_IRQn);
    if (songInterval != was) {
        lcd_drawMeasureBar();
        if (b_ == activeSongBank) for (uint8_t l = 0; l < kLayerLibrarySize; l++) lcd_drawSong(l, activeSongBank);
        db_segRedraw();
    }
}

void Controller::db_segRedraw() {
    /// @brief The BAR knob shows the active segment's length.
    if (menu == RHYTHM_MENU) lcd_drawRhythm_BarData();
    page_markDirty(PAGE_SONG);
}

void Controller::db_segClamp() {
    /// @brief After a MEASURE change: a segment too long for the new time signature gets shorter.
    for (uint8_t b = 0; b < db::kSegCount; b++) {
        uint8_t v = db::seq.bars[b];
        if (v < kMinBar) v = kMinBar;
        if (v > kMaxBar) v = kMaxBar;
        while ((v > kMinBar) && ((uint16_t)v * rhythm.measure > kMaxSongMeasureTotal)) v--;
        db::seq.bars[b] = v;
    }
}

void Controller::db_seqEncode(uint8_t* d_) {
    d_[extAddr(kExtMaster + 1)] = db::kSegFileMark;
    for (uint8_t b = 0; b < db::kSegCount; b++) d_[extAddr(kExtMaster + 2 + b)] = db::seq.bars[b];
}

void Controller::db_seqDecode(const uint8_t* d_) {
    /// @brief A project's segment lengths. Older projects (and the main firmware's): every segment
    /// gets the project's BAR, as before.
    const bool has = (d_[extAddr(0)] == kExtFileMark) && (d_[extAddr(kExtMaster + 1)] == db::kSegFileMark);
    for (uint8_t b = 0; b < db::kSegCount; b++)
        db::seq.bars[b] = has ? segBarsOk(d_[extAddr(kExtMaster + 2 + b)], rhythm.measure, rhythm.bar) : rhythm.bar;
}

uint32_t Controller::db_songTicks(uint8_t upTo_, uint32_t* bars_) const {
    /// @brief Length of song steps 0 .. upTo_-1, each segment at its own length.
    uint32_t t = 0, bars = 0;
    for (uint8_t k = 0; (k < upTo_) && (k < kSongMaxSteps); k++) {
        const uint8_t b = songSteps[k] & 0x0F;
        const uint32_t r = (songSteps[k] >> 4) + 1;
        t += r * db_segLen(b);
        bars += r * ((b < db::kSegCount) ? db::seq.bars[b] : rhythm.bar);
    }
    if (bars_) *bars_ = bars;
    return t;
}

void Controller::db_swingStep(int8_t dir_) {
    /// @brief SWING knob: the SP's 50 / 54 / 58 / 63 / 67 / 71 %. A value from an older project
    /// moves to the next SP step in the direction turned.
    const uint8_t s = rhythm.swing;
    if (dir_ > 0) {
        for (uint8_t i = 0; i < db::kSwingCount; i++)
            if (db::kSwingSteps[i] > s) { rhythm_setSwing(db::kSwingSteps[i]); return; }
    } else {
        for (int8_t i = db::kSwingCount - 1; i >= 0; i--)
            if (db::kSwingSteps[i] < s) { rhythm_setSwing(db::kSwingSteps[i]); return; }
    }
}

uint8_t Controller::db_quantStep(uint8_t q_, bool up_) const {
    /// @brief AUTO-CORRECT (QUANTIZE) knob: 1/8, 1/8T, 1/16, 1/16T, 1/32, 1/32T, HI-RES. Right = finer.
    for (uint8_t i = 0; i < db::kQuantCount; i++) {
        if (db::kQuantOrder[i] != q_) continue;
        if (up_) return (i < db::kQuantCount - 1) ? db::kQuantOrder[i + 1] : q_;
        return (i > 0) ? db::kQuantOrder[i - 1] : q_;
    }
    return db::kQuantOrder[2];   // a grid the SP doesn't have (from an older project): 1/16
}

void Controller::db_tapToggle() {
    /// @brief ADD + REPT: the key flips between TAP and REPEAT, like the SP's TAP / REPEAT button.
    db::seq.tap = db::seq.tap ? 0 : 1;
    db::seq.toggled = 1;
    undo_showText(db::seq.tap ? "TAP  " : "REPT ");
}

void Controller::db_tapHit() {
    /// @brief TAP mode, REPT key pressed: the last pad you played sounds, at the pad velocity, and is
    /// recorded at this moment (auto-correct and swing as for a pad) while REC is on.
    const uint8_t l = (lastPadLayer < kLayerLibrarySize) ? lastPadLayer : 0;
    const uint8_t v = vel_pad();
    if ((!liveSilent(l)) && (padPlayable(l))) layer_playBeat(l, vel_gain(v));
    if (!recordActive) return;
    undo_checkpoint(UNDO_RECORD);
    if (!metronome.precountState) {
        recordVel = v;
        layerSong_recordBeat(l, activeSongBank, groove_unswing(l, playInterval), 0, 0, 0, 0, true);
        recordVel = 16;
    } else {
        precountPendingBeat[l] = true;
        precountPendingVel[l] = v;
    }
}

#endif  // DB1200_BUILD
