'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const root = path.join(__dirname, '..');
const json = relative => JSON.parse(fs.readFileSync(path.join(root, relative), 'utf8'));
const ev3 = require('../resources/blocks/ev3-catalog.js');
const hidden = ['SetMotorSync', 'SetMotorSyncTime', 'SetMotorSyncEncoder', 'GetGyroAngleAndRate',
    'GetColorHSV', 'SetColorCalibration', 'ResetColorCalibration', 'StartTask', 'StopTask',
    'WaitTask', 'TaskRunning', 'TaskShouldStop'];
for (const id of hidden) {
    assert.equal(ev3.byId[id].visible, false, `${id} stays available to old programs but leaves the teaching palette`);
}
assert.equal(ev3.commands.length, ev3.sourceCatalogCount);
assert.equal(new Set(ev3.commands.map(command => command.type)).size, ev3.commands.length);
for (const id of ['GetTouch', 'GetTouchBumps', 'ResetTouchBumps'])
    assert.equal(ev3.byId[id].sensorGroup, 'Касание');
for (const id of ['GetIRProximity', 'GetIRBeacon', 'GetIRRemote', 'GetIRRemoteAdvanced'])
    assert.equal(ev3.byId[id].sensorGroup, 'ИК');
for (const id of ['GetColorReflected', 'GetColorAmbient', 'GetColor', 'GetColorReflectionRaw',
    'GetColorRGBRaw', 'GetColorHue', 'GetColorSaturation', 'GetColorValue', 'SetColorSensorMode'])
    assert.notEqual(ev3.byId[id].visible, false);
assert.equal(ev3.byId.WaitForButtonPress.args[0].editor, 'buttonMask');
assert.equal(ev3.byId.WaitForButtonPress.args[0].default, 63);
assert.equal(ev3.byId.WriteTextFile.args[2].editor, 'fileWriteMode');
assert.equal(ev3.byId.WriteTextFile.args[2].type, 'Boolean');
assert.equal(ev3.byId.WriteTextFile.sourceSignature, 'WriteTextFile(path, text, append = false)');
assert.equal(ev3.byId.PlaySoundFile.args[0].default, 'sound.wav');
assert.match(ev3.byId.PlaySoundFile.notes, /PCM WAV 8000/);
assert.match(ev3.byId.StopSound.description, /очередь/);
assert.equal(ev3.byId['std::pow'].args.length, 2);
assert.equal(ev3.byId['std::pow'].sourceSignature, 'std::pow(base, exponent)');
assert.equal(ev3.byId['std::atan2'].args.length, 2);
assert.match(ev3.byId['std::sin'].title, /радианы/);
assert.equal(ev3.commands.indexOf(ev3.byId.Sign), ev3.commands.indexOf(ev3.byId['std::fabs']) + 1);
for (const controller of ['nxt', 'spike']) {
    const catalog = require(`../resources/blocks/${controller}-catalog.js`);
    const source = json(`resources/${controller}/commands.json`);
    const graphical = source.filter(card => !card.textOnly);
    if (controller === 'nxt') {
        assert.equal(graphical.length, 54);
        assert.equal(source.length, 219);
        assert.deepEqual(source, json('resources/nxt/catalog.json'));
    }
    assert.equal(catalog.commands.length, graphical.length);
    for (const card of graphical) {
        if (controller === 'nxt') for (const arg of card.args) {
            if (arg.type === 'Text') arg.type = 'String';
            if (arg.type === 'Number') arg.default = arg.default === 'handle' ? 0 : Number(arg.default);
        }
        const block = catalog.commands.find(command => command.id === card.id);
        assert.ok(block, card.id);
        for (const key of ['title', 'description', 'args'])
            assert.deepEqual(block[key], card[key], `${controller} ${card.id} ${key}`);
    }
}
const zmSource = json('resources/zmrobo/commands.json');
const zmBlocks = json('resources/blocks/zmrobo-catalog.json');
assert.equal(zmSource.length, 181);
assert.equal(zmBlocks.length, 175);
for (const card of zmSource) {
    assert.ok(card.controllers.every(controller => ['E6', 'M6', 'E7', 'M5', 'C6'].includes(controller)), card.id);
    assert.ok(!Object.hasOwn(card.categories || {}, 'H'), card.id);
}
for (const card of zmBlocks)
    assert.ok(Object.keys(card.sets).every(controller => ['E6', 'M6', 'E7'].includes(controller)), card.id);
for (const id of ['rcu.SetMotorH', 'rcu.SetCarStop', 'rcu.InitXhSDK']) {
    assert.ok(!zmSource.some(card => card.id === id), id);
    assert.ok(!zmBlocks.some(card => card.id === id), id);
}
assert.deepEqual(Object.keys(json('resources/zmrobo/command-trees.json')).sort(), ['E6', 'E7']);
for (const card of zmSource.filter(command => command.id.startsWith('control.'))) {
    assert.doesNotMatch(card.snippet, /\\n|\\t/, `${card.id}: snippets use real line breaks and indentation`);
    assert.match(card.snippet, /\n/, `${card.id}: the control template spans real lines`);
}
assert.equal(zmSource.find(command => command.id === 'rcu.SetRcuStop').snippet, 'rcu.SetRcuStop()');
assert.deepEqual(zmBlocks.find(command => command.id === 'rcu.SetRcuStop').args, []);
// Original RoboCode also supplies these extension-only cards; no native source card exists.
const extensionOnly = new Set(['sensor.GetScanCamera', 'sensor.WriteRFID522', 'sensor.GetRFID522',
    'sensor.ReadRFID522', 'sensor.WriteRFID522Sector', 'sensor.ReadRFID522Sector', 'sensor.GetSoilmoisture']);
const sandbox = {};
vm.runInNewContext(fs.readFileSync(path.join(root, 'resources/blocks/zmrobo-catalog.js'), 'utf8'), sandbox);
assert.deepEqual(JSON.parse(JSON.stringify(sandbox.ZM_CATALOG)), zmBlocks);
assert.deepEqual(JSON.parse(JSON.stringify(sandbox.RC_REFERENCE)), json('resources/blocks/zmrobo-robocode-reference.json'));
for (const card of zmBlocks) {
    assert.match(card.label, /[А-Яа-яЁё]/, card.id);
    assert.doesNotMatch(card.label, /Вставляет шаблон|Команда H-RCU|соответсвует|серовпривод/);
    const native = zmSource.find(command => command.id === card.id);
    assert.ok(native || extensionOnly.has(card.id), card.id);
    if (native) {
        assert.equal(native.title, card.label, card.id);
        if (card.id === 'sensor.GetLaserDist') {
            // The shared block explains both variants. Text commands select a controller-specific description.
            for (const value of ['1200', '2000', '8888']) {
                assert.ok(native.controllerOverrides.E6.description.includes(value));
                assert.ok(card.description.includes(value));
            }
            assert.ok(native.description.includes('4000') && card.description.includes('4000'));
            assert.equal(card.args[1].value, 0);
        } else assert.equal(native.description, card.description, card.id);
    }
    for (const arg of card.args) {
        assert.ok(arg.label.trim(), `${card.id}: argument label`);
        assert.doesNotMatch(arg.label, /^[-+0-9./]+$|^"/, `${card.id}: label describes a parameter rather than its default`);
    }
}
console.log('Catalog metadata: teaching policy, source parity, task compatibility, units and Russian argument labels pass.');
