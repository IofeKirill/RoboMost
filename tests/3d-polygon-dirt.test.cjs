'use strict';

const assert = require('node:assert/strict');
const {test} = require('node:test');
const {FieldSurface, Physics, PROFILES, blankField, fieldFrom2D, validateField} =
    require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');

// The blank-field test only needs a white canvas and an alpha overlay.
function rasterCanvas() {
    const canvas = {};
    const createImageData = (w, h) => ({data: new Uint8ClampedArray(w * h * 4)});
    const ctx = {
        createImageData,
        fillRect() { canvas.pixels = createImageData(canvas.width, canvas.height).data.fill(255); },
        putImageData(image) { canvas.pixels = image.data; },
        getImageData() { return {data: canvas.pixels}; },
        setTransform() {}, save() {}, restore() {},
        drawImage(source) {
            for (let y = 0; y < canvas.height; ++y) {
                for (let x = 0; x < canvas.width; ++x) {
                    const row = Math.floor(y * source.height / canvas.height);
                    const col = Math.floor(x * source.width / canvas.width);
                    const src = (row * source.width + col) * 4;
                    const dst = (y * canvas.width + x) * 4;
                    const alpha = source.pixels[src + 3] / 255;
                    for (let channel = 0; channel < 3; ++channel)
                        canvas.pixels[dst + channel] = 255 * (1 - alpha) + source.pixels[src + channel] * alpha;
                }
            }
        },
    };
    canvas.getContext = () => ctx;
    return canvas;
}

const field = {...blankField(), bounds: [-0.5, -0.5, 2, 1]};
const build = data => new FieldSurface(data, {canvas: rasterCanvas}).build();

test('polygon dirt alters 3D optics and reproduces the same cover when reopened', async () => {
    const [clean, dirty] = await Promise.all([build(field), build({...field, fieldDirt: 85})]);
    const restored = await build(JSON.parse(JSON.stringify(dirty.data)));
    const at = [0.18, 0.21];
    assert.deepEqual(clean.rgb(...at), [255, 255, 255]);
    assert.ok(dirty.sample(...at) < clean.sample(...at));
    assert.deepEqual(dirty.rgb(...at), restored.rgb(...at));
    assert.equal(dirty.dirtAt(...at), restored.dirtAt(...at));
    assert.equal(dirty.dirtAt(-0.75, 0), 0);
    assert.equal(fieldFrom2D({starts: [[0, 0, 0]], fieldDirt: 25}).fieldDirt, 25);
    assert.throws(() => validateField({...field, fieldDirt: 101}));
    assert.throws(() => validateField({...field, fieldDirt: null}));

    const profile = 'travel-e6';
    const robot = new Physics({...PROFILES[profile], profile, realistic: false});
    const read = surface => {
        robot.surface = surface;
        return [robot.read(5, 'light'), robot.read(6, 'color', 9), robot.read(7, 'light')];
    };
    const cleanReadings = read(clean);
    assert.ok(read(dirty).every((reading, index) => reading < cleanReadings[index]));
});

test('grounded 3D wheels accumulate dirt faster on a dirtier polygon', async () => {
    const surfaces = await Promise.all([0, 30, 85].map(fieldDirt => build({...field, fieldDirt})));
    const profile = 'robot1';
    const drive = (surface, realistic) => {
        const robot = new Physics({...PROFILES[profile], profile, realistic});
        robot.surface = surface;
        robot.setStart(0, 0, 0);
        for (const {motor, gain} of robot.transmission.wheels) {
            const forward = Math.sign(gain) * (robot.options.reversed[motor] ? -1 : 1);
            robot.motor(robot.options.ports[motor], 100 * forward);
        }
        robot.step(0.5);
        return robot.snapshot().wheelDirt;
    };
    const [clean, light, heavy] = surfaces.map(surface => drive(surface, false));
    assert.deepEqual(clean.levels, [0, 0]);
    assert.ok(heavy.levels.every((level, index) => level > light.levels[index] && light.levels[index] > 0));
    assert.ok(drive(surfaces[2], true).traction.every(factor => factor < 1));
});
