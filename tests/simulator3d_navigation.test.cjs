'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
require('../resources/simulator3d/vex-iq-profiles.js');

const app = readFileSync(join(__dirname, '../resources/simulator3d/app.js'), 'utf8');
const start = app.indexOf('  var $ = (id) => document.getElementById(id);');
assert.ok(start > 0);
const simulator = new Function('document', `return ${app.slice(0, start)}
  return { cursorOrbit, OrbitControls, PerspectiveCamera, Vector3, MOUSE };
})();`)({ createElement: () => ({ getContext: () => null }) });
const { cursorOrbit, OrbitControls, PerspectiveCamera, Vector3, MOUSE } = simulator;

class Canvas {
    clientWidth = 1200;
    clientHeight = 900;
    style = {};
    ownerDocument = { defaultView: new EventTarget() };
    listeners = new Map();
    captured = new Set();

    getRootNode() { return this; }
    getBoundingClientRect() { return { left: 10, top: 20, width: this.clientWidth, height: this.clientHeight }; }
    setPointerCapture(id) { this.captured.add(id); }
    hasPointerCapture(id) { return this.captured.has(id); }
    releasePointerCapture(id) { this.captured.delete(id); }

    addEventListener(name, callback, options) {
        const listeners = this.listeners.get(name) || [];
        listeners.push({ callback, capture: options === true || options?.capture });
        this.listeners.set(name, listeners);
    }

    removeEventListener(name, callback) {
        this.listeners.set(name, this.listeners.get(name)?.filter(listener => listener.callback !== callback) || []);
    }

    emit(name, properties) {
        let stopped = false;
        const event = {
            clientX: 610, clientY: 470, pointerType: 'mouse', pointerId: 1, buttons: 0,
            preventDefault() {},
            stopImmediatePropagation() { stopped = true; },
            ...properties,
        };
        const listeners = [...(this.listeners.get(name) || [])];
        for (const { callback } of listeners.sort((a, b) => Number(!!b.capture) - Number(!!a.capture))) {
            if (stopped) break;
            callback(event);
        }
    }
}

function viewpoint(depth, getSurfaces) {
    const element = new Canvas();
    const camera = new PerspectiveCamera(43, element.clientWidth / element.clientHeight, .002, 250);
    camera.position.set(1, .2, 0).normalize().multiplyScalar(depth);
    const controls = new OrbitControls(camera, element);
    controls.mouseButtons = { LEFT: -1, MIDDLE: MOUSE.ROTATE, RIGHT: MOUSE.PAN };
    controls.enableDamping = false;
    controls.panSpeed = .65;
    controls.minDistance = .03;
    controls.maxDistance = 9;
    controls.update();
    cursorOrbit({ camera, controls, element, getSurfaces });
    return { camera, controls, element, distance: () => camera.position.distanceTo(controls.target) };
}

test('A single wheel step stays bounded at the horizon and anchors to the cursor', () => {
    const { camera, controls, element, distance } = viewpoint(.26, () => {
        assert.fail('wheel zoom must not depend on intersection depth');
    });
    const depth = distance();
    camera.updateMatrixWorld(true);
    const ndc = new Vector3(.9, .8, 0);
    const ray = ndc.clone().unproject(camera).sub(camera.position).normalize();
    const point = camera.position.clone().addScaledVector(ray, depth / ray.dot(camera.getWorldDirection(new Vector3())));
    element.emit('wheel', { clientX: 1150, clientY: 110, deltaMode: 0, deltaY: 1600 });
    controls.update();
    assert.ok(distance() > depth && distance() / depth < 1.20);
    camera.updateMatrixWorld(true);
    const projected = point.project(camera);
    assert.ok(Math.hypot(projected.x - ndc.x, projected.y - ndc.y) < 1e-8);
});

test('The wheel immediately reverses away from each zoom limit', () => {
    const { controls, element, distance } = viewpoint(.05);
    const wheel = (deltaY, deltaMode) => {
        element.emit('wheel', { deltaY, deltaMode });
        controls.update();
    };
    for (let i = 0; i < 40; i++) wheel(-500, 0);
    assert.ok(Math.abs(distance() - controls.minDistance) < 1e-10);
    wheel(3, 1);
    assert.ok(distance() > controls.minDistance);
    for (let i = 0; i < 45; i++) wheel(1, 2);
    assert.ok(Math.abs(distance() - controls.maxDistance) < 1e-10);
    wheel(-120, 0);
    assert.ok(distance() < controls.maxDistance);
});

test('Right drag moves by a consistent screen distance and stops on release', () => {
    for (const depth of [.26, 6]) {
        const { camera, controls, element, distance } = viewpoint(depth);
        const before = camera.position.clone();
        element.emit('pointerdown', { button: 2, buttons: 2 });
        element.emit('pointermove', { buttons: 2, clientX: 645 });
        element.emit('pointerup', { button: 2 });
        assert.ok(Math.abs(distance() - depth) < 1e-9);
        const moved = camera.position.distanceTo(before);
        assert.ok(moved / depth > .018 && moved / depth < .021);
        const after = camera.position.clone();
        for (let frame = 0; frame < 60; frame++) controls.update();
        assert.ok(camera.position.distanceTo(after) < 1e-10);
    }
});

test('Losing mouse capture mid-orbit never prevents the next wheel gesture', () => {
    const { controls, element, distance } = viewpoint(.26);
    element.emit('pointerdown', { button: 1, buttons: 4 });
    assert.equal(element.style.cursor, 'grabbing');
    element.emit('lostpointercapture', { button: 1 });
    const before = distance();
    element.emit('wheel', { deltaMode: 0, deltaY: 120 });
    controls.update();
    assert.ok(distance() > before);
    assert.equal(element.style.cursor, undefined);
});
