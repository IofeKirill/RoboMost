'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');

// Test the exact bundled simulation without creating a WebGL renderer.
const bundle = readFileSync(join(__dirname, '../resources/simulator3d/app.js'), 'utf8');
const browserStart = bundle.indexOf('  var $ = (id) => document.getElementById(id);');
assert.ok(browserStart > 0);
const load = new Function('document', `return ${bundle.slice(0, browserStart)}
  return { Scene, Vec3, Quaternion2, WATER_ROBOT_PROFILES, createAquaSession, aquaSettings, aquaSeries };
})();`);
const canvasWithoutRenderer = { createElement: () => ({ getContext: () => null }) };
const { Scene, Vec3, Quaternion2, WATER_ROBOT_PROFILES, createAquaSession, aquaSettings, aquaSeries } = load(canvasWithoutRenderer);

function advance(session, seconds) {
    for (let frame = 0; frame < Math.round(60 * seconds); ++frame) session.step(1 / 60);
}

test('old competition results are preserved separately from the v3 scoring series', () => {
    const old = { attempt: 2, score: 85, elapsed: 72, status: 'finished' };
    const migrated = aquaSeries({ attemptIndex: 2, results: [old] });
    assert.deepEqual(migrated, {
        attemptIndex: 0, results: [], previousResults: [{ ...old, regulation: 2 }]
    });
    const current = { attempt: 1, score: 71, elapsed: 63, status: 'finished', cargoDelivered: true };
    assert.deepEqual(aquaSeries({ ...migrated, regulation: 3, attemptIndex: 2, results: [current] }), {
        attemptIndex: 2, results: [current], previousResults: migrated.previousResults
    });
});

test('the pool simulates its ports before any robot is added', () => {
    const scene = new Scene();
    const session = createAquaSession({ scene, settings: aquaSettings({ eventSeed: 11 }) });
    try {
        advance(session, 0.25);
        session.draw(1 / 60);
        assert.equal(session.result().status, 'ready');
        assert.equal(session.cargoOnRed, false);
        assert.equal(session.group.children.filter((node) => node.name === 'aqua-lego-tower').length, 3);
    } finally {
        session.dispose();
    }
    assert.equal(scene.children.length, 0);
});

for (const [id, profile] of Object.entries(WATER_ROBOT_PROFILES)) {
    test(`${id} starts a legal attempt with a working cargo manipulator`, () => {
        const scene = new Scene();
        const settings = aquaSettings({ eventSeed: 11, mode: 'competition' });
        const options = { ...profile, profile: id };
        const slot = { id: 'robot-1', options };
        const session = createAquaSession({ scene, settings, slot, options });
        const { robot } = session;
        const cargo = robot.chassis.world.bodies.find((body) => body.userData?.aquaCargo);
        const stance = robot.chassis.pointToLocalFrame(cargo.position);
        const move = (axis, close) => {
            if (profile.controller === 'UNO') robot.setCargoServo(axis === 'extension' ? 1 : 0, Number(close));
            else robot.motor(robot.motors.find((motor) => motor.axis === axis).port, close ? 100 : -100);
        };
        try {
            session.start();
            assert.equal(session.result().status, 'armed');
            assert.equal(session.cargoOnRed, false);
            advance(session, 0.5);
            assert.ok(robot.chassis.pointToLocalFrame(cargo.position).distanceTo(stance) < 0.025);
            move('grip', true);
            advance(session, 0.7);
            move('extension', true);
            advance(session, 1.0);
            const extended = robot.chassis.pointToLocalFrame(cargo.position);
            assert.ok(extended.x > stance.x + 0.10, `cargo did not travel with the grip: ${extended.x} vs ${stance.x}`);
            assert.ok(robot.cargoCommand().extension > 0.99);
            assert.ok(robot.cargoCommand().grip > 0.99);
            move('grip', false);
            advance(session, 0.9);
            assert.ok(cargo.position.y < 0, 'released cargo falls into the water when no platform supports it');
            assert.equal(session.cargoOnRed, false);
            assert.ok(session.boat.position.every(Number.isFinite));
        } finally {
            session.dispose();
        }
        assert.equal(scene.children.length, 0);
    });
}

test('the training session detects cargo supported by the red platform and loses it when cargo falls', () => {
    const profile = WATER_ROBOT_PROFILES['aqua-ev3'];
    const slot = { id: 'robot-1', options: { ...profile, profile: profile.id } };
    const session = createAquaSession({ scene: new Scene(), settings: aquaSettings({ eventSeed: 11 }), slot, options: slot.options });
    const { craft, robot } = session;
    const { chassis } = craft;
    const cargo = chassis.world.bodies.find((body) => body.userData?.aquaCargo);
    const tool = chassis.world.bodies.find((body) => body.userData?.aquaRobotPart);
    const red = session.arena.ports.find((port) => port.color === 'red');
    const turn = new Quaternion2().setFromAxisAngle(Vec3.UNIT_Y, red.side > 0 ? 0 : Math.PI);
    const nose = Math.max(...craft.colliderCorners.map((corner) => corner.x));
    const moored = new Vec3(red.x - red.side * (red.size / 2 + nose + 0.017), chassis.position.y, red.z - 0.075 + red.side * 0.072);
    // Place the complete assembly at the approach to isolate unloading from navigation.
    for (const body of [cargo, tool, chassis]) {
        turn.vmult(chassis.pointToLocalFrame(body.position)).vadd(moored, body.position);
        body.quaternion.copy(turn);
        body.aabbNeedsUpdate = true;
    }
    const grip = robot.motors.find((motor) => motor.axis === 'grip').port;
    const extension = robot.motors.find((motor) => motor.axis === 'extension').port;
    try {
        session.start();
        advance(session, 2);
        robot.motor(grip, 100);
        advance(session, 0.7);
        robot.motor(extension, 100);
        advance(session, 1.1);
        assert.equal(session.cargoOnRed, false, 'cargo held in the arm has not been delivered');
        robot.motor(grip, -100);
        advance(session, 1.3);
        assert.equal(session.cargoOnRed, true);
        cargo.position.z = red.z - red.size;
        cargo.aabbNeedsUpdate = true;
        advance(session, 0.8);
        assert.equal(session.cargoOnRed, false);
        assert.ok(cargo.position.y < 0);
    } finally {
        session.dispose();
    }
});
