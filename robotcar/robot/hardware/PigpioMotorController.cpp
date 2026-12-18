#include "PigpioMotorController.h"
#include <pigpio.h>
#include <QThread>
#include <QDebug>

namespace rc {

PigpioMotorController::PigpioMotorController(const Config& cfg) : cfg_(cfg),
    leftFront_{  {cfg.leftFront.in1,  cfg.leftFront.in2,  cfg.leftFront.pwm,  cfg.leftFront.reverse,  cfg.leftFront.dutyScale,  cfg.leftFront.oneWay},  -1},
    leftRear_{   {cfg.leftRear.in1,   cfg.leftRear.in2,   cfg.leftRear.pwm,   cfg.leftRear.reverse,   cfg.leftRear.dutyScale,   cfg.leftRear.oneWay},   -1},
    rightFront_{ {cfg.rightFront.in1, cfg.rightFront.in2, cfg.rightFront.pwm, cfg.rightFront.reverse, cfg.rightFront.dutyScale, cfg.rightFront.oneWay}, -1},
    rightRear_{  {cfg.rightRear.in1,  cfg.rightRear.in2,  cfg.rightRear.pwm,  cfg.rightRear.reverse,  cfg.rightRear.dutyScale,  cfg.rightRear.oneWay},  -1},
    trimPct_(cfg.motorTrimPct),
    trimBackPct_(cfg.motorTrimBackPct)
{
    if (gpioInitialise() < 0) {
        qWarning() << "pigpio init failed";
        return;
    }
    auto initMotor = [f = cfg_.pwmFreqHz](Motor& m) {
        gpioSetMode(m.pins.in1, PI_OUTPUT);
        gpioSetMode(m.pins.in2, PI_OUTPUT);
        gpioSetMode(m.pins.pwm, PI_OUTPUT);
        gpioWrite(m.pins.in1, 0);
        gpioWrite(m.pins.in2, 0);
        int actualFreq = gpioSetPWMfrequency(m.pins.pwm, f);
        int actualRange = gpioSetPWMrange(m.pins.pwm, 255);
        gpioPWM(m.pins.pwm, 0);
        m.pwmHandle = -2;
        qInfo() << "Motor init: IN1=" << m.pins.in1 << "IN2=" << m.pins.in2
                << "PWM=" << m.pins.pwm << "reverse=" << m.pins.reverse
                << "oneWay=" << m.pins.oneWay << "dutyScale=" << m.pins.dutyScale
                << "freq=" << actualFreq << "range=" << actualRange;
    };
    initMotor(leftFront_);
    initMotor(leftRear_);
    initMotor(rightFront_);
    initMotor(rightRear_);
    initialized_ = true;
}

PigpioMotorController::~PigpioMotorController() {
    if (initialized_) stop();
}

// forward=true  -> колесо едет ВПЕРЁД по глобальной оси
// Значения IN1/IN2 вычисляются из флага reverse, поэтому таблиц направлений нет.
void PigpioMotorController::applyMotor(Motor& m, bool forward, int dutyPercent) {
    applyMotorRaw(m, forward, dutyPercent * 255);
}

// dutyRaw уже в единицах PWM (0..255) — точность не теряется на округлении.
void PigpioMotorController::applyMotorRaw(Motor& m, bool forward, int dutyRaw) {
    bool fwd = forward != m.pins.reverse;

    // oneWay: мотор физически не крутится в эту сторону (обрыв на IN2).
    // Вместо попытки ехать переключаем его в свободный ход,
    // чтобы колесо катилось, а не тормозило и не грело H-мост.
    if (m.pins.oneWay && !fwd) {
        gpioWrite(m.pins.in1, 0);
        gpioWrite(m.pins.in2, 0);
        gpioPWM(m.pins.pwm, 0);
        return;
    }

    int in1Val = fwd ? 1 : 0;
    int in2Val = fwd ? 0 : 1;

    // dutyScale позволяет поднять мощность конкретного слабого мотора,
    // не трогая общую скорость робота.
    int scaled = dutyRaw * m.pins.dutyScale / 100;
    if (scaled > 255) scaled = 255;
    if (scaled < 0)   scaled = 0;

    int r1 = gpioWrite(m.pins.in1, in1Val);
    int r2 = gpioWrite(m.pins.in2, in2Val);
    int r3 = gpioPWM(m.pins.pwm, scaled);
    if (r1 < 0 || r2 < 0 || r3 < 0) {
        qWarning() << "GPIO error: PWM" << m.pins.pwm << "IN1" << m.pins.in1
                   << "IN2" << m.pins.in2 << "rc=" << r1 << r2 << r3;
    }
}

int PigpioMotorController::clampDuty(int duty) const {
    if (duty > 255) duty = 255;
    if (duty < 0)   duty = 0;
    return duty;
}

// trim > 0 добавляет мощность левой стороне и снимает с правой
// (используется, если правая сторона быстрее и робот уводит вбок).
void PigpioMotorController::setTrim(int pct) {
    if (pct < -50) pct = -50;
    if (pct > 50)  pct = 50;
    trimPct_.store(pct);
}

// Отдельный трим для заднего хода: при езде назад одно колесо не тянет
// (oneWay), поэтому баланс сторон при развороте отличается от прямого.
void PigpioMotorController::setTrimBack(int pct) {
    if (pct < -50) pct = -50;
    if (pct > 50)  pct = 50;
    trimBackPct_.store(pct);
}

// При прямом ходе стороны получают разный duty, поэтому робот идёт ровно.
// В повороте коррекция не применяется: там стороны крутятся в разные стороны,
// и подстройка только сбивала бы угол.
void PigpioMotorController::setAll(int duty, bool forward) {
    int t = forward ? trimPct_.load() : trimBackPct_.load();
    // Считаем сразу в единицах PWM (0..255), не округляя до целого процента:
    // иначе при duty 27% трим 1-3% терялся в целочисленном делении.
    int base     = duty * 255 / 100;
    int leftDuty  = clampDuty(base + base * t / 100);
    int rightDuty = clampDuty(base - base * t / 100);
    applyMotorRaw(leftFront_,  forward, leftDuty);
    applyMotorRaw(leftRear_,   forward, leftDuty);
    applyMotorRaw(rightFront_, forward, rightDuty);
    applyMotorRaw(rightRear_,  forward, rightDuty);
}

// Дифференциальный поворот: левая и правая стороны задаются независимо.
// Влево  = левая сторона назад,  правая вперёд
// Вправо = левая сторона вперёд, правая назад
void PigpioMotorController::setTurn(int duty, bool left) {
    int raw = duty * 255 / 100;
    applyMotorRaw(leftFront_,  !left, raw);
    applyMotorRaw(leftRear_,   !left, raw);
    applyMotorRaw(rightFront_, left, raw);
    applyMotorRaw(rightRear_,  left, raw);
}

void PigpioMotorController::move(MoveDirection dir, uint8_t speedPct) {
    if (!initialized_) return;
    int duty = speedPct == 0 ? cfg_.defaultDuty : speedPct;
    if (duty > 100) duty = 100;
    switch (dir) {
        case MoveDirection::Forward:  setAll(duty, true);  break;
        case MoveDirection::Backward: setAll(duty, false); break;
        case MoveDirection::Left:     setTurn(duty, true);  break;
        case MoveDirection::Right:    setTurn(duty, false); break;
        case MoveDirection::Stop:     stop();              break;
    }
}

void PigpioMotorController::stop() {
    if (!initialized_) return;
    for (auto* m : {&leftFront_, &leftRear_, &rightFront_, &rightRear_}) {
        gpioWrite(m->pins.in1, 0);
        gpioWrite(m->pins.in2, 0);
        gpioPWM(m->pins.pwm, 0);
    }
}

void PigpioMotorController::turn90(bool left, uint16_t msDuration) {
    if (!initialized_) return;
    setTurn(cfg_.defaultDuty, left);
    QThread::msleep(msDuration);
    stop();
}

}
