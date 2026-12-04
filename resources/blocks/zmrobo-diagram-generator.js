(function (root, factory) {
    const common = typeof module === 'object' && module.exports;
    const api = factory(
        common ? require('./ev3-diagram-generator.js') : root.RoboMostDiagramGenerator,
        common ? require('./ev3-diagram-expressions.js') : root.RoboMostDiagramExpressions,
        common ? require('./zmrobo-diagram-catalog.js') : root.RoboMostZmDiagramCatalog,
        common ? require('./zmrobo-generator.js') : root.ZmPython
    );
    if (common) module.exports = api;
    else root.RoboMostZmDiagramGenerator = api;
})(globalThis, function (flow, expressions, catalog, python) {
    'use strict';

    const controllers = new Set(['E6', 'M6', 'E7']);
    const taskCommands = new Map([
        ['startTask', '_diagram_start_task'], ['stopTask', '_diagram_stop_task'],
        ['waitTask', '_diagram_wait_task'], ['taskRunning', '_diagram_task_running']
    ]);
    const reserved = new Set(['startTask', 'stopTask', 'waitTask', 'taskRunning', 'StopIteration', 'Exception',
        'ValueError', 'IndexError', 'RuntimeError', 'next', 'pi', 'time']);
    const identifier = name => python.identifier(name) && !reserved.has(name);
    const fail = (message, node) => { throw new expressions.TextSyntaxError(message, node); };
    const parse = input => expressions.parseExpression(String(input), {dottedCalls: true});
    const operation = new Map([['&&', 'and'], ['||', 'or']]);
    const builtin = new Map([['abs', [1, 1]], ['round', [1, 2]], ['int', [1, 1]], ['float', [1, 1]],
        ['sgn', [1, 1]], ['pow', [2, 2]], ['min', [1, 64]], ['max', [1, 64]], ['bool', [1, 1]],
        ['str', [1, 1]], ['len', [1, 1]], ['print', [0, 64]]]);
    const mathFunctions = new Set(['sin', 'cos', 'tan', 'sqrt', 'floor', 'ceil']);
    const sensorCalls = {
        light: ['sensor.GetLightSensor'], touch: ['sensor.GetTouch'], sonar: ['sensor.GetUltrasound'],
        laser: ['sensor.GetLaserDist', 1], ir: ['sensor.GetShortIRDist'], color: ['sensor.GetColorSensor', 4],
        gyro: ['sensor.GetAHRS', 3, 0], eye: ['sensor.GetSmartEyeDist']
    };

    function nativePythonRows(code) {
        let quote = '', bracketDepth = 0, continued = false, indent = Infinity;
        const rows = String(code).replace(/\r\n?/g, '\n').split('\n').map((line, index) => {
            const sourceLine = index + 1, column = line.indexOf('\0') + 1;
            if (column) fail('В коде Python есть нулевой символ.', {start:{line:sourceLine, column}});
            const verbatim = Boolean(quote);
            const prefix = line.match(/^[ \t\f]*/)[0];
            const width = [...prefix].reduce((length, character) =>
                character === '\t' ? length + 8 - length % 8 : character === '\f' ? 0 : length + 1, 0);
            const body = line.slice(prefix.length);
            if (!quote && !bracketDepth && !continued && body && !body.startsWith('#')) indent = Math.min(indent, width);
            continued = false;
            for (let cursor = 0; cursor < line.length; cursor++) {
                const character = line[cursor];
                if (quote) {
                    if (character === '\\') {
                        continued = cursor === line.length - 1;
                        cursor++;
                    } else if (line.startsWith(quote, cursor)) {
                        cursor += quote.length - 1;
                        quote = '';
                    }
                } else if (character === '#') {
                    break;
                } else if (character === '"' || character === "'") {
                    quote = line.startsWith(character.repeat(3), cursor) ? character.repeat(3) : character;
                    cursor += quote.length - 1;
                } else if ('([{'.includes(character)) {
                    bracketDepth++;
                } else if (')]}'.includes(character)) {
                    bracketDepth = Math.max(0, bracketDepth - 1);
                } else if (character === '\\' && cursor === line.length - 1) {
                    continued = true;
                }
            }
            if (quote.length === 1 && !continued) quote = '';
            return {line, body, width, sourceLine, verbatim};
        });
        if (indent === Infinity) indent = 0;
        return rows.filter(row => row.body || row.verbatim).map(row => ({
            code: row.verbatim ? row.line : ' '.repeat(Math.max(0, row.width - indent)) + row.body,
            sourceLine: row.sourceLine,
            verbatim: row.verbatim
        }));
    }

    function parseNode(node) {
        const fields = node.fields;
        switch (node.kind) {
        case 'text': return fields.mode === 'native' ? {native: nativePythonRows(fields.text ?? '')}
            : {statements: expressions.parseText(fields.text || '', {dottedCalls: true})};
        case 'while': case 'if': case 'waitUntil': return {condition: parse(fields.condition || '')};
        case 'repeat': return {count: parse(fields.count || '')};
        case 'for': return {range: ['start', 'end', 'step'].map((key, index) => parse(fields[key] ?? [0, 10, 1][index]))};
        case 'switch': return {choice: parse(fields.value || ''), cases: (fields.cases || []).map(parse)};
        case 'return': return {value: String(fields.value ?? '').trim() ? parse(fields.value) : null};
        case 'command': case 'call': case 'timerRead': {
            const rawArgs = fields.args ?? [];
            if (!Array.isArray(rawArgs)) fail('Аргументы команды должны быть списком.', node);
            const args = rawArgs.map((arg, index) => {
                if (arg == null || String(arg).trim() === '') return null;
                if (index === 0 && taskCommands.has(fields.commandId) && !/^["']/.test(arg)) return {type:'literal',value:String(arg)};
                return parse(arg);
            });
            return {args, result: String(fields.result ?? '').trim()};
        }
        default: return {};
        }
    }

    function leadingInitializations(main, routines) {
        const initialized = new Set(), used = new Set();
        function recordReads(expression) {
            if (!expression) return true;
            switch (expression.type) {
            case 'literal': return true;
            case 'name': used.add(expression.name); return true;
            case 'unary': return recordReads(expression.operand);
            case 'binary': return recordReads(expression.left) && recordReads(expression.right);
            case 'index': return recordReads(expression.target) && recordReads(expression.index);
            case 'call': return !routines.has(expression.name) && expression.args.every(recordReads);
            default: return false;
            }
        }
        let id = main.outgoing.get(main.start)?.get('next');
        const visited = new Set();
        while (id && !visited.has(id) && main.incoming.get(id).length === 1) {
            visited.add(id);
            const {kind, parsed} = main.nodes.get(id);
            if (kind === 'text') {
                for (const statement of parsed.statements) {
                    if (statement.type !== 'assignment' || statement.operator !== '=' || statement.target.type !== 'name' ||
                        !recordReads(statement.value)) return initialized;
                    if (!used.has(statement.target.name)) initialized.add(statement.target.name);
                }
            } else if (kind !== 'comment') break;
            id = main.outgoing.get(id).get('next');
        }
        return initialized;
    }

    function generate(project, options = {}) {
        const errors = [], warnings = [], sourceMap = [], commands = new Set();
        const imports = new Set(), helpers = new Set();
        let graphs = [], currentGraph, currentNode;
        const report = error => errors.push({message: error.message || String(error), diagramId: currentGraph?.id,
            nodeId: currentNode?.id, line: error.line, column: error.column});
        const result = (code = '') => {
            flow.orderDiagnostics(errors, graphs);
            flow.orderDiagnostics(warnings, graphs);
            const diagnostics = [
                ...errors.map(error => ({...error, severity:'error', blockId:error.nodeId})),
                ...warnings.map(warning => ({...warning, severity:'warning', blockId:warning.nodeId}))
            ];
            return {code, source:code, errors, warnings, diagnostics, firstDiagnostic:diagnostics[0] || null,
                sourceMap:code ? sourceMap : [], commands:[...commands]};
        };
        try {
            const controller = project?.controller;
            if (project?.format !== 'robomost-diagram' || project.version !== 1 || project.platform !== 'zmrobo' ||
                project.language !== 'python' || !controllers.has(controller)) fail('Неверный формат блок-схемы ZMROBO.');
            if (JSON.stringify(project).length > 2000000) fail('Размер блок-схемы больше 2 МБ.');
            const main = flow.graph(project.main, 'main', errors, warnings);
            const functions = (project.functions || []).map(item => flow.graph(item, 'function', errors, warnings));
            const tasks = (project.tasks || []).map(item => flow.graph(item, 'task', errors, warnings));
            graphs = [main, ...functions, ...tasks];
            if (new Set(graphs.map(item => item.id)).size !== graphs.length) fail('Есть схемы с одинаковыми идентификаторами.');
            for (const graph of graphs) flow.analyzeRegions(graph, errors, identifier);
            if (errors.length) return result();

            const catalogue = catalog.forController(controller);
            const byId = new Map(catalogue.commands.map(command => [command.id, command]));
            const byFunction = new Map(catalogue.commands.map(command => [command.function, command]));
            const shortCalls = new Map();
            for (const command of catalogue.commands) {
                const short = command.function.split('.').at(-1);
                shortCalls.set(short, shortCalls.has(short) ? null : command);
            }
            const robot = options.robot || {};
            const robotSensors = robot.sensors || project.sensors || [];
            const sensorDevices = Array.isArray(robotSensors) ? robotSensors : [];
            const aliases = new Map();
            const savedNames = robot.programPortNames || project.portNames;
            const portNames = savedNames || {
                motorNames: robot.motorNames,
                sensorNames: {
                    ...Object.fromEntries(sensorDevices.filter(device => device.name).map(device => [device.port, device.name])),
                    ...robot.sensorNames
                }
            };
            for (const [kind, names] of [['motor', portNames.motorNames], ['sensor', portNames.sensorNames]]) {
                for (const [port, text] of Object.entries(names || {})) {
                    if (!text) continue;
                    const value = /^[A-H]$/.test(port) ? port.charCodeAt(0) - 64 : Number(port);
                    const entries = savedNames ? [text] : String(text).split(',').map(name => name.trim());
                    for (const name of entries) {
                        if (!identifier(name) || aliases.has(name) || !Number.isInteger(value) || value < 1 ||
                            value > catalog.portLimit(controller, kind)) fail('Некорректное или повторяющееся имя порта: ' + name);
                        aliases.set(name, value);
                    }
                }
            }
            const sensors = new Map(sensorDevices.map(device => [Number(device.port), device]));
            const routines = new Map(), routineIds = new Map();
            for (const graph of graphs) {
                currentGraph = graph;
                currentNode = null;
                graph.ordered = [...graph.reachable].map(id => graph.nodes.get(id));
                graph.params = [];
                graph.symbols = new Map();
                graph.returnType = graph.kind === 'function' ? graph.definition.returnType || 'Void' : 'Void';
                if (graph !== main) {
                    const name = graph.definition.name;
                    if (!identifier(name) || aliases.has(name) || routines.has(name) || shortCalls.has(name)) fail('Недопустимое или повторяющееся имя: ' + name);
                    graph.name = name;
                    routines.set(name, graph);
                    routineIds.set(graph.id, graph);
                    if (graph.kind === 'function') graph.params = (graph.definition.parameters || []).map(param => param.name);
                    if (new Set(graph.params).size !== graph.params.length || graph.params.some(name => !identifier(name) || aliases.has(name))) {
                        fail('Недопустимое или повторяющееся имя параметра.');
                    }
                }
                for (const node of graph.ordered) {
                    currentNode = node;
                    try { node.parsed = parseNode(node); } catch (error) { report(error); }
                }
                graph.hasNative = graph.ordered.some(node => node.parsed?.native);
            }
            const hasTasks = tasks.length > 0 || graphs.some(graph => graph.parallelGroups.size);
            if (hasTasks) { imports.add('_thread'); imports.add('rcu'); }
            for (const graph of graphs) {
                currentGraph = graph;
                for (const node of graph.ordered) {
                    currentNode = node;
                    if (!node.parsed) continue;
                    const names = [];
                    for (const statement of node.parsed.statements || []) {
                        if (statement.type === 'arrayDeclaration') names.push([statement.name, statement]);
                        if (statement.type === 'assignment' && statement.target.type === 'name') names.push([statement.target.name, statement]);
                    }
                    if (node.parsed.result) names.push([node.parsed.result, node]);
                    for (const [name, syntax] of names) {
                        try {
                            if (!identifier(name) || aliases.has(name) || routines.has(name) || shortCalls.has(name)) fail('Недопустимое имя переменной: ' + name, syntax);
                            if (graph.countersAt.get(node.id)?.has(name)) fail('Счётчик цикла можно только читать.', syntax);
                            if (!graph.params.includes(name) && (graph === main || !main.symbols.has(name))) {
                                if (!graph.symbols.has(name)) graph.symbols.set(name, syntax.type === 'arrayDeclaration' ? '[]' : '0');
                            }
                        } catch (error) { report(error); }
                    }
                }
            }
            if (errors.length) return result();

            function useCommand(command, args, syntax, milliseconds = false) {
                if (!command) fail('Команда недоступна для ' + controller + '.', syntax);
                if (args.length > command.args.length) fail('Слишком много аргументов команды «' + command.title + '».', syntax);
                imports.add(command.function.split('.')[0]);
                commands.add(command.id);
                if (command.buttonWait) {
                    const checkpoint = hasTasks ? '\n    _diagram_checkpoint()' : '';
                    return 'while ' + command.buttonWait + ':' + checkpoint + '\n    rcu.SetWaitForTime(0.01)';
                }
                const actual = command.args.map((arg, index) => {
                    const input = args[index];
                    let code = input ? lower(input) : python.literal(arg.default);
                    if (arg.restrictPorts) {
                        const port = !input ? arg.default : input.type === 'literal' ? input.value :
                            aliases.get(input.name) ?? (/^[1-8]$/.test(code) ? Number(code) : undefined);
                        if (port !== undefined && !arg.options.some(([option]) => Number(option) === port))
                            fail('Для этой команды доступны порты ' + arg.options.map(([,label]) => label).join(', ') + '.', input ?? syntax);
                    }
                    if (arg.unit === 'seconds' && milliseconds && input) {
                        code = input.type === 'literal' && typeof input.value === 'number'
                            ? String(input.value / 1000) : '(' + code + ') / 1000';
                    }
                    return code;
                });
                return command.function + '(' + actual.join(', ') + ')';
            }
            function useTimer(reset, syntax) { return useCommand(byId.get(reset ? 'rcu.SetSysTime' : 'rcu.GetSysTime'), [], syntax); }
            function assignName(name, node) {
                if (currentGraph.countersAt.get(currentNode.id)?.has(name)) fail('Счётчик цикла можно только читать.', node);
                if (currentGraph.params.includes(name) || currentGraph.symbols.has(name)) return name;
                if (main.symbols.has(name)) {
                    currentGraph.globals.add(name);
                    return name;
                }
                fail('Недопустимое имя переменной: ' + name, node);
            }
            function recoverTask(command, args, syntax) {
                const arg = args[0];
                const task = routines.get(arg?.name ?? arg?.value) || routineIds.get(arg?.name ?? arg?.value);
                if (args.length !== 1 || task?.kind !== 'task') fail('Выбери существующую параллельную задачу.', syntax);
                commands.add(command);
                return taskCommands.get(command) + '(' + task.name + ')';
            }
            function callRoutine(routine, args, syntax) {
                if (!routine || routine.kind !== 'function') fail('Выбери существующую подпрограмму.', syntax);
                if (args.length !== routine.params.length || args.some(arg => !arg)) fail('Неверное число аргументов подпрограммы «' + routine.name + '».', syntax);
                return routine.name + '(' + args.map(item => lower(item)).join(', ') + ')';
            }
            function lower(node, allowVoid = false) {
                switch (node.type) {
                case 'literal': return python.literal(node.value);
                case 'name': {
                    const name = node.name, counter = currentGraph.countersAt.get(currentNode.id)?.get(name);
                    if (counter) return counterName(currentGraph, counter.id);
                    if (currentGraph.params.includes(name) || currentGraph.symbols.has(name) || main.symbols.has(name) || aliases.has(name)) return name;
                    const port = /^(?:[PM]|[Ss])([1-8])$/.exec(name);
                    if (port && Number(port[1]) <= catalog.portLimit(controller, name[0] === 'M' ? 'motor' : 'sensor')) return port[1];
                    if (name === 'pi') { imports.add('math'); return 'math.pi'; }
                    const encoder = /^encoder([1-8]|[A-H])$/.exec(name);
                    if (encoder) {
                        const value = /^[A-H]$/.test(encoder[1]) ? encoder[1].charCodeAt(0) - 64 : Number(encoder[1]);
                        if (value > catalog.portLimit(controller, 'motor')) fail('У контроллера нет моторного порта ' + value + '.', node);
                        return useCommand(byId.get('motor.GetMotorCode'), [{type:'literal',value}], node);
                    }
                    const match = /^sensor([1-8])$/.exec(name);
                    if (match) {
                        const value = Number(match[1]), device = sensors.get(value);
                        const call = sensorCalls[device?.type];
                        if (!call) fail('Укажи подходящий датчик на порту ' + value + '.', node);
                        const command = byId.get(call[0]);
                        return useCommand(command, [value, ...call.slice(1)].map(value=>({type:'literal',value})), node);
                    }
                    if (currentGraph.hasNative && identifier(name)) return name;
                    fail('Неизвестное имя «' + name + '».', node);
                    break;
                }
                case 'unary': return '(' + (node.operator === '!' ? 'not ' : node.operator) + lower(node.operand) + ')';
                case 'binary': return '(' + lower(node.left) + ' ' + (operation.get(node.operator) || node.operator) + ' ' + lower(node.right) + ')';
                case 'index':
                    helpers.add('array');
                    return lower(node.target) + '[_diagram_index(' + lower(node.index) + ')]';
                case 'call': {
                    const {name, args} = node;
                    const routine = routines.get(name);
                    if (routine) {
                        if (routine.returnType === 'Void' && !allowVoid) fail('Подпрограмма не возвращает значение.', node);
                        return callRoutine(routine, args, node);
                    }
                    if (taskCommands.has(name)) {
                        if (name !== 'taskRunning' && !allowVoid) fail('Команда не возвращает значение.', node);
                        return recoverTask(name, args, node);
                    }
                    if (name === 'time') {
                        if (!args.length) return useTimer(false, node);
                        if (allowVoid && args.length === 1 && args[0].type === 'literal' && args[0].value === 0) return useTimer(true, node);
                        fail('Используй time() для чтения или time(0) для сброса таймера.', node);
                    }
                    const command = byId.get(name) || byFunction.get(name) || shortCalls.get(name);
                    if (command) {
                        if (command.returnType === 'Void' && !allowVoid) fail('Команда не возвращает значение.', node);
                        return useCommand(command, args, node);
                    }
                    const limits = builtin.get(name);
                    if (limits) {
                        if (args.length < limits[0] || args.length > limits[1]) fail('Неверное число аргументов функции «' + name + '».', node);
                        if (name === 'print' && !allowVoid) fail('Команда не возвращает значение.', node);
                        if (name === 'sgn') helpers.add('sign');
                        return name + '(' + args.map(item => lower(item)).join(', ') + ')';
                    }
                    if (name === 'random' && args.length === 2) {
                        imports.add('random');
                        return 'random.randint(int(' + lower(args[0]) + '), int(' + lower(args[1]) + '))';
                    }
                    if (mathFunctions.has(name) && args.length === 1) {
                        imports.add('math');
                        const code = lower(args[0]);
                        return 'math.' + name + '(' + (['sin','cos','tan'].includes(name) ? 'math.radians(' + code + ')' : code) + ')';
                    }
                    if (currentGraph.hasNative && identifier(name))
                        return name + '(' + args.map(item => lower(item)).join(', ') + ')';
                    fail('Не найдена команда или подпрограмма «' + name + '».', node);
                    break;
                }
                default: fail('Недопустимое выражение.', node);
                }
            }
            function statementCode(statement) {
                if (statement.type === 'expressionStatement') return lower(statement.expression, true);
                if (statement.type === 'arrayDeclaration') {
                    helpers.add('array');
                    return assignName(statement.name, statement) + ' = _diagram_array(' + lower(statement.size) +
                        ', [' + (statement.items || []).map(item => lower(item)).join(', ') + '])';
                }
                const target = statement.target.type === 'name' ? assignName(statement.target.name, statement) : lower(statement.target);
                return target + ' ' + statement.operator + ' ' + lower(statement.value);
            }
            for (const graph of graphs) {
                currentGraph = graph;
                graph.globals = new Set();
                for (const node of graph.ordered) {
                    currentNode = node;
                    const {parsed, fields} = node;
                    node.statements = [];
                    const emit = (code, at) => {
                        for (const line of code.split('\n')) node.statements.push({code:line, sourceLine:at?.start?.line});
                    };
                    try {
                        switch (node.kind) {
                        case 'text':
                            if (parsed.native) node.statements = parsed.native;
                            else for (const statement of parsed.statements) emit(statementCode(statement), statement);
                            break;
                        case 'comment':
                            for (const row of String(fields.text || '').replace(/\0/g, '').split(/\r\n?|\n/)) emit('# ' + row);
                            break;
                        case 'timerReset': emit(useTimer(true, node)); break;
                        case 'timerRead': case 'command': case 'call': {
                            const command = byId.get(fields.commandId), routine = routineIds.get(fields.functionId);
                            const specialTask = taskCommands.has(fields.commandId);
                            const type = node.kind === 'call' ? routine?.returnType : node.kind === 'timerRead' || fields.commandId === 'taskRunning' ? 'Number' : command?.returnType || 'Void';
                            if (parsed.result && type === 'Void') fail('Команда не возвращает значение.', node);
                            if (node.kind === 'timerRead' && !parsed.result) fail('Укажи переменную для времени.', node);
                            const code = node.kind === 'timerRead' ? useTimer(false, node) : node.kind === 'call'
                                ? callRoutine(routine, parsed.args, node) : specialTask ? recoverTask(fields.commandId, parsed.args, node)
                                : useCommand(command, parsed.args, node, fields.timeUnit !== 'seconds');
                            emit(parsed.result ? assignName(parsed.result, node) + ' = ' + code : code);
                            break;
                        }
                        case 'if': case 'while': node.condition = lower(parsed.condition); break;
                        case 'waitUntil':
                            imports.add('rcu'); commands.add('rcu.SetWaitForTime');
                            emit('while not (' + lower(parsed.condition) + '):');
                            if (hasTasks) emit('    _diagram_checkpoint()');
                            emit('    rcu.SetWaitForTime(0.001)');
                            break;
                        case 'repeat': node.count = lower(parsed.count); break;
                        case 'for': helpers.add('range'); node.range = parsed.range.map(item => lower(item)); break;
                        case 'switch': node.choice = lower(parsed.choice); node.cases = parsed.cases.map(item => lower(item)); break;
                        case 'end':
                            if (graph.returnType !== 'Void') fail('До «Конца» можно дойти без возвращаемого значения.', node);
                            emit('return'); break;
                        case 'return':
                            if (graph === main) fail('Для завершения главной схемы используй «Конец».', node);
                            if (Boolean(parsed.value) !== (graph.returnType !== 'Void')) fail('Проверь возвращаемое значение подпрограммы.', node);
                            emit(parsed.value ? 'return ' + lower(parsed.value) : 'return'); break;
                        }
                    } catch (error) { report(error); }
                }
            }
            if (errors.length) return result();

            const mainBody = buildBody(main, hasTasks);
            // With a single terminal return, the main diagram can run as ordinary Python statements.
            const final = mainBody.at(-1);
            const flatMain = !hasTasks && !main.hasNative && final?.level === 1 && final.code === 'return' &&
                !mainBody.slice(0, -1).some(row => row.code === 'return');
            const initialized = flatMain ? leadingInitializations(main, routines) : new Set();
            const lines = [];
            function emit(code = '', level = 0, graph, node, sourceLine, verbatim = false) {
                lines.push(code && !verbatim ? '    '.repeat(level) + code : code);
                if (node) sourceMap.push({line:lines.length, diagramId:graph.id, nodeId:node.id, sourceLine});
            }
            for (const name of [...imports].sort()) emit('import ' + name);
            if (imports.size) emit();
            if (aliases.size) {
                emit('# ---------- Настройки моторов и датчиков ----------');
                emit('# RoboMost: program ports');
                for (const [name, port] of aliases) emit(name + ' = ' + port);
                emit('# --------------------------------------------------');
                emit();
            }
            for (const helper of helpers) { for (const line of support[helper].split('\n')) emit(line); emit(); }
            if (hasTasks) { for (const line of taskSupport.split('\n')) emit(line); emit(); }
            const defaults = [...main.symbols].filter(([name]) => !initialized.has(name));
            for (const [name, init] of defaults) emit(name + ' = ' + init);
            if (defaults.length) emit();
            for (const graph of [...functions, ...tasks, ...(flatMain ? [] : [main])]) {
                const body = graph === main ? mainBody : buildBody(graph, hasTasks);
                emit('def ' + (graph === main ? '_diagram_main' : graph.name) + '(' + graph.params.join(', ') + '):');
                const writeGlobals = graph === main ? [...main.symbols.keys()] : [...graph.globals];
                if (writeGlobals.length) emit('global ' + writeGlobals.join(', '), 1);
                if (graph !== main) for (const [name, init] of graph.symbols) emit(name + ' = ' + init, 1);
                for (const row of body) emit(row.code, row.level, graph, row.node, row.sourceLine, row.verbatim);
                emit();
            }
            if (flatMain) {
                if (mainBody.length === 1) emit('pass',0,main,final.node);
                for (const row of mainBody.slice(0, -1)) emit(row.code, row.level - 1, main, row.node, row.sourceLine, row.verbatim);
            } else if (hasTasks) {
                emit('try:');
                emit('_diagram_main()', 1);
                emit('finally:');
                emit('_diagram_stop_remaining_tasks()', 1);
            } else emit('_diagram_main()');
            emit();
            for (const id of commands) {
                const command = byId.get(id);
                if (command && !(options.scene3D ? command.sim3d ?? command.sim : command.sim)) {
                    warnings.push({diagramId:main.id, message:'Команда «' + command.title + '» недоступна в ' + (options.scene3D ? '3D' : '2D') + '-модели.'});
                }
            }
            return result(lines.join('\n'));
        } catch (error) { report(error); return result(); }
    }

    const support = {
        sign: `def sgn(value):
    return (value > 0) - (value < 0)`,
        array: `def _diagram_index(value):
    index = int(value)
    if index < 0 or index != value:
        raise IndexError('Индекс должен быть целым неотрицательным числом')
    return index

def _diagram_array(size, values):
    count = _diagram_index(size)
    if count < 1 or count < len(values):
        raise ValueError('Проверь размер массива')
    return values + [0] * (count - len(values))`,
        range: `def _diagram_range(start, stop, step):
    if not step or not (float('-inf') < start < float('inf') and float('-inf') < stop < float('inf') and float('-inf') < step < float('inf')):
        raise ValueError('Укажи конечные границы и ненулевой шаг цикла')
    index = 0
    value = start
    while value < stop if step > 0 else value > stop:
        yield value
        index += 1
        next_value = start + index * step
        if next_value == value:
            raise ValueError('Шаг слишком мал для счётчика')
        value = next_value`
    };
    const taskSupport = `class _DiagramTaskStopped(Exception):
    pass

_diagram_tasks = {}
_diagram_running = {}

def _diagram_checkpoint():
    state = _diagram_running.get(_thread.get_ident())
    if state is not None and state[0]:
        raise _DiagramTaskStopped()

def _diagram_run_task(function, state):
    key = _thread.get_ident()
    _diagram_running[key] = state
    try:
        _diagram_checkpoint()
        function()
    except _DiagramTaskStopped:
        pass
    except Exception as error:
        state[1] = error
    finally:
        del _diagram_running[key]
        state[2] = True

def _diagram_start_task(function):
    if _diagram_task_running(function):
        return
    state = [False, None, False]
    _diagram_tasks[function] = state
    try:
        _thread.start_new_thread(_diagram_run_task, (function, state))
    except Exception:
        state[2] = True
        raise

def _diagram_task_running(function):
    state = _diagram_tasks.get(function)
    return state is not None and not state[2]

def _diagram_wait_task(function):
    state = _diagram_tasks.get(function)
    if state is None:
        return
    if state is _diagram_running.get(_thread.get_ident()):
        raise RuntimeError('Задача не может ожидать саму себя')
    while not state[2]:
        _diagram_checkpoint()
        rcu.SetWaitForTime(0.001)
    if _diagram_tasks.get(function) is state:
        del _diagram_tasks[function]
    if state[1] is not None:
        raise state[1]

def _diagram_stop_task(function):
    state = _diagram_tasks.get(function)
    if state is None:
        return
    state[0] = True
    _diagram_checkpoint()
    _diagram_wait_task(function)

def _diagram_stop_remaining_tasks():
    while _diagram_tasks:
        tasks = list(_diagram_tasks)
        for function in tasks:
            state = _diagram_tasks.get(function)
            if state is not None:
                state[0] = True
        for function in tasks:
            _diagram_wait_task(function)

def _diagram_parallel(functions):
    started = []
    try:
        for function in functions:
            _diagram_start_task(function)
            started.append(function)
        for function in functions:
            _diagram_wait_task(function)
    finally:
        for function in started:
            if function in _diagram_tasks:
                _diagram_tasks[function][0] = True
        for function in started:
            state = _diagram_tasks.get(function)
            if state is not None:
                while not state[2]:
                    rcu.SetWaitForTime(0.001)
                if _diagram_tasks.get(function) is state:
                    del _diagram_tasks[function]`;

    function buildBody(graph, checkpoints, entry = graph.start, ids = graph.reachable, boundary) {
        const nodes = new Map(), outgoing = new Map(), incoming = new Map();
        const reachable = new Set(ids);
        if (boundary) reachable.add(boundary);
        for (const id of reachable) {
            for (const member of graph.parallelGroups.get(id)?.members || []) reachable.delete(member);
        }
        for (const id of reachable) {
            const node = {...graph.nodes.get(id)}, group = graph.parallelGroups.get(id);
            nodes.set(id, node);
            incoming.set(id, []);
            if (id === boundary) {
                node.kind = 'end';
                node.statements = [{code:'return'}];
                outgoing.set(id, new Map());
            } else if (group) {
                node.branches = group.branches.map(branch => buildBody(graph, checkpoints, branch.entry, branch.nodes, group.join));
                outgoing.set(id, new Map([['next', group.join]]));
            } else outgoing.set(id, graph.outgoing.get(id));
        }
        for (const [id, exits] of outgoing) for (const target of exits.values()) incoming.get(target).push(id);
        const view = {...graph, start:entry, reachable, nodes, outgoing, incoming};
        return structured(view, checkpoints) || dispatch(view, checkpoints);
    }

    function writeNode(graph, write, level, node) {
        for (const {code, sourceLine, verbatim} of node.statements) write(level, code, node, sourceLine, verbatim);
        if (!node.branches) return;
        const names = node.branches.map((body, index) => {
            const name = `_diagram_branch${graph.ordered.findIndex(item => item.id === node.id)}_${index + 1}`;
            write(level, `def ${name}():`, node);
            const globals = graph.kind === 'main' ? [...graph.symbols.keys()] : [...graph.globals];
            const locals = graph.kind === 'main' ? [] : [...graph.params, ...graph.symbols.keys()];
            if (globals.length) write(level + 1, 'global ' + globals.join(', '), node);
            if (locals.length) write(level + 1, 'nonlocal ' + locals.join(', '), node);
            for (const row of body) write(level + row.level, row.code, row.node, row.sourceLine, row.verbatim);
            return name;
        });
        write(level, '_diagram_parallel((' + names.join(', ') + '))', node);
    }

    function structured(graph, checkpoints) {
        if (graph.reachable.size > 1000) return null;
        const fallback = Symbol('irreducible'), emitted = new Set(), rows = [];
        const write = (level, code, node, sourceLine, verbatim) => rows.push({level, code, node, sourceLine, verbatim});
        let serial = 0, regions = 0;
        const mark = node => {
            if (emitted.has(node.id)) throw fallback;
            emitted.add(node.id);
        };
        function suite(entry, allowed, stops, level, node) {
            const start = rows.length;
            region(entry, allowed, stops, level);
            if (!rows.slice(start).some(row => !row.code.trimStart().startsWith('#'))) write(level, 'pass', node);
        }
        function branch(node, allowed, stops, level) {
            const outgoing = graph.outgoing.get(node.id);
            if (node.kind === 'repeat' || node.kind === 'for') throw fallback;
            if (!['if','while','switch'].includes(node.kind)) {
                writeNode(graph, write, level, node);
                return outgoing.get('next');
            }
            const targets = flow.outputs(node).map(output => outgoing.get(output));
            const join = flow.commonTarget(targets, allowed, stops, graph);
            const boundaries = new Map(stops);
            if (join) boundaries.set(join, '');
            if (node.kind === 'switch') {
                const choice = `_diagram_choice${serial++}`;
                write(level, `${choice} = ${node.choice}`, node);
                if (node.cases.length) {
                    node.cases.forEach((value, index) => {
                        write(level, `${index ? 'elif' : 'if'} ${choice} == (${value}):`, node);
                        suite(targets[index], allowed, boundaries, level + 1, node);
                    });
                    write(level, 'else:', node);
                    suite(targets.at(-1), allowed, boundaries, level + 1, node);
                }
            } else {
                const [yes, no] = targets;
                write(level, `if ${node.condition}:`, node);
                suite(yes, allowed, boundaries, level + 1, node);
                if (no !== join || stops.get(join)) {
                    write(level, 'else:', node);
                    suite(no, allowed, boundaries, level + 1, node);
                }
            }
            return join;
        }
        function loop(header, component, allowed, stops, level) {
            const outgoing = graph.outgoing.get(header.id), exits = new Set();
            for (const id of component) {
                if (id !== header.id && graph.incoming.get(id).some(from => allowed.has(from) && !component.has(from))) throw fallback;
                for (const target of graph.outgoing.get(id).values()) if (!component.has(target)) exits.add(target);
            }
            if (exits.size > 1) throw fallback;
            const exit = [...exits][0], body = outgoing.get('body');
            const inside = new Set(component), boundaries = new Map(stops);
            inside.delete(header.id);
            boundaries.set(header.id, '');
            if (exit) boundaries.set(exit, 'break');
            mark(header);
            if (['while','repeat','for'].includes(header.kind) && component.has(body) && outgoing.get('exit') === exit) {
                if (header.kind === 'repeat') write(level, `for _diagram_repeat${serial++} in range(int(${header.count})):`, header);
                else if (header.kind === 'for') write(level, `for ${counterName(graph, header.id)} in _diagram_range(${header.range.join(', ')}):`, header);
                else write(level, `while ${header.condition}:`, header);
                if (checkpoints) write(level + 1, '_diagram_checkpoint()', header);
                suite(body, inside, boundaries, level + 1, header);
            } else {
                write(level, 'while True:', header);
                const start = rows.length;
                if (checkpoints) write(level + 1, '_diagram_checkpoint()', header);
                const next = branch(header, inside, boundaries, level + 1);
                if (next) region(next, inside, boundaries, level + 1);
                if (!rows.slice(start).some(row => !row.code.trimStart().startsWith('#'))) write(level + 1, 'pass', header);
            }
            return exit;
        }
        function region(entry, allowed, stops, level) {
            if (++regions > 1300 || level > 100) throw fallback;
            const parts = flow.components(allowed, graph);
            for (let id = entry; id;) {
                if (stops.has(id)) {
                    if (stops.get(id)) write(level, stops.get(id), graph.nodes.get(id));
                    return;
                }
                if (!allowed.has(id)) throw fallback;
                const node = graph.nodes.get(id), component = parts.get(id);
                if (component.size > 1 || [...graph.outgoing.get(id).values()].includes(id)) id = loop(node, component, allowed, stops, level);
                else { mark(node); id = branch(node, allowed, stops, level); }
            }
        }
        try {
            suite(graph.start, graph.reachable, new Map(), 1, graph.nodes.get(graph.start));
            return emitted.size === graph.reachable.size ? rows : null;
        } catch (error) {
            if (error !== fallback) throw error;
            return null;
        }
    }

    function counterName(graph, id) {
        return '_' + graph.counterRegions.get(id).cpp;
    }

    function dispatch(graph, checkpoints) {
        const rows = [], steps = new Map([...graph.reachable].map((id, index) => [id,index]));
        const write = (level, code, node, sourceLine, verbatim) => rows.push({level, code, node, sourceLine, verbatim});
        const counters = [...graph.counterRegions.values()].filter(region => graph.reachable.has(region.id));
        for (const [id, index] of steps) {
            const node = graph.nodes.get(id);
            if (node.kind === 'repeat') write(1, `_diagram_repeat${index} = None`, node);
            if (node.kind === 'for') write(1, `${counterName(graph, id)}_range = None`, node);
        }
        write(1, '_diagram_step = ' + steps.get(graph.start));
        write(1, 'while True:');
        if (checkpoints) write(2, '_diagram_checkpoint()');
        for (const [id, index] of steps) {
            const node = graph.nodes.get(id), outgoing = graph.outgoing.get(id);
            const step = output => steps.get(outgoing.get(output));
            const row = (code, indent = 3) => write(indent, code, node);
            row(`${index ? 'elif' : 'if'} _diagram_step == ${index}:`, 2);
            writeNode(graph, write, 3, node);
            switch (node.kind) {
            case 'if': case 'while': {
                const [first, second] = flow.outputs(node);
                row(`_diagram_step = ${step(first)} if ${node.condition} else ${step(second)}`);
                break;
            }
            case 'repeat': {
                const count = `_diagram_repeat${index}`;
                row(`if ${count} is None:`);
                row(`${count} = int(${node.count})`, 4);
                row(`if ${count} > 0:`);
                row(`${count} -= 1`, 4);
                row('_diagram_step = ' + step('body'), 4);
                row('else:');
                row(`${count} = None`, 4);
                row('_diagram_step = ' + step('exit'), 4);
                break;
            }
            case 'for': {
                const name = counterName(graph, id), range = name + '_range';
                row(`if ${range} is None:`);
                row(`${range} = _diagram_range(${node.range.join(', ')})`, 4);
                row('try:');
                row(`${name} = next(${range})`, 4);
                row('_diagram_step = ' + step('body'), 4);
                row('except StopIteration:');
                row('_diagram_step = ' + step('exit'), 4);
                break;
            }
            case 'switch': {
                const choice = `_diagram_choice${index}`;
                row(`${choice} = ${node.choice}`);
                node.cases.forEach((value, i) => {
                    row(`${i ? 'elif' : 'if'} ${choice} == (${value}):`);
                    row('_diagram_step = ' + step('case:' + i), 4);
                });
                if (node.cases.length) row('else:');
                row('_diagram_step = ' + step('default'), node.cases.length ? 4 : 3);
                break;
            }
            case 'end': case 'return': continue;
            default: row('_diagram_step = ' + step('next'));
            }
            for (const counter of counters) {
                if ((counter.id === id || counter.body.has(id)) && [...outgoing.values()].includes(counter.exit)) {
                    row('if _diagram_step == ' + steps.get(counter.exit) + ':');
                    row(counterName(graph, counter.id) + '_range = None', 4);
                }
            }
        }
        write(2, 'else:');
        write(3, "raise RuntimeError('Неверный переход между блоками')");
        return rows;
    }

    return {generate, identifier};
});
