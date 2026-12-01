'use strict';

const { test } = require('node:test');
const assert = require('node:assert/strict');
const text = require('../resources/blocks/ev3-diagram-expressions.js');

test('Text accepts line and semicolon separators while preserving quoted text and comments', () => {
    const source = [
        'speed = 70; ; kP = .7 // ; ignored',
        'label = "B;C // # \\"motor\\"" # ; ignored',
        'delta = (sensor1 - /* ; */',
        '    sensor2)',
        "ScreenText(0, 0, 'цель; значение');"
    ].join('\r\n');
    const statements = text.parseText(source);
    assert.equal(statements.length, 5);
    assert.equal(statements[0].value.value, 70);
    assert.equal(statements[1].value.value, 0.7);
    assert.equal(statements[2].value.value, 'B;C // # "motor"');
    assert.equal(statements[3].value.right.name, 'sensor2');
    assert.deepEqual(statements[3].value.right.start, { line: 4, column: 5, offset: source.indexOf('sensor2') });
    assert.equal(statements[4].expression.args[2].value, 'цель; значение');
    assert.deepEqual(text.parseText(' ; // empty'), []);
});

test('arrays distinguish zero-filled declarations, initializers, mutation and reads', () => {
    const statements = text.parseText('x[5]\ny[5] = {1, 4,\n 2, 3, 0}; x[2] = y[1]\nvalue = x[i]');
    assert.equal(statements[0].type, 'arrayDeclaration');
    assert.equal(statements[0].name, 'x');
    assert.equal(statements[0].size.value, 5);
    assert.equal(statements[0].items, null);
    assert.deepEqual(statements[1].items.map(item => item.value), [1, 4, 2, 3, 0]);
    assert.equal(statements[2].type, 'assignment');
    assert.equal(statements[2].target.index.value, 2);
    assert.equal(statements[2].value.target.name, 'y');
    assert.equal(statements[3].value.index.name, 'i');
    assert.equal(text.parseExpression('x[2]').type, 'index');
});

test('formulas lower calls, numbers and conditions with consistent precedence', () => {
    const context = {
        resolveName(name) {
            if (name === 'sensor1' || name === 'sensor2') return { code: 'Read_' + name + '()', type: 'Number' };
        },
        resolveCall(name, args) {
            if (name === 'Square' && args.length === 1) {
                return { code: 'Square(' + args[0].code + ')', type: 'Number', nativeDouble: true };
            }
        }
    };
    const lower = source => text.lowerExpression(text.parseExpression(source), context);
    assert.equal(lower('sensor1 / sensor2').code, 'static_cast<double>(Read_sensor1()) / static_cast<double>(Read_sensor2())');
    assert.deepEqual(lower('not sensor1 < 30 and true').type, 'Boolean');
    assert.equal(lower('Square(abs(-3))').code, 'Square(std::fabs(-3.0))');
    assert.equal(lower('-2 ** 2 ** 3').code, '-std::pow(2.0, std::pow(2.0, 3.0))');
    assert.equal(lower('1 + 2 * (3 + 4)').code, '1.0 + 2.0 * (3.0 + 4.0)');
    assert.equal(lower('1 - (2 - 3)').code, '1.0 - (2.0 - 3.0)');
    assert.equal(lower('2 * float(1 + 3)').code, '2.0 * (1.0 + 3.0)');
    assert.equal(lower('-(-3)').code, '-(-3.0)');
    assert.equal(lower('bool(true or false) and false').code, '(true || false) && false');
    assert.match(lower('"a;" + "b"').code, /std::string\("a;"\) \+ std::string\("b"\)/);
    assert.equal(lower('"a\\0b"').code, 'std::string("a\\000b", sizeof("a\\000b") - 1)');
});

test('lowering delegates typed declarations, assignments and shared EV3 command calls', () => {
    const context = {
        resolveName(name) {
            if (name === 'x') return { code: 'data', type: 'Array' };
        },
        resolveCall(name, args) {
            if (name === 'Tone') return { code: 'Tone(' + args.map(value => value.code).join(', ') + ')', type: 'Void' };
        },
        resolveAssignment(name, value) { return 'double ' + name + ' = ' + value.code + ';'; },
        resolveArray(name, size, items) { return 'declare(' + name + ', ' + size.code + ', {' + items.map(item => item.code).join(', ') + '});'; },
        resolveIndex(target, index) { return { code: target.code + '.at(' + index.code + ')', type: 'Number' }; },
        resolveIndexAssignment(target, index, value) { return target.code + '.at(' + index.code + ') = ' + value.code + ';'; }
    };
    const statements = text.parseText('x[2] = {2, 4}; x[1] = 8; result = x[0]; Tone(result, 500)');
    const code = text.lowerStatements(statements, {
        ...context,
        resolveName(name) { return name === 'result' ? { code: name, type: 'Number' } : context.resolveName(name); }
    });
    assert.deepEqual(code, [
        'declare(x, 2.0, {2.0, 4.0});',
        'data.at(1.0) = 8.0;',
        'double result = data.at(0.0);',
        'Tone(result, 500.0);'
    ]);
    assert.throws(() => text.lowerStatements(text.parseText('x = Tone(50)'), context), /не возвращает значение/);
});

test('syntax and unresolved names report source positions without treating the source as C++', () => {
    const invalidAt = (source, line, column) => {
        assert.throws(() => text.parseText(source), { name: 'TextSyntaxError', line, column });
    };
    invalidAt('speed = 70\nint target = 10', 2, 1);
    invalidAt('speed = 70\nvalue = @target', 2, 9);
    invalidAt('speed = 70\nvalue = "missing;', 2, 9);
    invalidAt('speed = 70 target = 20', 1, 12);
    invalidAt('if (true) { Tone(500) }', 1, 11);
    assert.throws(() => text.parseExpression('speed; other'), /одно выражение/);
    assert.throws(() => text.lowerExpression(text.parseExpression('1 + unknown')), {
        name: 'TextSyntaxError', line: 1, column: 5
    });
});

test('qualified EV3 mode values and catalog functions resolve through the same hooks', () => {
    const resolveName = name => name === 'ColorSensorMode::Reflected' ? { code: name, type: 'ColorSensorMode' } : undefined;
    const resolveCall = (name, args) => name === 'std::atan2' ? { code: name + '(' + args.map(arg => arg.code).join(', ') + ')', type: 'Number' } : undefined;
    assert.equal(text.lowerExpression(text.parseExpression('ColorSensorMode::Reflected'), { resolveName }).type, 'ColorSensorMode');
    assert.equal(text.lowerExpression(text.parseExpression('std::atan2(1, 2)'), { resolveCall }).code, 'std::atan2(1.0, 2.0)');
    assert.equal(text.parseExpression('::round(-0.5)').name, '::round');
    assert.throws(() => text.parseText('std::cerr = "hidden"'), /Слева от присваивания/);
    assert.throws(() => text.lowerExpression(text.parseExpression('std::unknown(1)'), { resolveCall }), /Не найдена команда/);
});
