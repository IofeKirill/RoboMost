'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {test} = require('node:test');
const {Physics, PROFILES, STEP, validateMechanics} = require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');
const descriptor = require('../resources/simulator3d/klann-e6/robot.json');

function makeRobot() {
    return new Physics({...PROFILES['klann-e6'], profile: 'klann-e6', realistic: false});
}

function chassisOnGround(robot) {
    return robot.world.contacts.some(({bi, bj}) =>
        (bi === robot.chassis && bj === robot.ground) || (bj === robot.chassis && bi === robot.ground));
}

function run(left, right, seconds) {
    const robot = makeRobot();
    const start = robot.chassis.position.clone();
    const initialHeading = robot.yaw();
    robot.motor(1, left);
    robot.motor(3, right);
    let hingeError = 0;
    let gearError = 0;
    const Vec3 = start.constructor;
    for (let index = 0; index < Math.round(seconds / STEP); ++index) {
        robot.step(STEP);
        assert.ok(!chassisOnGround(robot), `chassis touches the floor at step ${index}`);
        for (const {spec, parent, body} of robot.articulation.joints.values()) {
            const parentPin = parent.pointToWorldFrame(new Vec3(...spec.pivotA));
            const childPin = body.pointToWorldFrame(new Vec3(...spec.pivotB));
            hingeError = Math.max(hingeError, parentPin.distanceTo(childPin));
        }
        for (const {spec, a, b} of robot.articulation.couplings.values()) {
            gearError = Math.max(gearError, Math.abs(b.angle - spec.ratio * a.angle));
        }
    }
    assert.ok(hingeError < 0.0022, `hinge displacement ${hingeError} m`);
    assert.ok(gearError < 0.025, `gear phase error ${gearError} rad`);
    assert.ok(robot.snapshot().tilt < 25);
    return {distance: robot.chassis.position.x - start.x, yaw: robot.yaw() - initialHeading,
            encoders: [robot.encoder(1), robot.encoder(3)]};
}

test('Klann catalogue geometry binds every moving Studio item exactly once', () => {
    validateMechanics(descriptor);
    assert.deepEqual(PROFILES['klann-e6'].geometry, descriptor);
    const model = fs.readFileSync(path.resolve(__dirname, '../resources/simulator3d/klann-e6/robot.glb'));
    assert.equal(model.readUInt32LE(0), 0x46546c67);
    const gltf = JSON.parse(model.subarray(20, 20 + model.readUInt32LE(12)).toString());
    const names = new Set(gltf.nodes.map(node => node.name));
    assert.equal(descriptor.inventory.length, 233);
    assert.equal(descriptor.articulation.bodies.length, 34);
    assert.equal(descriptor.articulation.joints.length, 46);
    assert.equal(descriptor.articulation.couplings.length, 8);
    assert.equal(descriptor.articulation.bodies.flatMap(body => body.partIds).length, 112);
    for (const part of descriptor.inventory) assert.ok(names.has(`${part.part} #${part.id}`));
    assert.deepEqual(descriptor.articulation.joints.flatMap(joint => joint.motor?.port ?? []).sort(), [1, 3]);
});

test('Revised Klann stands on its feet and registers both downward BE-1146 sensors', () => {
    const robot = makeRobot();
    const {geometry} = robot.options;
    const [left, right] = Object.values(geometry.devices);
    for (const sensor of [left, right]) {
        assert.equal(geometry.inventory[sensor.id].part, 'be-1146.dat');
        assert.deepEqual(sensor.axis, [0, -1, 0]);
        assert.ok(Math.abs(sensor.height - .030) < 1e-6);
    }
    assert.ok(Math.abs(right.z - left.z - .030) < 1e-6);
    assert.deepEqual(Object.keys(geometry.devices), ['1', '2']);
    const mass = robot.chassis.mass + [...robot.articulation.bodies.values()].reduce((sum, body) => sum + body.mass, 0);
    assert.ok(Math.abs(mass - geometry.mechanicalProvenance.massEstimate.totalMassKg) < 1e-8);
    for (let frame = 0; frame < Math.round(2 / STEP); ++frame) {
        robot.step(STEP);
        assert.ok(!chassisOnGround(robot));
    }
    assert.ok(robot.snapshot().tilt < 3);
    robot.reflectance = (_x, z) => z < 0 ? 7 : 92;
    assert.deepEqual([robot.read(1, 'light'), robot.read(2, 'light')], [168, 2208]);
});

test('The six Klann feet propel the chassis forwards and backwards under motor control', () => {
    const forward = run(20, 20, 5);
    assert.ok(forward.distance > .08, JSON.stringify(forward));
    assert.ok(forward.encoders.every(value => value > 900));
    const backward = run(-20, -20, 5);
    assert.ok(backward.distance < -.08, JSON.stringify(backward));
    assert.ok(backward.encoders.every(value => value < -900));
});

test('Opposite shaft commands steer the chassis along an arc', () => {
    const turn = run(40, -40, 5);
    assert.ok(turn.encoders[0] > 1800 && turn.encoders[1] < -1800);
    assert.ok(Math.abs(turn.yaw) > 12, JSON.stringify(turn));
});
