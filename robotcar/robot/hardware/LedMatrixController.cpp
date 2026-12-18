#include "LedMatrixController.h"
#include <pigpio.h>
#include <chrono>
#include <thread>
#include <cstdlib>
#include <QDebug>

namespace rc {

static const uint8_t PAT_FORWARD[16] = {
    0x18,0x3C,0x7E,0xFF,0x18,0x18,0x18,0x18,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
static const uint8_t PAT_BACK[16] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x18,0x18,0x18,0x18,0xFF,0x7E,0x3C,0x18
};
static const uint8_t PAT_LEFT[16] = {
    0x08,0x0C,0x0E,0xFF,0xFF,0x0E,0x0C,0x08,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
static const uint8_t PAT_RIGHT[16] = {
    0x10,0x30,0x70,0xFF,0xFF,0x70,0x30,0x10,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
static const uint8_t PAT_SMILE[16] = {
    0x3C,0x42,0xA5,0x81,0xA5,0x99,0x42,0x3C,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
static const uint8_t PAT_STOP[16] = {
    0x7E,0x42,0x42,0x42,0x42,0x42,0x42,0x7E,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
static const uint8_t PAT_BLANK[16] = {0};

static void nop() { std::this_thread::sleep_for(std::chrono::microseconds(30)); }

LedMatrixController::LedMatrixController(int sclkPin, int dioPin,
                                         bool rotate90, bool mirrorH,
                                         bool mirrorV, int offsetCols)
    : sclk_(sclkPin), dio_(dioPin) {
    if (gpioInitialise() < 0) { qWarning() << "pigpio init failed (led)"; return; }
    gpioSetMode(sclk_, PI_OUTPUT);
    gpioSetMode(dio_,  PI_OUTPUT);
    gpioWrite(sclk_, 1);
    gpioWrite(dio_,  1);
    initialized_ = true;
    transform_.rotate90  = rotate90;
    transform_.mirrorH   = mirrorH;
    transform_.mirrorV   = mirrorV;
    transform_.offsetCols = offsetCols;

    if (const char* env = std::getenv("ROBOT_LED_ROT90")) transform_.rotate90 = (std::atoi(env) != 0);
    if (const char* env = std::getenv("ROBOT_LED_MIRROR_H")) transform_.mirrorH = (std::atoi(env) != 0);
    if (const char* env = std::getenv("ROBOT_LED_MIRROR_V")) transform_.mirrorV = (std::atoi(env) != 0);
    if (const char* env = std::getenv("ROBOT_LED_OFFSET")) transform_.offsetCols = std::atoi(env);

    qInfo() << "LedMatrix sclk=" << sclk_ << " dio=" << dio_
            << "rotate90=" << transform_.rotate90
            << "mirrorH=" << transform_.mirrorH
            << "mirrorV=" << transform_.mirrorV
            << "offset=" << transform_.offsetCols;
    showIdle();
}

LedMatrixController::~LedMatrixController() = default;

void LedMatrixController::start() {
    gpioWrite(dio_, 1); nop();
    gpioWrite(sclk_, 1); nop();
    gpioWrite(dio_, 0); nop();
    gpioWrite(sclk_, 0); nop();
}

void LedMatrixController::sendByte(uint8_t b) {
    for (int i = 0; i < 8; ++i) {
        gpioWrite(dio_, (b >> i) & 1); nop();
        gpioWrite(sclk_, 1); nop();
        gpioWrite(sclk_, 0); nop();
    }
}

void LedMatrixController::end() {
    gpioWrite(sclk_, 0); nop();
    gpioWrite(dio_,  0); nop();
    gpioWrite(sclk_, 1); nop();
    gpioWrite(dio_,  1); nop();
}

// 8 байт на половину матрицы (TM1637: 2 байта на цифру, 4 цифры = 8 байт).
// out[0..7]  — левая половина, out[8..15] — правая половина.
// Бит 0 в байте — верхний ряд, старший бит — нижний.

static uint8_t getBit(const uint8_t m[16], int half, int col, int row) {
    return (m[half * 8 + col] >> row) & 1;
}

static void setBit(uint8_t m[16], int half, int col, int row) {
    m[half * 8 + col] |= static_cast<uint8_t>(1u << row);
}

// поворот на 90° по часовой стрелке
static void rotate90CW(const uint8_t in[16], uint8_t out[16]) {
    for (int i = 0; i < 16; ++i) out[i] = 0;
    for (int half = 0; half < 2; ++half)
        for (int col = 0; col < 8; ++col)
            for (int row = 0; row < 8; ++row)
                if (getBit(in, half, col, row))
                    setBit(out, half, 7 - row, col);
}

static void mirrorH(const uint8_t in[16], uint8_t out[16]) {
    for (int i = 0; i < 16; ++i) out[i] = 0;
    for (int half = 0; half < 2; ++half)
        for (int col = 0; col < 8; ++col)
            for (int row = 0; row < 8; ++row)
                if (getBit(in, half, col, row))
                    setBit(out, half, 7 - col, row);
}

static void mirrorV(const uint8_t in[16], uint8_t out[16]) {
    for (int i = 0; i < 16; ++i) out[i] = 0;
    for (int half = 0; half < 2; ++half)
        for (int col = 0; col < 8; ++col)
            for (int row = 0; row < 8; ++row)
                if (getBit(in, half, col, row))
                    setBit(out, half, col, 7 - row);
}

static void shiftCols(const uint8_t in[16], uint8_t out[16], int offset) {
    for (int i = 0; i < 16; ++i) out[i] = 0;
    for (int half = 0; half < 2; ++half)
        for (int col = 0; col < 8; ++col) {
            int dst = col + offset;
            if (dst >= 0 && dst < 8) out[half * 8 + dst] = in[half * 8 + col];
        }
}

void LedMatrixController::display(const uint8_t pattern[16]) {
    if (!initialized_) return;

    uint8_t a[16], b[16], buf[16];
    for (int i = 0; i < 16; ++i) a[i] = pattern[i];

    if (transform_.rotate90) {
        rotate90CW(a, b);
        for (int i = 0; i < 16; ++i) a[i] = b[i];
    }
    if (transform_.mirrorH) {
        mirrorH(a, b);
        for (int i = 0; i < 16; ++i) a[i] = b[i];
    }
    if (transform_.mirrorV) {
        mirrorV(a, b);
        for (int i = 0; i < 16; ++i) a[i] = b[i];
    }
    shiftCols(a, buf, transform_.offsetCols);

    start();
    sendByte(0x40);
    end();
    start();
    sendByte(0xC0);
    for (int i = 0; i < 16; ++i) sendByte(buf[i]);
    end();
    start();
    sendByte(0x8A);
    end();
}

void LedMatrixController::showDirection(MoveDirection d) {
    switch (d) {
        case MoveDirection::Forward:  display(PAT_FORWARD); break;
        case MoveDirection::Backward: display(PAT_BACK);    break;
        case MoveDirection::Left:     display(PAT_LEFT);    break;
        case MoveDirection::Right:    display(PAT_RIGHT);   break;
        case MoveDirection::Stop:     showStop();           break;
    }
}

void LedMatrixController::showIdle()   { display(PAT_SMILE); }
void LedMatrixController::showStop()   { display(PAT_STOP);  }
void LedMatrixController::showBlank()  { display(PAT_BLANK); }

void LedMatrixController::showAllOn() {
    uint8_t all[16];
    for (auto& b : all) b = 0xFF;
    display(all);
}

void LedMatrixController::showPattern(int pattern) {
    static const uint8_t PAT_HEART[16] = {
        0x00,0x0A,0x1F,0x1E,0x1E,0x0E,0x04,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
    };
    static const uint8_t PAT_CHECK[16] = {
        0x01,0x03,0x07,0x0E,0x1C,0x38,0x70,0xE0,
        0xC0,0x80,0x80,0x00,0x00,0x00,0x00,0x00
    };
    static const uint8_t PAT_DIAG[16] = {
        0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,
        0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF
    };
    static const uint8_t PAT_BORDER[16] = {
        0xFF,0x81,0x81,0x81,0x81,0x81,0x81,0x81,
        0x81,0x81,0x81,0x81,0x81,0x81,0x81,0xFF
    };
    switch (pattern) {
        case 1: display(PAT_HEART);   break;
        case 2: display(PAT_CHECK);   break;
        case 3: display(PAT_DIAG);    break;
        case 4: display(PAT_BORDER);  break;
        case 5: display(PAT_SMILE);   break;
        case 6: display(PAT_STOP);    break;
        default: display(PAT_BLANK);  break;
    }
}
void LedMatrixController::blink()      {
    display(PAT_STOP);
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    display(PAT_BLANK);
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
}

}
