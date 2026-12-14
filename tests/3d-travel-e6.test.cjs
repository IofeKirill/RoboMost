'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {test} = require('node:test');
const {Physics, PROFILES} = require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');

const profile = 'travel-e6';
const media = path.join(__dirname, '../resources/simulator3d');
const definition = PROFILES[profile];
const createRobot = (options = {}) => new Physics({...definition, profile, ...options});

test('Travel E6 catalogue preserves CAD parts and the provided port wiring', () => {
    const descriptor = JSON.parse(fs.readFileSync(path.join(media, profile, 'robot.json'), 'utf8'));
    assert.deepEqual(definition.geometry, descriptor);
    const frontend = fs.readFileSync(path.join(media, 'app.js'), 'utf8');
    assert.match(frontend, /"travel-e6": \{.*asset: "travel-e6\/robot\.glb" \}/);
    assert.ok(frontend.includes(`"${profile}": ${JSON.stringify(descriptor.title)}`));
    assert.equal(descriptor.inventory.length, 166);
    assert.equal(descriptor.controller, 'E6');
    assert.deepEqual(descriptor.ports, [3, 1]);
    assert.deepEqual(descriptor.sensorPorts, [7, 5]);
    assert.deepEqual(Object.entries(descriptor.devices).map(([port, device]) => [port, device.kind]), [
        ['1', 'laser'], ['2', 'laser'], ['4', 'touch'], ['5', 'light'], ['6', 'color'], ['7', 'light'], ['8', 'led'],
    ]);
    assert.deepEqual(descriptor.devices[1].axis, [1, 0, 0]);
    assert.deepEqual(descriptor.devices[2].axis, [0, 0, 1]);
    assert.ok(descriptor.devices[5].z > 0);
    assert.ok(descriptor.devices[7].z < 0);

    const glb = fs.readFileSync(path.join(media, definition.asset));
    assert.equal(glb.toString('ascii', 0, 4), 'glTF');
    assert.equal(glb.readUInt32LE(8), glb.length);
    const document = JSON.parse(glb.toString('utf8', 20, 20 + glb.readUInt32LE(12)));
    const names = new Set(document.nodes.map(node => node.name));
    for (const part of descriptor.inventory)
        assert.ok(names.has(`${part.part} #${part.id}`));
    for (const wheel of descriptor.wheelNames)
        assert.ok(names.has(wheel));
    assert.ok(fs.existsSync(path.join(media, 'robot-previews', `${profile}.png`)));
});

test('The restored differential model drives forward and turns according to wired motor sides', () => {
    const saved = JSON.stringify({profile, ports: definition.ports, devices: definition.devices});
    const robot = createRobot(JSON.parse(saved));
    // The E6 high-torque left mount is mirrored by the shared simulator.
    robot.motor(3, -40);
    robot.motor(1, 40);
    robot.step(0.6);
    assert.ok(robot.chassis.position.x > 0.12);
    assert.ok(Math.abs(robot.chassis.position.z) < 0.01);
    assert.ok(Math.abs(robot.yawContinuous) < 2);
    assert.ok(robot.encoder(3) < -200);
    assert.ok(robot.encoder(1) > 200);

    for (const [port, power, turnSign] of [[3, -40, 1], [1, 40, -1]]) {
        const turning = createRobot();
        turning.motor(port, power);
        turning.step(0.6);
        assert.ok(turning.yawContinuous * turnSign > 40);
    }
});

test('Directional lasers, touch, optical sensors and lamp use the model ports', () => {
    const robot = createRobot();
    const front = robot.devicePosition(1), right = robot.devicePosition(2);
    robot.addObject({kind: 'wall', x: front.x + 0.23, z: front.z, size: [0.016, 0.12, 0.08], mass: 0});
    assert.ok(Math.abs(robot.read(1, 'laser') - 222) < 5);
    assert.equal(robot.read(2, 'laser'), 2000);
    robot.addObject({kind: 'wall', x: right.x, z: right.z + 0.23, size: [0.13, 0.14, 0.016], mass: 0});
    assert.ok(Math.abs(robot.read(2, 'laser') - 222) < 5);

    const {x, y, z} = robot.devicePosition(4);
    assert.equal(robot.read(4, 'touch'), 0);
    robot.addBox(x, z, {y: y + 0.009, size: [0.03, 0.004, 0.03], mass: 0});
    assert.equal(robot.read(4, 'touch'), 1);

    robot.surface = {
        materialAt: (_, z) => z < 0 ? {color: '#101010', reflectance: 6} : {color: '#eeeeee', reflectance: 91},
        rgb: (_, z) => z < 0 ? [16, 16, 16] : [238, 238, 238],
    };
    assert.ok(robot.read(5, 'light') > 2000);
    assert.ok(robot.read(7, 'light') < 1000);
    assert.equal(robot.read(6, 'color'), 1);
    robot.call('set_lamp', [8, 4]);
    assert.deepEqual(robot.snapshot().readings[8], {kind: 'led', value: 4});
});
