'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {test} = require('node:test');
const {Physics, PROFILES} = require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');

const profile = 'e6-buttons';
const media = path.join(__dirname, '../resources/simulator3d');
const definition = PROFILES[profile];
const keys = ['controller:left', 'controller:center', 'controller:right', 'sensor:1', 'sensor:2'];
const createRobot = (modelScale = 1) => new Physics({...definition, profile, modelScale});

function readInput(robot, key) {
    if (key.startsWith('sensor:'))
        return robot.read(Number(key.slice(7)), 'touch');
    return robot.device('controller_read', key.slice(11));
}

test('The E6 gallery assembly keeps its source geometry and five independently movable caps', () => {
    const descriptor = JSON.parse(fs.readFileSync(path.join(media, profile, 'robot.json'), 'utf8'));
    assert.deepEqual(definition.geometry, descriptor);
    const glb = fs.readFileSync(path.join(media, definition.asset));
    assert.equal(glb.toString('ascii', 0, 4), 'glTF');
    assert.equal(glb.readUInt32LE(8), glb.length);
    const document = JSON.parse(glb.toString('utf8', 20, 20 + glb.readUInt32LE(12)));
    const robot = createRobot();
    assert.deepEqual(robot.modelActuators.map(actuator => actuator.key), keys);
    assert.deepEqual(robot.options.ports, [1, 3]);
    assert.equal(robot.wheels.length, 2);
    const body = document.nodes.find(node => node.name === 'body');
    const names = new Set(body.children.map(child => document.nodes[child].name));
    for (const {node, travel} of robot.modelActuators) {
        assert.ok(names.has(node), node);
        assert.ok(travel[1] < 0, node);
    }
});

test('Holding and releasing a model input leaves other controller and sensor inputs alone', () => {
    const robot = createRobot();
    for (const key of keys) {
        robot.setMouseActuator(key, true);
        assert.deepEqual(keys.filter(other => readInput(robot, other)), [key]);
        robot.step(1 / 60);
        assert.equal(readInput(robot, key), 1);
        robot.setMouseActuator(key, false);
        assert.equal(readInput(robot, key), 0);
    }

    const resting = robot.device('controller_wait_begin', 'left');
    assert.equal(resting.state, 0);
    robot.setMouseActuator('controller:left', true);
    assert.equal(robot.device('controller_wait_poll', 'left', true, resting.token), 1);
    robot.device('controller_input', 'button', 'left', true);
    robot.setMouseActuator('controller:left', false);
    assert.equal(readInput(robot, 'controller:left'), 1);
    robot.device('controller_input', 'release');
    assert.equal(readInput(robot, 'controller:left'), 0);
});

test('Actual obstacle contact actuates only the cap it touches and releases on separation', () => {
    for (const key of keys) {
        const robot = createRobot(1.25);
        const {pickBounds} = robot.modelActuators.find(actuator => actuator.key === key);
        const local = robot.chassis.position.clone().set(...pickBounds.map(([lo, hi], axis) =>
            axis === 1 ? hi + 0.001 : (lo + hi) / 2));
        const {x, y, z} = robot.chassis.pointToWorldFrame(local);
        const wall = robot.addObject({kind: 'wall', x, y, z, size: [0.003, 0.005, 0.003]});
        assert.equal(readInput(robot, key), 0);
        robot.step(1 / 240);
        assert.deepEqual(keys.filter(other => readInput(robot, other)), [key]);
        robot.setMouseActuator(key, true);
        robot.setMouseActuator(key, false);
        assert.equal(readInput(robot, key), 1, key);
        robot.world.removeBody(wall);
        robot.step(1 / 240);
        assert.equal(readInput(robot, key), 0, key);
    }
});

test('Driving the robot into a raised wall presses both rear sensors, a floor wall stops at the wheels', () => {
    for (const [height, expected] of [[0.169, [1, 1]], [0.05, [0, 0]]]) {
        const robot = createRobot();
        const touch = () => [robot.read(1, 'touch'), robot.read(2, 'touch')];
        robot.addObject({kind: 'wall', x: -0.18, y: height, z: 0, heading: Math.PI / 2, size: [0.15, 0.1, 0.02]});
        assert.deepEqual(touch(), [0, 0]);

        robot.motor(1, -30);
        robot.motor(3, -30);
        for (let tick = 0; tick < 250; ++tick) robot.step(1 / 240);
        assert.ok(robot.chassis.position.x < -0.07);
        assert.deepEqual(touch(), expected);
        assert.equal(robot.device('controller_read', 'center'), 0);

        robot.motor(1, 30);
        robot.motor(3, 30);
        for (let tick = 0; tick < 120; ++tick) robot.step(1 / 240);
        assert.deepEqual(touch(), [0, 0]);
    }
});
