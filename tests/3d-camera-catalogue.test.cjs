'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {test} = require('node:test');
const {Physics, PROFILES, validateMechanics} = require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');

const media = path.resolve(__dirname, '../resources/simulator3d');
const cameras = [
    ['camera-e6-forward', 'E6', 'be-1743', 8, false],
    ['camera-e6-down', 'E6', 'be-1743', 8, true],
    ['camera-m6-forward', 'M6', 'be-1743', 5, false],
    ['camera-m6-down', 'M6', 'be-1743', 5, true],
    ['camera-e7-1743-forward', 'E7', 'be-1743', 8, false],
    ['camera-e7-1743-down', 'E7', 'be-1743', 8, true],
    ['camera-e7-1756-forward', 'E7', 'be-1756', 7, false],
    ['camera-e7-1756-down', 'E7', 'be-1756', 7, true],
];

function gltfDocument(id) {
    const glb = fs.readFileSync(path.join(media, id, 'robot.glb'));
    assert.equal(glb.readUInt32LE(0), 0x46546c67);
    assert.equal(glb.readUInt32LE(4), 2);
    assert.equal(glb.readUInt32LE(8), glb.length);
    return JSON.parse(glb.subarray(20, 20 + glb.readUInt32LE(12)).toString());
}

for (const [id, controller, model, port, down] of cameras) {
    test(`${id} loads its CAD and optical pose`, () => {
        const asset = path.join(media, id);
        const descriptor = JSON.parse(fs.readFileSync(path.join(asset, 'robot.json'), 'utf8'));
        const definition = PROFILES[id];
        validateMechanics(descriptor);
        assert.equal(definition.asset, `${id}/robot.glb`);
        assert.deepEqual(definition.geometry, descriptor);
        assert.equal(definition.controller, controller);
        const names = new Set(gltfDocument(id).nodes.map(node => node.name));
        assert.ok(names.has('body'));
        for (const wheel of descriptor.wheelNames) assert.ok(names.has(wheel), wheel);
        // RoboBuilder and Studio exporters use different node naming schemes.
        const part = descriptor.inventory.find(entry => entry.id === descriptor.devices[port].id);
        assert.ok(names.has(`part-${part.id}`) || names.has(`${part.part} #${part.id}`));
        const preview = fs.readFileSync(path.join(media, 'robot-previews', id + '.png'));
        assert.equal(preview.readUInt32BE(0), 0x89504e47);
        assert.ok(preview.readUInt32BE(16) > 80 && preview.readUInt32BE(20) > 80);

        const robot = new Physics({...definition, profile: id, realistic: false});
        robot.setStart(0, 0, 0);
        assert.equal(robot.wheels.length, 2);
        assert.deepEqual(robot.options.reversed, [controller !== 'E6', false]);
        const device = robot.devices[port];
        assert.equal(device.kind, 'camera');
        assert.equal(device.cameraModel, model);
        assert.ok(robot.vision[port]);
        assert.ok(down ? device.axis[1] < -.99 : device.axis[0] > .99);
        assert.ok(down ? device.up[0] > .99 : device.up[1] > .99);
        assert.ok(Math.abs(device.axis.reduce((sum, value, i) => sum + value * device.up[i], 0)) < 1e-5);
        assert.ok(robot.devicePosition(port).y > .07);
    });
}

test('E6 mecanum keeps its S1 lamp and uses the installed BE-1743 lens in S8', () => {
    const id = 'mecanum-camera';
    const definition = PROFILES[id];
    const node = gltfDocument(id).nodes.find(candidate => candidate.name === 'be-1743.dat #93');
    const {matrix} = node;
    const lensInChassis = [0, 1, 2].map(axis => matrix[12 + axis] - 50 * matrix[4 + axis] - 37 * matrix[8 + axis]);
    lensInChassis[1] += definition.wheelDiameter / 2000;
    const camera = definition.devices[8];
    [camera.x, camera.height, camera.z].forEach((value, i) => assert.ok(Math.abs(value - lensInChassis[i]) < 1e-12));
    assert.deepEqual(camera.axis, [1, 0, 0]);
    assert.deepEqual(camera.up, [0, 1, 0]);

    const robot = new Physics({...definition, profile: id, realistic: false});
    assert.equal(robot.wheels.length, 4);
    assert.deepEqual(robot.options.ports, [3, 4, 1, 2]);
    assert.equal(robot.devices[1].kind, 'led');
    assert.equal(robot.devices[8].cameraModel, 'be-1743');
    assert.ok(robot.vision[8]);
});

test('BE-1743 selects the documented ball color and returns X, Y and size', () => {
    const profile = 'camera-e6-forward';
    const robot = new Physics({...PROFILES[profile], profile, realistic: false});
    const camera = robot.vision[8];
    const colors = [[224, 36, 36], [39, 158, 72], [36, 85, 210], [227, 184, 28]];
    const targets = colors.map((rgb, index) => ({
        kind: 'ball', value: '', rgb, x: (index + 1) / 5, y: .5, width: .12, height: .1,
    }));
    for (let parameter = 0; parameter < colors.length; parameter++) {
        camera.switchMode(4, parameter, {manual: true});
        const frame = {};
        camera.legacyFrame(frame, targets);
        assert.deepEqual(frame.data, [(parameter + 1) * 48, 120, 12]);
    }
});

test('BE-1743 keeps the saved numeric identity of each road sign', () => {
    const profile = 'camera-e6-forward';
    const robot = new Physics({...PROFILES[profile], profile, realistic: false});
    const camera = robot.vision[8];
    camera.switchMode(13, 0, {manual: true});
    for (const id of [1, 2, 3, 4, 5]) {
        const frame = {};
        camera.legacyFrame(frame, [{kind: 'sign', value: String(id), tagged: true, x: .5, y: .5, width: .1, height: .1}]);
        assert.deepEqual(frame.data, [id, 120, 120, 10]);
    }
});
