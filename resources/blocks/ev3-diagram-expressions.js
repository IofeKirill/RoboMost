(function (root, factory) {
    const api = factory();
    if (typeof module === 'object' && module.exports) module.exports = api;
    else root.RoboMostDiagramExpressions = api;
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
    'use strict';

    const precedence = new Map([
        ['||', 1], ['&&', 2], ['==', 3], ['!=', 3],
        ['<', 4], ['<=', 4], ['>', 4], ['>=', 4],
        ['+', 5], ['-', 5], ['*', 6], ['/', 6], ['%', 6], ['**', 8]
    ]);
    const assignmentSigns = new Set(['=', '+=', '-=', '*=', '/=', '%=']);
    const comparisons = new Set(['==', '!=', '<', '<=', '>', '>=']);
    const types = new Set([
        'auto', 'bool', 'char', 'double', 'float', 'int', 'long', 'short', 'signed',
        'unsigned', 'void', 'const', 'static', 'string', 'vector'
    ]);
    const names = /[\p{L}_][\p{L}\p{M}\p{N}_]*/uy;
    const numbers = /(?:0[xX][0-9a-fA-F]+|(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)/y;
    const symbols = /(?:\*\*|::|==|!=|<=|>=|&&|\|\||[+\-*/%]=|[+\-*/%<>=!.(),;\[\]{}])/y;
    const stringEscapes = {
        '"': '"', "'": "'", '\\': '\\', n: '\n', r: '\r',
        t: '\t', b: '\b', f: '\f', v: '\v', '0': '\0'
    };
    const maxDepth = 96;

    class TextSyntaxError extends Error {
        constructor(message, node) {
            super(message);
            this.name = 'TextSyntaxError';
            this.start = node?.start || { line: 1, column: 1, offset: 0 };
            this.end = node?.end || this.start;
            this.line = this.start.line;
            this.column = this.start.column;
            this.offset = this.start.offset;
        }
    }

    function tokenize(source) {
        if (typeof source !== 'string') throw new TextSyntaxError('Ожидался текст.');
        if (source.length > 65536) throw new TextSyntaxError('В одном блоке допускается до 65 536 символов.');

        const tokens = [];
        let offset = 0;
        let line = 1;
        let column = 1;
        const position = () => ({ offset, line, column });
        const span = start => ({ start, end: position() });
        function add(type, value, start) {
            tokens.push({ type, value, ...span(start) });
        }
        function consume(length = 1) {
            offset += length;
            column += length;
        }
        function newline() {
            const start = position();
            offset += source[offset] === '\r' && source[offset + 1] === '\n' ? 2 : 1;
            line++;
            column = 1;
            add('newline', '\n', start);
        }
        function readString(quote, start) {
            consume();
            let value = '';
            while (offset < source.length && source[offset] !== quote) {
                const character = source[offset];
                if (character === '\n' || character === '\r') break;
                if (character === '\\') {
                    const escape = position();
                    consume();
                    const escaped = source[offset];
                    if (escaped === 'u') {
                        const hex = source.slice(offset + 1, offset + 5);
                        if (!/^[0-9a-fA-F]{4}$/.test(hex)) {
                            throw new TextSyntaxError('После \\u укажи четыре шестнадцатеричные цифры.', span(escape));
                        }
                        value += String.fromCharCode(parseInt(hex, 16));
                        consume(5);
                    } else {
                        if (!Object.hasOwn(stringEscapes, escaped)) {
                            throw new TextSyntaxError('Неизвестная управляющая последовательность в строке.', span(escape));
                        }
                        value += stringEscapes[escaped];
                        consume();
                    }
                } else {
                    value += character;
                    consume();
                }
            }
            if (source[offset] !== quote) throw new TextSyntaxError('Строка не закрыта кавычкой.', span(start));
            consume();
            if ([...value].some(character => character.length === 1 && /[\uD800-\uDFFF]/.test(character))) {
                throw new TextSyntaxError('Некорректный символ Unicode в строке.', span(start));
            }
            add('string', value, start);
        }
        function readBlockComment(start) {
            consume(2);
            while (offset < source.length && !source.startsWith('*/', offset)) {
                if (source[offset] === '\n' || source[offset] === '\r') newline();
                else consume();
            }
            if (offset === source.length) throw new TextSyntaxError('Комментарий не закрыт символами */.', span(start));
            consume(2);
        }
        while (offset < source.length) {
            const start = position();
            const character = source[offset];
            if (character === '\n' || character === '\r') {
                newline();
            } else if (/\s/u.test(character)) {
                consume();
            } else if (source.startsWith('//', offset) || character === '#') {
                while (offset < source.length && source[offset] !== '\n' && source[offset] !== '\r') consume();
            } else if (source.startsWith('/*', offset)) {
                readBlockComment(start);
            } else if (character === "'" || character === '"') {
                readString(character, start);
            } else {
                names.lastIndex = numbers.lastIndex = symbols.lastIndex = offset;
                const name = names.exec(source)?.[0];
                const number = name ? undefined : numbers.exec(source)?.[0];
                const symbol = name || number ? undefined : symbols.exec(source)?.[0];
                if (name) {
                    consume(name.length);
                    add('name', name, start);
                } else if (number) {
                    consume(number.length);
                    const value = Number(number);
                    if (!Number.isFinite(value)) throw new TextSyntaxError('Число выходит за доступный диапазон.', span(start));
                    add('number', value, start);
                } else if (symbol) {
                    consume(symbol.length);
                    add('symbol', symbol, start);
                } else {
                    consume();
                    throw new TextSyntaxError('Недопустимый символ «' + character + '».', span(start));
                }
            }
        }
        add('end', '', position());
        return tokens;
    }

    class Parser {
        constructor(source, {dottedCalls = false} = {}) {
            this.tokens = tokenize(source);
            this.dottedCalls = dottedCalls;
            this.index = 0;
            this.nesting = 0;
            this.recursion = 0;
            this.depths = new WeakMap();
        }
        current() {
            if (this.nesting) while (this.tokens[this.index].type === 'newline') this.index++;
            return this.tokens[this.index];
        }
        take() {
            const token = this.current();
            if (token.type !== 'end') this.index++;
            return token;
        }
        at(value) {
            const token = this.current();
            return token.type === 'symbol' && token.value === value;
        }
        match(value) {
            return this.at(value) ? this.take() : null;
        }
        expect(value) {
            const token = this.match(value);
            if (!token) throw new TextSyntaxError('Ожидался символ «' + value + '».', this.current());
            return token;
        }
        skipSeparators() {
            while (this.current().type === 'newline' || this.at(';')) this.take();
        }
        node(type, from, to, fields) {
            const result = { type, ...fields, start: from.start, end: to.end };
            const depths = Object.values(fields).flat().map(value => this.depths.get(value) || 0);
            const depth = Math.max(0, ...depths) + 1;
            if (depth > maxDepth) throw new TextSyntaxError('Слишком сложное выражение.', result);
            this.depths.set(result, depth);
            return result;
        }
        enclosed(callback) {
            this.nesting++;
            try {
                return callback();
            } finally {
                this.nesting--;
            }
        }
        items(close) {
            const values = [];
            while (!this.at(close)) {
                values.push(this.expression());
                if (!this.match(',')) break;
            }
            return { values, end: this.expect(close) };
        }
        identifier(token) {
            if (token.type !== 'name' || ['and', 'or', 'not', 'true', 'false'].includes(token.value)) {
                throw new TextSyntaxError('Ожидалось имя.', token);
            }
            return token.value;
        }
        name(first) {
            let last = first;
            let name;
            if (first.type === 'symbol') {
                last = this.take();
                name = '::' + this.identifier(last);
            } else {
                name = this.identifier(first);
            }
            while (this.match('::')) {
                last = this.take();
                name += '::' + this.identifier(last);
            }
            return this.node('name', first, last, { name });
        }
        primary() {
            const token = this.take();
            if (token.type === 'number' || token.type === 'string') {
                return this.node('literal', token, token, { value: token.value });
            }
            if (token.type === 'name' && (['true', 'false'].includes(token.value) || this.dottedCalls && ['True', 'False'].includes(token.value))) {
                return this.node('literal', token, token, { value: token.value.toLowerCase() === 'true' });
            }
            if (token.type === 'name' || (token.type === 'symbol' && token.value === '::')) return this.name(token);
            if (token.type === 'symbol' && token.value === '(') {
                return this.enclosed(() => {
                    const inner = this.expression();
                    const finish = this.expect(')');
                    const result = { ...inner, start: token.start, end: finish.end };
                    this.depths.set(result, this.depths.get(inner));
                    return result;
                });
            }
            throw new TextSyntaxError('Ожидалось число, строка, переменная или вызов.', token);
        }
        prefix() {
            const token = this.current();
            const isNot = token.type === 'name' && token.value === 'not';
            if (isNot || (token.type === 'symbol' && ['+', '-', '!'].includes(token.value))) {
                this.take();
                const operand = this.expression(isNot ? 3 : 7);
                return this.node('unary', token, operand, { operator: isNot ? '!' : token.value, operand });
            }
            let value = this.primary();
            for (;;) {
                if (this.match('(')) {
                    const memberCall = this.dottedCalls && value.type === 'member' && value.target.type === 'name';
                    if (value.type !== 'name' && !memberCall) throw new TextSyntaxError('Для вызова укажи имя команды или подпрограммы.', value);
                    const { values, end } = this.enclosed(() => this.items(')'));
                    const name = memberCall ? value.target.name + '.' + value.name : value.name;
                    value = this.node('call', value, end, { name, args: values });
                } else if (this.match('[')) {
                    const { index, end } = this.enclosed(() => ({ index: this.expression(), end: this.expect(']') }));
                    value = this.node('index', value, end, { target: value, index });
                } else if (this.match('.')) {
                    const member = this.take();
                    value = this.node('member', value, member, { target: value, name: this.identifier(member) });
                } else {
                    return value;
                }
            }
        }
        expression(minimum = 1) {
            if (++this.recursion > maxDepth) throw new TextSyntaxError('Слишком сложное выражение.', this.current());
            try {
                let left = this.prefix();
                for (;;) {
                    const token = this.current();
                    let operator = token.type === 'symbol' ? token.value : '';
                    if (token.type === 'name' && token.value === 'and') operator = '&&';
                    if (token.type === 'name' && token.value === 'or') operator = '||';
                    const priority = precedence.get(operator);
                    if (priority === undefined || priority < minimum) return left;
                    this.take();
                    const right = this.expression(priority + (operator === '**' ? 0 : 1));
                    left = this.node('binary', left, right, { operator, left, right });
                }
            } finally {
                this.recursion--;
            }
        }
        statement() {
            const first = this.current();
            const following = this.tokens[this.index + 1];
            if (first.type === 'name' && types.has(first.value) &&
                !(following.type === 'symbol' && following.value === '(')) {
                throw new TextSyntaxError('Тип определяется автоматически. Начни с имени переменной.', first);
            }
            const target = this.expression();
            const token = this.current();
            const indexedName = target.type === 'index' && target.target.type === 'name' && !target.target.name.includes('::');
            if (token.type !== 'symbol' || !assignmentSigns.has(token.value)) {
                if (indexedName) {
                    return this.node('arrayDeclaration', target, target, {
                        name: target.target.name, size: target.index, items: null
                    });
                }
                if (target.type !== 'call') throw new TextSyntaxError('Ожидалось присваивание, объявление массива или вызов.', target);
                return this.node('expressionStatement', target, target, { expression: target });
            }
            this.take();
            if (this.match('{')) {
                if (!indexedName || token.value !== '=') {
                    throw new TextSyntaxError('Для заполнения массива укажи имя и размер. Например, x[3] = {1, 2, 3}.', target);
                }
                const { values, end } = this.enclosed(() => this.items('}'));
                return this.node('arrayDeclaration', target, end, {
                    name: target.target.name, size: target.index, items: values
                });
            }
            if ((target.type !== 'name' && target.type !== 'index') ||
                (target.type === 'name' && target.name.includes('::'))) {
                throw new TextSyntaxError('Слева от присваивания укажи переменную или элемент массива.', target);
            }
            if (target.type === 'index' && token.value !== '=') {
                throw new TextSyntaxError('Для элемента массива используй обычное присваивание. Например, x[i] = x[i] + 1.', token);
            }
            const value = this.expression();
            return this.node('assignment', target, value, { target, value, operator: token.value });
        }
        expectSeparator() {
            const next = this.current();
            if (!['newline', 'end'].includes(next.type) && !this.at(';')) {
                throw new TextSyntaxError('Раздели инструкции новой строкой или точкой с запятой.', next);
            }
        }
    }

    function parseText(source, options) {
        const parser = new Parser(source, options);
        const statements = [];
        parser.skipSeparators();
        while (parser.current().type !== 'end') {
            statements.push(parser.statement());
            parser.expectSeparator();
            parser.skipSeparators();
        }
        return statements;
    }

    function parseExpression(source, options) {
        const parser = new Parser(source, options);
        parser.skipSeparators();
        const value = parser.expression();
        parser.skipSeparators();
        if (parser.current().type !== 'end') throw new TextSyntaxError('В этом поле ожидается одно выражение.', parser.current());
        return value;
    }

    function result(code, type, nativeDouble = false) {
        return nativeDouble ? { code, type, nativeDouble } : { code, type };
    }

    function operand(value, priority, code = value.code) {
        return code === value.code && value.priority < priority ? '(' + code + ')' : code;
    }

    function infix(operator, left, right, type, leftCode = left.code, rightCode = right.code, nativeDouble = false) {
        const priority = precedence.get(operator);
        return {
            ...result(operand(left, priority, leftCode) + ' ' + operator + ' ' + operand(right, priority + 1, rightCode), type, nativeDouble),
            priority
        };
    }

    function equalityOperand(value, code = value.code) {
        return operand(value, precedence.get('==') + 1, code);
    }

    function asNumber(value, node) {
        if (value.type === 'Number') return value.nativeDouble ? value.code : 'static_cast<double>(' + value.code + ')';
        if (value.type === 'Any' || value.type === 'Value') return 'RoboMost::Number(' + value.code + ')';
        throw new TextSyntaxError('Ожидалось число.', node);
    }

    function booleanValue(value, node) {
        if (value.type === 'Boolean') return value;
        if (value.type === 'Number') return infix('!=', value, result('0', 'Number'), 'Boolean');
        if (value.type === 'Any' || value.type === 'Value') return result('RoboMost::Boolean(' + value.code + ')', 'Boolean');
        throw new TextSyntaxError('Ожидалось условие.', node);
    }

    function asBoolean(value, node) {
        const boolean = booleanValue(value, node);
        return value.type === 'Number' ? '(' + boolean.code + ')' : boolean.code;
    }

    function asString(value, node) {
        if (value.type === 'String') return 'std::string(' + value.code + ')';
        if (value.type === 'Any' || value.type === 'Value') return 'RoboMost::Text(' + value.code + ')';
        throw new TextSyntaxError('Ожидался текст.', node);
    }

    function cppString(value) {
        const escape = { '\n': '\\n', '\r': '\\r', '\t': '\\t', '"': '\\"', '\\': '\\\\' };
        const quoted = '"' + value.replace(/[\x00-\x1f\x7f"\\]/g,
            char => escape[char] || '\\' + char.charCodeAt(0).toString(8).padStart(3, '0')) + '"';
        return value.includes('\x00') ? 'std::string(' + quoted + ', sizeof(' + quoted + ') - 1)' : quoted;
    }

    function literal(value) {
        if (typeof value === 'number') {
            const text = String(value);
            return result(/[.eE]/.test(text) ? text : text + '.0', 'Number', true);
        }
        if (typeof value === 'boolean') return result(String(value), 'Boolean');
        return result(cppString(value), 'String');
    }

    function lowerBinary(operator, left, right, node) {
        if (operator === '&&' || operator === '||') {
            return infix(operator, booleanValue(left, node.left), booleanValue(right, node.right), 'Boolean');
        }
        if (operator === '+' && left.type === 'String' && right.type === 'String') {
            return infix(operator, left, right, 'String', asString(left, node.left), asString(right, node.right));
        }
        if (comparisons.has(operator)) {
            if (['Any', 'Value'].includes(left.type) || ['Any', 'Value'].includes(right.type)) {
                if ([left.type, right.type].includes('Void')) throw new TextSyntaxError('Команда не возвращает значение.', node);
                const compare = result('RoboMost::Compare(' + left.code + ', ' + right.code + ')', 'Number');
                return infix(operator, compare, result('0', 'Number'), 'Boolean');
            }
            if (left.type === 'Boolean' && right.type === 'Boolean' && ['==', '!='].includes(operator)) {
                return infix(operator, left, right, 'Boolean');
            }
            if (left.type === 'String' && right.type === 'String') {
                return infix(operator, left, right, 'Boolean', asString(left, node.left), asString(right, node.right));
            }
            if (left.type === right.type && left.type !== 'Void' && left.type !== 'Number' && ['==', '!='].includes(operator)) {
                throw new TextSyntaxError('Сравни отдельные поля этого значения.', node);
            }
        }
        let leftCode = asNumber(left, node.left || node);
        let rightCode = asNumber(right, node.right || node);
        if (operator === '**') return result('std::pow(' + leftCode + ', ' + rightCode + ')', 'Number', true);
        if (operator === '%') return result('RoboMost::Modulo(' + leftCode + ', ' + rightCode + ')', 'Number', true);
        const comparison = comparisons.has(operator);
        if (left.intRange && right.intRange) {
            const [leftMin, leftMax] = left.intRange, [rightMin, rightMax] = right.intRange;
            const range = operator === '+' ? [leftMin + rightMin, leftMax + rightMax]
                : operator === '-' ? [leftMin - rightMax, leftMax - rightMin] : null;
            // Additive operations with bounded int readings can stay integer when the exact result fits.
            // Division and multiplication keep a double operand to preserve fractions and signed zero.
            if (comparison) return infix(operator, left, right, 'Boolean');
            if (range && range[0] >= -2147483648 && range[1] <= 2147483647) {
                return {...infix(operator, left, right, 'Number'), intRange: range};
            }
        }
        if (right.intRange) rightCode = right.code;
        if (left.intRange && !right.intRange) leftCode = left.code;
        return infix(operator, left, right, comparison ? 'Boolean' : 'Number', leftCode, rightCode, !comparison);
    }

    const numericFunctions = new Map([
        ['abs', ['std::fabs', 1]], ['round', ['RoboMost::Round', 1]],
        ['int', ['std::trunc', 1]], ['float', ['', 1]], ['sgn', ['Sign', 1]],
        ['sin', ['std::sin', 1]], ['cos', ['std::cos', 1]], ['tan', ['std::tan', 1]],
        ['sqrt', ['std::sqrt', 1]], ['floor', ['std::floor', 1]], ['ceil', ['std::ceil', 1]],
        ['min', ['std::min', 2]], ['max', ['std::max', 2]], ['pow', ['std::pow', 2]]
    ]);
    function lowerBuiltin(name, args, node) {
        const numeric = numericFunctions.get(name);
        if (numeric) {
            const [functionName, count] = numeric;
            if (args.length !== count) {
                throw new TextSyntaxError('У функции «' + name + '» должно быть аргументов: ' + count + '.', node);
            }
            const codes = args.map((argument, index) => asNumber(argument, node.args[index]));
            if (['sin', 'cos', 'tan'].includes(name)) codes[0] = 'DegreesToRadians(' + codes[0] + ')';
            if (functionName) return result(functionName + '(' + codes.join(', ') + ')', 'Number', name !== 'sgn');
            return {...result(codes[0], 'Number', true), priority: codes[0] === args[0].code ? args[0].priority : undefined};
        }
        if (name === 'str' || name === 'bool') {
            if (args.length !== 1) throw new TextSyntaxError('Функции «' + name + '» нужен один аргумент.', node);
            const argument = args[0];
            if (name === 'bool') return booleanValue(argument, node.args[0]);
            if (argument.type === 'Void') throw new TextSyntaxError('Команда не возвращает значение.', node.args[0]);
            return result('RoboMost::Text(' + argument.code + ')', 'String');
        }
        return undefined;
    }

    function lowerExpression(node, context = {}) {
        const lower = value => lowerExpression(value, context);
        switch (node.type) {
        case 'literal': return literal(node.value);
        case 'name': {
            const value = context.resolveName?.(node.name, node);
            if (value) return value;
            throw new TextSyntaxError('Неизвестное имя «' + node.name + '».', node);
        }
        case 'call': {
            const args = node.args.map(lower);
            const value = context.resolveCall?.(node.name, args, node) || lowerBuiltin(node.name, args, node);
            if (value) return value;
            throw new TextSyntaxError('Не найдена команда или подпрограмма «' + node.name + '».', node);
        }
        case 'unary': {
            const operand = lower(node.operand);
            if (node.operator === '!') {
                const boolean = booleanValue(operand, node.operand);
                return {...result('!' + cppUnaryOperand(boolean, boolean.code), 'Boolean'), priority: 7};
            }
            return {...result(node.operator + cppUnaryOperand(operand, asNumber(operand, node.operand)), 'Number', true), priority: 7};
        }
        case 'binary':
            return lowerBinary(node.operator, lower(node.left), lower(node.right), node);
        case 'index': {
            const value = context.resolveIndex?.(lower(node.target), lower(node.index), node);
            if (value) return value;
            throw new TextSyntaxError('Это значение нельзя читать по индексу.', node);
        }
        case 'member': {
            const value = context.resolveMember?.(lower(node.target), node.name, node);
            if (value) return value;
            throw new TextSyntaxError('У этого значения нет поля «' + node.name + '».', node);
        }
        default:
            throw new TextSyntaxError('Недопустимое выражение.', node);
        }
    }

    function lowerStatements(statements, context = {}) {
        const lower = value => lowerExpression(value, context);
        return statements.map(node => {
            if (node.type === 'expressionStatement') return lower(node.expression).code + ';';
            let code;
            if (node.type === 'arrayDeclaration') {
                code = context.resolveArray?.(node.name, lower(node.size), node.items?.map(lower) || null, node);
            } else if (node.type === 'assignment') {
                const value = lower(node.value);
                if (value.type === 'Void') throw new TextSyntaxError('Команда не возвращает значение.', node.value);
                if (node.target.type === 'index') {
                    code = context.resolveIndexAssignment?.(lower(node.target.target), lower(node.target.index), value, node);
                } else {
                    const assigned = node.operator === '=' ? value : lowerBinary(
                        node.operator[0], lower(node.target), value, { ...node, left: node.target, right: node.value }
                    );
                    code = context.resolveAssignment?.(node.target.name, assigned, node);
                }
            }
            if (typeof code !== 'string') throw new TextSyntaxError('Недопустимая инструкция.', node);
            return code;
        });
    }

    function cppUnaryOperand(value, code) {
        // Keep signs separate so two unary minuses cannot become a C++ decrement.
        return operand(value, /^[+-]/.test(code) ? 8 : 7, code);
    }

    return { TextSyntaxError, parseText, parseExpression, lowerExpression, lowerStatements, lowerBuiltin, asNumber, asBoolean, asString, equalityOperand };
});
