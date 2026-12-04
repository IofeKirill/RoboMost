'use strict';

const assert = require('node:assert/strict');
const {test} = require('node:test');
const {commandHelp, tooltip} = require('../resources/blocks/ev3-diagram-reference.js');
const {generate} = require('../resources/blocks/ev3-diagram-generator.js');
const ev3 = require('../resources/blocks/ev3-catalog.js');
const zm = require('../resources/blocks/zmrobo-diagram-catalog.js');

test('every controller command has a brief Russian tooltip and detailed help', () => {
    const catalogues = [['EV3', ev3], ...['E6', 'M6', 'E7'].map(controller => [controller, zm.forController(controller)])];
    for (const [controller, catalogue] of catalogues) {
        for (const command of catalogue.commands) {
            const itemId = 'command:' + command.id;
            const context = controller + ': ' + command.id;
            const brief = tooltip(controller, itemId, command.title);
            assert.match(brief, /[А-ЯЁа-яё]/u, context);
            assert.ok(brief.length <= 120, context);
            assert.doesNotMatch(brief, /\n|Вызов API|Параметры:|Пример:/u, context);
            const detail = commandHelp(controller, itemId);
            assert.ok(detail.title && detail.description && detail.signature && detail.example, context);
        }
    }
});

test('controller help uses its own command names and time units', () => {
    const speed = commandHelp('EV3', 'command:SetMotorSpeed');
    const power = commandHelp('EV3', 'command:SetMotorPower');
    assert.match(speed.description, /регулируемой скоростью/u);
    assert.match(power.description, /без регулирования скорости по энкодеру/u);
    assert.match(speed.example, /^SetMotorSpeed\(/u);
    assert.match(commandHelp('EV3', 'command:Wait').example, /^Wait\(1000\)$/u);
    assert.match(commandHelp('E6', 'command:rcu.SetWaitForTime').notes, /Python принимает секунды/u);
    assert.match(commandHelp('E6', 'command:motor.SetMotor').example, /^motor\.SetMotor\(/u);
    assert.match(commandHelp('E6', 'command:sensor.GetLightSensor').example, /^value = sensor\.GetLightSensor\(/u);
    assert.equal(commandHelp('E7', 'command:rcu.WaitRightButtonPressed').example,
        'while not rcu.GetRightButton():\n    rcu.SetWaitForTime(0.01)');
    assert.equal(commandHelp('M6', 'command:rcu.WaitRightButtonPressed').example, 'rcu.WaitRightButtonPressed()');
    assert.match(commandHelp('E6', 'command:startTask').example, /^startTask\(Blink\)$/u);
    assert.equal(commandHelp('EV3', 'command:rcu.SetWaitForTime'), null);
    assert.equal(commandHelp('E7', 'command:SetMotorPower'), null);
    assert.equal(commandHelp('E6', 'command:aicam.SetAICamCmd'), null);
    assert.match(tooltip('E7', 'command:aicam.SetAICamCmd'), /Переключает ИИ-камеру/u);
});

test('flow and procedure rows explain how each block works', () => {
    const kinds = ['start','end','text','if','while','for','switch','endIf','parallel',
        'joinTasks','timerReset','timerRead','comment','return'];
    for (const kind of kinds) {
        assert.match(tooltip('EV3', kind), /[А-ЯЁа-яё]/u, kind);
        assert.ok(commandHelp('EV3', kind).notes, kind);
    }
    assert.match(commandHelp('EV3', 'if').notes, /«Истина».*«Ложь»/u);
    assert.equal(commandHelp('EV3', 'toString'), null);
    const procedure = commandHelp('EV3','call:limit', 'Ограничить', {
        name: 'Ограничить', parameters:[{name:'speed',type:'Number'}], returnType:'Number'
    });
    assert.equal(procedure.signature, 'Ограничить(speed)');
    assert.equal(procedure.detail, 'speed (Число)');
    assert.equal(procedure.result, 'Число');
});

test('text block help shows valid formula and native examples for each controller', () => {
    for (const controller of ['EV3','E6','M6','E7']) {
        const cpp = controller === 'EV3';
        const help = commandHelp(controller, 'text');
        const [commands, arrays, native] = help.sections;
        assert.equal(native.title, cpp ? 'Код C++' : 'Код Python');
        assert.match(help.notes, /Tab/u);
        for (const fields of [
            {text:commands.example}, {text:arrays.example}, {mode:'native',text:native.example}
        ]) {
            const result = generate({
                format:'robomost-diagram', version:1, controller, platform:cpp?'ev3':'zmrobo', language:cpp?'cpp':'python',
                main: {
                    nodes:[{id:'a',kind:'start'},{id:'b',kind:'text',fields},{id:'c',kind:'end'}],
                    edges:[{id:'ab',from:'a',to:'b'},{id:'bc',from:'b',to:'c'}]
                }
            });
            assert.deepEqual(result.errors, [], controller + '\n' + fields.text);
            assert.ok(result.code);
        }
    }
});
