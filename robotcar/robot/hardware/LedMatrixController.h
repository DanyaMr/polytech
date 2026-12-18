#pragma once

#include "../../common/Interfaces.h"
#include "../Config.h"

namespace rc {

class LedMatrixController : public ILedIndicator {
public:
    LedMatrixController(int sclkPin, int dioPin,
                        bool rotate90 = false, bool mirrorH = false,
                        bool mirrorV = false, int offsetCols = 0);
    ~LedMatrixController() override;

    void showDirection(MoveDirection d) override;
    void showIdle()   override;
    void showStop()   override;
    void blink()      override;

    void showPattern(int pattern);
    void showAllOn();
    void showBlank();

private:
    void start();
    void sendByte(uint8_t b);
    void end();
    void display(const uint8_t pattern[16]);

    struct Transform {
        bool rotate90{false};
        bool mirrorH{false};
        bool mirrorV{false};
        int  offsetCols{0};
    };

    int sclk_;
    int dio_;
    bool initialized_{false};
    Transform transform_{};
};

}
