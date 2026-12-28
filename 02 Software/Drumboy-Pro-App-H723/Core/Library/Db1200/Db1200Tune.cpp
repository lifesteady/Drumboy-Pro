// DB1200 build: PITCH in whole semitones plus a fine tune in cents (ADD + PITCH). Compiles to
// nothing in the main firmware.
//
// A drum's pitch is its PITCH step (a whole semitone, Db1200Pitch.h) and its fine tune
// (db::tune.fine, cents). Turning PITCH moves a semitone and keeps the cents; ADD + PITCH moves a
// cent and carries into the next semitone, so the two together run smoothly from -24 to +12.
// The engine plays the step's ratio (BeatPlayData::increment) times the drum's fine ratio
// (processVoiceDb), so the fine tune follows the knob while a sound plays, as PITCH does.
#ifdef DB1200_BUILD

#include "Controller.h"
#include "Db1200.h"

namespace db {
__attribute__((section(".RAM_D2"))) Tune tune;
}  // namespace db

using namespace db;

namespace {
constexpr int16_t kCentsLo = ((int16_t)kMinLayerPitch - (int16_t)kSemiZero) * 100;
constexpr int16_t kCentsHi = ((int16_t)kMaxLayerPitch - (int16_t)kSemiZero) * 100;
}  // namespace

void Controller::db_tuneInit() {
    memset((void*)&tune, 0, sizeof(tune));
    for (uint8_t l = 0; l < kPads; l++) tune.ratio[l] = 1.0f;
    tune.fmt = 2;
}

int16_t Controller::db_cents(uint8_t l_) const {
    /// @brief The drum's pitch in cents: its semitone step and its fine tune.
    if (l_ >= kLayerLibrarySize) return 0;
    uint8_t p = layerLibrary[l_].pitch;
    if (p < kMinLayerPitch) p = kMinLayerPitch;
    if (p > kMaxLayerPitch) p = kMaxLayerPitch;
    return (int16_t)(((int16_t)p - (int16_t)kSemiZero) * 100 + tune.fine[l_]);
}

void Controller::db_tuneSet(uint8_t l_, int16_t cents_) {
    /// @brief Puts the drum at cents_ (-2400 .. +1200): the nearest semitone below half way, the rest fine.
    if (l_ >= kLayerLibrarySize) return;
    if (cents_ < kCentsLo) cents_ = kCentsLo;
    if (cents_ > kCentsHi) cents_ = kCentsHi;
    const int16_t semi = (int16_t)((cents_ + 50 + 10000) / 100 - 100);   // floor((c + 50) / 100)
    int16_t fine = (int16_t)(cents_ - semi * 100);                           // -50 .. +49
    int16_t step = (int16_t)kSemiZero + semi;
    if (step > (int16_t)kMaxLayerPitch) { step = kMaxLayerPitch; fine = (int16_t)(cents_ - (step - (int16_t)kSemiZero) * 100); }
    if (step < (int16_t)kMinLayerPitch) { step = kMinLayerPitch; fine = (int16_t)(cents_ - (step - (int16_t)kSemiZero) * 100); }
    const bool fineMoved = (tune.fine[l_] != (int8_t)fine);
    tune.fine[l_] = (int8_t)fine;
    tune.ratio[l_] = exp2f((float)fine * (1.0f / 1200.0f));
    const bool stepMoved = (layerLibrary[l_].pitch != (uint8_t)step);
    layerInst_setPitch(l_, (uint8_t)step);   // (redraws the knob when the step moves)
    if (fineMoved && !stepMoved && (menu == LAYER_INST_0_MENU) && (selectedLayerNum == (int8_t)l_)) lcd_drawLayerInst_PitchData(l_);
    if (page == PAGE_SP) page_markDirty(PAGE_SP);
}

void Controller::db_tuneStep(uint8_t l_, int8_t dir_, bool fine_) {
    /// @brief The PITCH knob: a semitone a click (the cents stay), or with ADD a cent a click.
    if (l_ >= kLayerLibrarySize) return;
    db_tuneSet(l_, (int16_t)(db_cents(l_) + dir_ * (fine_ ? 1 : 100)));
}

void Controller::db_tuneReset(uint8_t l_) {
    if (l_ >= kLayerLibrarySize) return;
    tune.fine[l_] = 0;
    tune.ratio[l_] = 1.0f;
}

void Controller::db_pitchLoad(uint8_t l_, uint8_t raw_) {
    /// @brief A drum's PITCH from a file being loaded (after its extension area: tune.fmt, tune.fine).
    if (l_ >= kLayerLibrarySize) return;
    if (tune.fmt == 2) {
        const int8_t f = tune.fine[l_];
        uint8_t p = raw_;
        if (p < kMinLayerPitch) p = kMinLayerPitch;
        if (p > kMaxLayerPitch) p = kMaxLayerPitch;
        layerInst_setPitch(l_, p);
        tune.fine[l_] = f;
        tune.ratio[l_] = exp2f((float)f * (1.0f / 1200.0f));
        return;
    }
    tune.fine[l_] = 0;
    db_tuneSet(l_, oldCents(raw_, tune.fmt));   // an older file: the same pitch, as semitones + cents
}

uint8_t Controller::db_pitchConvert(uint8_t raw_) const {
    /// @brief A bank's PITCH step from a file being loaded: the nearest semitone (banks keep no cents).
    if (tune.fmt != 2) {
        const int16_t c = oldCents(raw_, tune.fmt);
        raw_ = (uint8_t)((int16_t)kSemiZero + ((c >= 0) ? (c + 50) / 100 : -((-c + 50) / 100)));
    }
    if (raw_ < kMinLayerPitch) raw_ = kMinLayerPitch;
    if (raw_ > kMaxLayerPitch) raw_ = kMaxLayerPitch;
    return raw_;
}

void Controller::db_tuneEncode(uint8_t* d_) {
    for (uint8_t l = 0; l < kPads; l++) d_[extAddr(kExtVinyl + l)] = (uint8_t)tune.fine[l];
    d_[extAddr(kExtVinyl + 11)] = kTuneFileMark;
}

void Controller::db_tuneDecode(const uint8_t* d_, bool ext_) {
    /// @brief The file's extension area (ext_: it has one): which PITCH steps it has, and its cents.
    if (ext_ && (d_[extAddr(kExtVinyl + 11)] == kTuneFileMark)) {
        tune.fmt = 2;
        for (uint8_t l = 0; l < kPads; l++) {
            int8_t f = (int8_t)d_[extAddr(kExtVinyl + l)];
            if ((f < -50) || (f > 49)) f = 0;
            tune.fine[l] = f;
        }
        return;
    }
    tune.fmt = (ext_ && (d_[extAddr(kExtMaster)] == kChopFileMark)) ? 1 : 0;
    for (uint8_t l = 0; l < kPads; l++) tune.fine[l] = 0;
}

void Controller::db_drawPitch(uint8_t l_) {
    /// @brief Knob 6's value: semitones and cents, "-6.00" / "+0.37".
    const int16_t c = db_cents(l_);
    const int16_t m = (c < 0) ? (int16_t)-c : c;
    char t[16];
    snprintf(t, sizeof(t), "%c%d.%02d", (c < 0) ? '-' : ((c > 0) ? '+' : ' '), m / 100, m % 100);
    char v[16];
    snprintf(v, sizeof(v), "%10s", t);
    lcd.drawText(v, kMenuDataTextSize, kMenuDataX[5], kMenuDataY[5]);
}

#endif  // DB1200_BUILD
