#include "vex.h"
using namespace vex;

int main() {
    motor leftWheel(PORT1, false);
    motor rightWheel(PORT6, true);
    motor claw(PORT4, false);
    motor lift(PORT10, false);
    drivetrain chassis(leftWheel, rightWheel, 200, 145.4, 101.6, mm, 1);

    chassis.setDriveVelocity(20, percentUnits::pct);
    chassis.setTurnVelocity(15, percentUnits::pct);
    chassis.setStopping(brake);
    lift.setVelocity(40, percentUnits::pct);
    lift.setStopping(hold);
    lift.setTimeout(1300, msec);
    claw.setMaxTorque(50, percentUnits::pct);

    // Опускаем стрелу и раскрываем клешню.
    lift.spin(reverse, 30, percentUnits::pct);
    wait(550, msec);
    lift.stop();

    claw.spin(reverse, 30, percentUnits::pct);
    wait(300, msec);
    claw.stop(hold);

    // Подъезжаем к банке, зажимаем её и поднимаем.
    chassis.driveFor(forward, 150, mm);
    claw.spin(forward, 50, percentUnits::pct);
    wait(400, msec);
    lift.spinFor(forward, 60, degrees);

    // Поворачиваем направо и едем задним ходом.
    chassis.turnFor(right, 90, degrees);
    chassis.setDriveVelocity(15, percentUnits::pct);
    chassis.driveFor(reverse, 100, mm);

    // Ставим банку, разжимаем клешню и отъезжаем.
    lift.spinFor(reverse, 60, degrees);
    claw.spin(reverse, 30, percentUnits::pct);
    wait(350, msec);
    claw.stop(hold);
    chassis.driveFor(reverse, 100, mm);

    return 0;
}
