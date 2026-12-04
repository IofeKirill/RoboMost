'use strict';

const assert = require('node:assert/strict');
const {readFileSync} = require('node:fs');
const path = require('node:path');
const {test} = require('node:test');
const {runInNewContext} = require('node:vm');
const {electronics} = require('../runtime/zmrobo3d/simulator3d/arduino-uno.cjs');

const browser = readFileSync(path.join(__dirname, '../resources/simulator3d/app.js'), 'utf8');
function section(start, end) {
    const first = browser.indexOf(start), last = browser.indexOf(end, first + start.length);
    assert(first >= 0 && last > first, `Missing browser section: ${start}`);
    return browser.slice(first, last);
}

class Vec3 {
    constructor(x = 0, y = 0, z = 0) { Object.assign(this, {x, y, z}); }
    clone() { return new Vec3(this.x, this.y, this.z); }
    vsub(other) { return new Vec3(this.x - other.x, this.y - other.y, this.z - other.z); }
    vadd(other) { return new Vec3(this.x + other.x, this.y + other.y, this.z + other.z); }
    scale(multiplier) { return new Vec3(this.x * multiplier, this.y * multiplier, this.z * multiplier); }
}

const {WaterRobotRuntime, waterUnoPins, unoPinGroups, UNO} = runInNewContext([
    section('  var uno_robot_wiring_default =', '  // ../simulator/catalog/hardware.json'),
    section('  function waterManipulatorPorts(', '  var BELT_REDUCTION'),
    section('  // src/water-runtime.js', '  // src/aqua-session.js'),
    '({WaterRobotRuntime, waterUnoPins, unoPinGroups, UNO});'
].join('\n'), {Vec3});

function runtime(controller, ports) {
    const chassis = {vectorToWorldFrame: (value) => value, vectorToLocalFrame: (value) => value, velocity: new Vec3()};
    const paddle = () => ({omega: 0, rotation: Math.PI, spec: {rpm: 80}, power: 1});
    const craft = {chassis, electronics: [{id: 'controller', failed: false}], paddles: [paddle(), paddle()], setDrive() {}};
    const profile = {controller, ports, devices: {}, water: {paddleWheels: [{}, {}]}};
    return new WaterRobotRuntime({craft, profile});
}

function step(robot, seconds) {
    for (let frame = 0; frame < Math.ceil(seconds * 240); frame++) {
        robot.prepareStep(1 / 240);
        robot.afterStep(1 / 240);
    }
}

test('water EV3 connects four ports and completes bounded auxiliary motor moves through the native API', () => {
    const robot = runtime('EV3', [2, 3]);
    assert.deepEqual(Array.from(robot.options.motorPorts), [2, 3, 1, 4]);
    const command = (...args) => robot.call('water_ev3', args);
    command('motor_target', 'A', 110, 50, 1);
    assert.equal(command('motor_busy', 'A'), true);
    step(robot, 1.6);
    assert.equal(command('motor_busy', 'A'), false);
    assert(Math.abs(command('encoder', 'A') - 110) < 1e-6);
    assert.equal(command('encoder', 'C'), 180);
    command('motor', 'D', 100);
    step(robot, 0.5);
    assert.equal(robot.cargoCommand().grip, 1);
    assert.equal(command('encoder', 'D'), 180);
    command('motor', 'D', -100);
    step(robot, 0.2);
    command('motor_stop', 'D', 1);
    const grip = robot.cargoCommand().grip;
    step(robot, 0.5);
    assert(grip > 0.4 && grip < 0.6);
    assert.equal(robot.cargoCommand().grip, grip);
});

test('water ZMROBO supports normal numeric motor commands and encoder targets for both actuators', () => {
    const robot = runtime('E6', [1, 3]);
    assert.equal(robot.call('contains', ['encoders', 2]), true);
    assert.equal(robot.call('contains', ['encoders', 4]), true);
    robot.call('motor', [2, 100]);
    robot.call('set', ['targets', 2, 45]);
    step(robot, 0.5);
    assert.equal(robot.call('contains', ['targets', 2]), false);
    assert.equal(robot.call('get', ['encoders', 2]), 45);
    robot.call('set', ['encoders', 2, 0]);
    assert.equal(robot.call('get', ['encoders', 2]), 0);
    assert.equal(robot.cargoCommand().extension, 0.25);
    robot.call('motor', [4, 100]);
    robot.call('set', ['targets', 4, 360]);
    step(robot, 0.5);
    assert.equal(robot.call('contains', ['targets', 4]), false);
    assert.equal(robot.cargoCommand().grip, 1);
    const rewired = runtime('E6', [2, 4]);
    assert.deepEqual(Array.from(rewired.options.motorPorts), [2, 4, 1, 3]);
});

test('old Uno layouts acquire two unique servo pins and actual AVR pulses reach the water manipulator', () => {
    const stock = waterUnoPins({line3: '', line4: '', grip: '', lift: ''});
    assert.equal(stock.grip, 'D9');
    assert.equal(stock.lift, 'D10');
    const rewired = waterUnoPins({...stock, leftEnable: 'D9', grip: '', line3: 'A0', line4: 'A1'});
    assert.equal(rewired.leftEnable, 'D9');
    assert.equal(rewired.grip, 'D3');
    assert.equal(rewired.lift, 'D10');
    assert.equal(rewired.line3, '');
    assert.equal(rewired.line4, '');
    const shownPins = Array.from(unoPinGroups(true), ([, , entries]) => Array.from(entries, ([id]) => id)).flat();
    assert(shownPins.includes('grip') && shownPins.includes('lift'));
    assert(!shownPins.includes('line3') && !shownPins.includes('line4'));

    const robot = runtime(UNO, [1, 3]);
    const pinIo = electronics(rewired, true);
    pinIo.observe({D3: 5, D10: 5}, 0);
    pinIo.observe({D3: 5}, 1472 * 16);
    pinIo.observe({}, 2400 * 16);
    pinIo.frame().servos.forEach((value, index) => robot.setCargoServo(index, value));
    step(robot, 1);
    assert.equal(robot.cargoCommand().grip, 1);
    assert.equal(robot.cargoCommand().extension, 0.5);
    robot.stop();
    step(robot, 1);
    assert.equal(robot.cargoCommand().extension, 0.5);
});
