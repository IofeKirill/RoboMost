(function (root, factory) {
    const common = typeof module === 'object' && module.exports;
    const api = factory(
        common ? require('./ev3-catalog.js') : root.RoboMostCatalog,
        common ? require('./ev3-blocks.js') : root.RoboMostBlocks,
        common ? require('./ev3-diagram-expressions.js') : root.RoboMostDiagramExpressions
    );
    if (common) module.exports = api;
    root.RoboMostDiagramGenerator = api;
})(typeof globalThis === 'undefined' ? this : globalThis, function (catalog, blocks, text) {
    'use strict';

    const ordinary = new Set(['start', 'text', 'merge', 'endIf', 'joinTasks', 'command', 'call', 'comment', 'waitUntil', 'timerRead', 'timerReset']);
    const owns = (map, key) => Object.prototype.hasOwnProperty.call(map, key);
    const taskCommands = new Set(['startTask', 'stopTask', 'waitTask', 'taskRunning', 'StartTask', 'StopTask', 'WaitTask', 'TaskRunning']);
    const terminals = new Set(['end', 'return']);
    const scopeTypes = new Set(['Number', 'Boolean', 'String', 'Void', 'Array:Number', 'Array:Boolean', 'Array:String']);
    const knownTypes = {
        Number: 'double', Boolean: 'bool', String: 'std::string', Void: 'void', Any: 'RoboMost::Value',
        RGB: 'RGB', RawReflection: 'RawReflection', HSV: 'HSV', GyroReading: 'GyroReading', IRBeacon: 'IRBeacon',
        ScreenSize: 'ScreenSize', ColorSensorMode: 'ColorSensorMode', ScreenFont: 'ScreenFont',
        ScreenIcon: 'ScreenIcon', MotorPort: 'MotorPort', SensorPort: 'SensorPort', BrickButton: 'BrickButton',
        LEDColor: 'LEDColor', ColorID: 'ColorID', Task: 'Task', IntList: 'std::vector<int>'
    };
    const componentTypes = {
        RGB: {red: 'Number', green: 'Number', blue: 'Number', background: 'Number'},
        HSV: {hue: 'Number', saturation: 'Number', value: 'Number'},
        RawReflection: {light: 'Number', background: 'Number'}, GyroReading: {angle: 'Number', rate: 'Number'},
        IRBeacon: {heading: 'Number', distance: 'Number', detected: 'Boolean'},
        ScreenSize: {width: 'Number', height: 'Number'}
    };
    const typedValues = new Map();
    for (const [type, choices] of Object.entries(blocks.enums)) {
        if (type === 'Function') continue;
        for (const [, value] of choices) {
            if (type === 'MotorPort' && !/^[A-D]$/.test(value)) continue;
            if (type === 'SensorPort' && !/^(?:S|IN)[1-4]$/.test(value)) continue;
            const port = type === 'MotorPort' || type === 'SensorPort';
            typedValues.set(value, {code: port ? value : '::' + value, type: type === 'ColorID' ? 'Number' : type,
                ...(type === 'MotorPort' ? {port: value} : {})});
        }
    }
    const commandNames = new Set(catalog.commands.flatMap(command => [command.id, command.function]));
    const reserved = new Set(`alignas alignof and and_eq asm auto bitand bitor bool break case catch char char8_t char16_t char32_t class compl concept const consteval constexpr constinit const_cast continue co_await co_return co_yield decltype default delete do double dynamic_cast else enum explicit export extern false float for friend goto if import inline int long module mutable namespace new noexcept not not_eq nullptr operator or or_eq private protected public register reinterpret_cast requires return short signed sizeof static static_assert static_cast struct switch template this thread_local throw true try typedef typeid typename union unsigned using virtual void volatile wchar_t while xor xor_eq main ev3_user_main std RoboMost ev3studio`.split(' '));
    const cGlobals = new Set(`time clock difftime mktime localtime gmtime asctime ctime rand srand random srandom malloc calloc realloc free abort exit atexit getenv system bsearch qsort abs labs llabs div ldiv atof atoi atol strtod strtol strtoul printf fprintf sprintf scanf sscanf puts putchar getchar fopen freopen fclose fflush fread fwrite fseek rewind remove rename perror clearerr stdin stdout stderr errno sin cos tan asin acos atan atan2 sinh cosh tanh sqrt pow exp exp2 log log2 log10 fabs floor ceil trunc round remainder fmod copysign fmin fmax isfinite isinf isnan FILE size_t clock_t time_t`.split(' '));
    const isName = name => typeof name === 'string' && /^[\p{L}][\p{L}\p{N}_]*$/u.test(name) &&
        name.normalize('NFKC') === name && !name.startsWith('rm_') && !name.includes('__') &&
        !reserved.has(name) && !commandNames.has(name) && !typedValues.has(name) && !owns(knownTypes, name);
    const cppName = name => cGlobals.has(name) ? 'rm_name_' + name : name;
    const normalizedType = type => type === 'NumberList' ? 'Array:Number' : type;
    const arrayItem = type => type === 'IntList' ? 'Number' : type?.startsWith('Array:') ? type.substring(6) : null;
    const validArrayElement = type => ['Number', 'Boolean', 'String'].includes(type);
    const cppType = type => type?.startsWith('Array:') ? `std::vector<${cppType(arrayItem(type))}>` : owns(knownTypes, type) ? knownTypes[type] : null;
    const value = (code, type, properties = {}) => ({code, type, ...properties});
    const number = (item, node) => text.asNumber(item, node);
    const boolean = (item, node) => text.asBoolean(item, node);
    const string = (item, node) => text.asString(item, node);
    const line = item => item?.start?.line;
    const fail = (message, syntax) => { throw new text.TextSyntaxError(message, syntax); };
    const doubleReaders = new Set([
        'GetColorHue', 'GetColorSaturation', 'GetColorValue', 'GetGyroAngle', 'GetGyroRate', 'GetMotorEncoder',
        'GetMotorPower', 'GetMotorSpeed', 'GetUltrasonicDistance', 'GetUltrasonicDistanceInches',
        'GetUltrasonicSingleDistance', 'GetUltrasonicSingleDistanceInches'
    ]);
    const colorByteReaders = new Set(['GetColor', 'GetColorReflected', 'GetColorAmbient']);

    function commandResult(command, args) {
        const name = command.function;
        const numericType = doubleReaders.has(name) ? {nativeDouble: true}
            : colorByteReaders.has(name) ? {intRange: [-128, 127]} : {};
        return value(`${name}(${args.join(', ')})`, normalizedType(command.returnType), numericType);
    }

    function outputs(node) {
        if (node.kind === 'if') return ['yes', 'no'];
        if (['while', 'repeat', 'for'].includes(node.kind)) return ['body', 'exit'];
        if (node.kind === 'parallel') {
            const count = Number(node.fields?.branches ?? 2);
            if (!Number.isInteger(count) || count < 2 || count > 16) return [];
            return Array.from({length: count}, (_, index) => 'task:' + index);
        }
        if (node.kind === 'switch') return [
            ...(Array.isArray(node.fields?.cases) ? node.fields.cases : []).map((_, index) => 'case:' + index),
            'default'
        ];
        return ordinary.has(node.kind) ? ['next'] : [];
    }

    function graph(definition, kind, problems) {
        const id = definition?.id || (kind === 'main' ? 'main' : '');
        const result = {id, kind, definition, nodes: new Map(), outgoing: new Map(), incoming: new Map(), reachable: new Set()};
        const error = (message, nodeId, edgeId) => problems.push({message, diagramId: id, nodeId, edgeId});
        if (!id || !Array.isArray(definition?.nodes) || !Array.isArray(definition?.edges)) {
            error('Некорректное описание схемы.');
            return result;
        }
        if (definition.nodes.length > 2500 || definition.edges.length > 8000) {
            error('Слишком много блоков или стрелок в одной схеме.');
            return result;
        }
        const starts = [], edgesBySource = new Map(), missingSources = [];
        for (const initial of definition.nodes) {
            if (typeof initial?.id !== 'string' || !initial.id || result.nodes.has(initial.id)) {
                error('Недопустимый или повторяющийся идентификатор блока.', initial?.id);
                continue;
            }
            const node = {...initial, fields: initial.fields || {}};
            result.nodes.set(node.id, node);
            result.outgoing.set(node.id, new Map());
            result.incoming.set(node.id, []);
            edgesBySource.set(node.id, []);
            if (node.kind === 'start') starts.push(node.id);
        }
        if (starts.length !== 1) error('У каждой схемы должно быть одно «Начало».', starts[1] || starts[0]);
        if (!starts.length) return result;
        for (const edge of definition.edges) (edgesBySource.get(edge?.from) || missingSources).push(edge);
        result.start = starts[0];
        const pending = [result.start], edgeIds = new Set();
        for (let index = 0; index < pending.length; ++index) {
            const next = pending[index];
            if (result.reachable.has(next)) continue;
            result.reachable.add(next);
            const node = result.nodes.get(next), available = outputs(node), destinations = result.outgoing.get(next);
            if (node.kind === 'parallel' && !available.length) error('Укажи от 2 до 16 параллельных веток.', next);
            else if (!terminals.has(node.kind) && !available.length) error('Неизвестный вид блока.', next);
            for (const edge of edgesBySource.get(next)) {
                if (typeof edge.id !== 'string' || !edge.id || edgeIds.has(edge.id)) {
                    error('Недопустимый или повторяющийся идентификатор стрелки.', next, edge.id);
                    continue;
                }
                edgeIds.add(edge.id);
                const to = result.nodes.get(edge.to);
                if (!to) {
                    error('Стрелка должна соединять два блока одной схемы.', next, edge.id);
                    continue;
                }
                if (to.kind === 'start') error('Стрелка не может входить в «Начало».', to.id, edge.id);
                const output = edge.output || (available.length === 1 ? available[0] : '');
                if (!available.includes(output)) {
                    error(available.length ? 'Для стрелки нужно выбрать выход блока.' : 'Из этого блока не должно выходить стрелок.', next, edge.id);
                    continue;
                }
                if (destinations.has(output)) {
                    error('Из этого выхода можно провести только одну стрелку.', next, edge.id);
                    continue;
                }
                destinations.set(output, to.id);
                result.incoming.get(to.id).push(next);
            }
            for (const output of available) {
                const destination = destinations.get(output);
                if (destination) pending.push(destination);
                else error(`Не соединён выход «${outputTitle(output)}».`, next);
            }
        }
        for (const [id, edges] of edgesBySource) {
            if (result.reachable.has(id) || !terminals.has(result.nodes.get(id).kind)) continue;
            for (const edge of edges) error('Из этого блока не должно выходить стрелок.', id, edge.id);
        }
        for (const edge of missingSources) {
            if (result.reachable.has(edge?.to)) error('Стрелка должна соединять два блока одной схемы.', edge.to, edge.id);
        }
        return result;
    }

    function outputTitle(output) {
        return ({next: 'Дальше', yes: 'Истина', no: 'Ложь', body: 'Цикл', exit: 'Выход из цикла', default: 'Иначе'})[output] ||
            ((output.startsWith('task:') ? 'Ветка ' : 'Вариант ') + (Number(output.slice(5)) + 1));
    }

    function orderDiagnostics(reports, graphs) {
        const positions = new Map(graphs.map((graph, index) => {
            const ordered = new Set([...graph.reachable, ...graph.nodes.keys()]);
            return [graph.id, {index, nodes: new Map([...ordered].map((node, order) => [node, order]))}];
        }));
        function position(report) {
            const graph = positions.get(report.diagramId);
            return {
                diagram: graph?.index ?? -1,
                node: report.nodeId ? (graph?.nodes.get(report.nodeId) ?? Infinity) : -1
            };
        }
        return reports.sort((left, right) => {
            const a = position(left), b = position(right);
            if (a.diagram !== b.diagram) return a.diagram - b.diagram;
            if (a.node !== b.node) return a.node - b.node;
            return 0;
        });
    }

    function visitUntil(graph, entry, stops) {
        const visited = new Set(), pending = [entry];
        for (let index = 0; index < pending.length; ++index) {
            const id = pending[index];
            if (!id || stops.has(id) || visited.has(id)) continue;
            visited.add(id);
            pending.push(...graph.outgoing.get(id).values());
        }
        return visited;
    }

    function setWithin(inner, outer) {
        return [...inner].every(item => outer.has(item));
    }

    function analyzeRegions(graph, errors, identifier = isName) {
        const error = (nodeId, message) => errors.push({message, diagramId: graph.id, nodeId});
        graph.parallelGroups = new Map();
        graph.counterRegions = new Map();
        const joins = [...graph.reachable].filter(id => graph.nodes.get(id).kind === 'joinTasks');
        const joinOwners = new Map();
        for (const id of graph.reachable) {
            const node = graph.nodes.get(id);
            if (node.kind === 'parallel') {
                const starts = [...graph.outgoing.get(id).values()];
                const candidates = joins.map(join => parallelBranches(graph, id, starts, join)).filter(Boolean);
                if (candidates.length !== 1) {
                    error(id, 'Все параллельные ветки должны сходиться в одном блоке «Слияние задач». До него ветки выполняются отдельно.');
                    continue;
                }
                const group = candidates[0];
                group.id = id;
                graph.parallelGroups.set(id, group);
                if (joinOwners.has(group.join)) error(group.join, 'У «Слияния задач» должен быть один блок запуска веток.');
                joinOwners.set(group.join, id);
            } else if (node.kind === 'for') {
                const counter = String(node.fields.counter ?? '').trim();
                if (!identifier(counter)) {
                    error(id, 'Укажи допустимое имя счётчика цикла.');
                    continue;
                }
                const exit = graph.outgoing.get(id).get('exit'), entry = graph.outgoing.get(id).get('body');
                const body = visitUntil(graph, entry, new Set([exit, id]));
                if ([...body].some(inner => graph.incoming.get(inner).some(from =>
                    graph.reachable.has(from) && from !== id && !body.has(from)))) {
                    error(id, 'В тело цикла со счётчиком можно войти только через его блок «Цикл».');
                }
                graph.counterRegions.set(id, {id, entry, exit, body, name: counter, cpp: 'rm_counter' + graph.counterRegions.size});
            }
        }
        for (const join of joins) if (!joinOwners.has(join)) error(join, 'Укажи блок параллельных задач для этого слияния.');
        const groups = [...graph.parallelGroups.values()];
        for (let i = 0; i < groups.length; ++i) {
            for (let j = i + 1; j < groups.length; ++j) {
                const first = groups[i], second = groups[j];
                const full = group => new Set([group.id, group.join, ...group.members]);
                const a = full(first), b = full(second);
                if (![...a].some(id => b.has(id))) continue;
                const nested = first.branches.some(branch => setWithin(b, branch.nodes)) || second.branches.some(branch => setWithin(a, branch.nodes));
                if (!nested) error(first.id, 'Вложенная группа параллельных задач должна целиком находиться в одной ветке.');
            }
        }
        const regions = [...graph.counterRegions.values()];
        for (let i = 0; i < regions.length; ++i) {
            for (let j = i + 1; j < regions.length; ++j) {
                const first = regions[i], second = regions[j];
                if ([...first.body].some(id => second.body.has(id)) &&
                    !(first.body.has(second.id) && setWithin(second.body, first.body)) &&
                    !(second.body.has(first.id) && setWithin(first.body, second.body))) {
                    error(first.id, 'Вложенный цикл со счётчиком должен заканчиваться внутри внешнего цикла.');
                }
            }
        }
        graph.countersAt = new Map();
        for (const region of regions.sort((a, b) => a.body.size - b.body.size)) {
            for (const id of region.body) {
                if (!graph.countersAt.has(id)) graph.countersAt.set(id, new Map());
                const names = graph.countersAt.get(id);
                if (!names.has(region.name)) names.set(region.name, region);
            }
        }
    }

    function parallelBranches(graph, fork, starts, join) {
        const members = new Set(), branches = [];
        for (const entry of starts) {
            const nodes = visitUntil(graph, entry, new Set([join]));
            if ([...nodes].some(id => id === fork || members.has(id) || terminals.has(graph.nodes.get(id).kind))) return null;
            if ([...nodes].some(id => graph.incoming.get(id).some(from =>
                graph.reachable.has(from) && !nodes.has(from) && (from !== fork || id !== entry)))) return null;
            // Every reachable branch node must still have a route to this join.
            const canFinish = new Set(), previous = [join];
            for (let index = 0; index < previous.length; ++index) {
                for (const id of graph.incoming.get(previous[index])) {
                    if (!nodes.has(id) || canFinish.has(id)) continue;
                    canFinish.add(id);
                    previous.push(id);
                }
            }
            if (canFinish.size !== nodes.size) return null;
            for (const id of nodes) members.add(id);
            branches.push({entry, nodes});
        }
        if (graph.incoming.get(join).some(from => graph.reachable.has(from) && from !== fork && !members.has(from))) return null;
        return {join, members, branches};
    }

    function aliasMap(input) {
        if (Array.isArray(input)) return Object.fromEntries(input.map(alias => [alias.name || alias.alias, alias.port]));
        return input && typeof input === 'object' ? {...input} : {};
    }

    function portConstants(project, options) {
        const result = new Map();
        for (const [group, type, portPattern, aliases] of [
            ['motorNames', 'MotorPort', /^[A-D]$/, options.motorAliases],
            ['sensorNames', 'SensorPort', /^(?:S|IN)[1-4]$/, options.sensorAliases]
        ]) {
            const mapped = Object.fromEntries(Object.entries(project.portNames?.[group] || {})
                .filter(([, name]) => name).map(([port, name]) => [name, type === 'SensorPort' && /^[1-4]$/.test(port) ? 'S' + port : port]));
            for (const [name, port] of Object.entries({...mapped, ...aliasMap(aliases)})) {
                if (!isName(name) || !portPattern.test(port) || result.has(name)) fail('Некорректное или повторяющееся имя порта: ' + name);
                result.set(name, {code: cppName(name), type, port});
            }
        }
        return result;
    }

    function commandDefault(arg, timeUnit) {
        if (arg.unit === 'seconds' && timeUnit !== 'seconds') return {type: 'literal', value: Number(arg.default) * 1000};
        if (arg.type === 'String' || arg.type === 'Identifier' || typeof arg.default !== 'string') return {type: 'literal', value: arg.default};
        return {type: 'name', name: arg.default};
    }

    function parseArguments(args, commandId, node) {
        if (args === undefined) return [];
        if (!Array.isArray(args)) fail('Аргументы команды должны быть списком.', node);
        return args.flatMap((arg, index) => {
            const motorPorts = index === 0 && catalog.byId[commandId]?.args[0]?.motorPorts;
            if (motorPorts && arg != null && !String(arg).trim()) fail('Укажи хотя бы один моторный порт.', node);
            if (arg == null || String(arg).trim() === '') return [null];
            const input = String(arg).trim();
            if (motorPorts && /[,+]/.test(input)) {
                const ports = catalog.parseMotorPorts(input);
                if (!ports) fail('Укажи от одного до четырёх разных портов через запятую, например B, C.', node);
                return ports.map(name => ({type: 'name', name, fromPortList: true}));
            }
            if (index === 0 && taskCommands.has(commandId) && !/^['"]/.test(input)) {
                return [{type: 'literal', value: input}];
            }
            return [text.parseExpression(input)];
        });
    }

    function parseNode(node) {
        const f = node.fields;
        switch (node.kind) {
        case 'text': return f.mode === 'native' ? {nativeSource: String(f.text ?? '')} : {statements: text.parseText(f.text || '')};
        case 'if': case 'while': case 'waitUntil': return {condition: text.parseExpression(f.condition || '')};
        case 'repeat': return {count: text.parseExpression(f.count || '')};
        case 'for': return {range: ['start', 'end', 'step'].map((key, index) => text.parseExpression(String(f[key] ?? ['0', '10', '1'][index])))};
        case 'switch': return {expression: text.parseExpression(f.value || ''), cases: (f.cases || []).map(item => text.parseExpression(item))};
        case 'return': return {expression: String(f.value ?? '').trim() ? text.parseExpression(String(f.value)) : null};
        case 'command': case 'call': return {args: parseArguments(f.args, f.commandId, node), result: String(f.result ?? '').trim()};
        case 'timerRead': return {result: String(f.result ?? '').trim()};
        default: return {};
        }
    }

    function setType(symbol, type, syntax) {
        if (type === 'Void' || !cppType(type)) fail('Здесь требуется значение.', syntax);
        if (symbol.type && symbol.type !== type) fail(`Тип значения «${symbol.name}» уже задан.`, syntax);
        symbol.type = type;
    }

    function requireType(item, wanted, syntax) {
        if (item.type === wanted) return item.code;
        if (wanted === 'Number') return number(item, syntax);
        if (wanted === 'Boolean') return boolean(item, syntax);
        if (wanted === 'String') return string(item, syntax);
        fail('Значение не подходит по типу.', syntax);
    }

    function literalNumber(syntax) {
        if (syntax?.type === 'literal' && typeof syntax.value === 'number') return syntax.value;
        if (syntax?.type === 'unary' && ['+', '-'].includes(syntax.operator)) {
            const operand = literalNumber(syntax.operand);
            if (operand !== undefined) return syntax.operator === '-' ? -operand : operand;
        }
    }

    function leadingLiteralAssignments(graph) {
        const assignments = new Set(), usedNames = new Set();
        let id = graph.outgoing.get(graph.start)?.get('next');
        // Only move assignments executed once, before any call or other nonliteral computation.
        while (id && graph.incoming.get(id).length === 1) {
            const node = graph.nodes.get(id);
            if (node.kind !== 'text' || !node.parsed?.statements) break;
            for (const statement of node.parsed.statements) {
                if (statement.type !== 'assignment' || statement.operator !== '=' || statement.target.type !== 'name' ||
                    usedNames.has(statement.target.name) ||
                    (literalNumber(statement.value) === undefined && typeof statement.value.value !== 'boolean')) return assignments;
                assignments.add(statement);
                usedNames.add(statement.target.name);
            }
            id = graph.outgoing.get(id).get('next');
        }
        return assignments;
    }

    function unsignedCount(item, syntax) {
        const code = number(item, syntax);
        if (literalNumber(syntax) < 0) {
            fail('Число повторений должно быть неотрицательным.', syntax);
        }
        return `std::max(0, RoboMost::Integer(${code}))`;
    }

    function generate(project, options = {}) {
        if (project?.platform === 'vex') {
            const api = typeof module === 'object' && module.exports ? require('./vex-diagram.js') : globalThis.RoboMostVexDiagram;
            return api.generate(project, options, {graph,outputs});
        }
        if (project?.platform === 'zmrobo' || project?.controller === 'SPIKE') return zmGenerator().generate(project, options);
        const errors = [], warnings = [], sourceMap = [], commands = new Set();
        let allGraphs = [];
        let activeGraph = null, activeNode = null;
        const report = (target, error) => target.push({message: error.message || String(error), diagramId: activeGraph?.id,
            nodeId: activeNode?.id, line: error.line, column: error.column});
        const result = (code = '') => {
            orderDiagnostics(errors, allGraphs);
            orderDiagnostics(warnings, allGraphs);
            const diagnostics = [
                ...errors.map(error => ({...error, severity: 'error', blockId: error.nodeId})),
                ...warnings.map(warning => ({...warning, severity: 'warning', blockId: warning.nodeId}))
            ];
            return {code, source: code, errors, warnings, diagnostics, firstDiagnostic: diagnostics[0] || null,
                sourceMap: code ? sourceMap : [], commands: [...commands]};
        };
        try {
            if (!project || project.format !== 'robomost-diagram' || project.version !== 1 || project.controller !== 'EV3') {
                fail('Неверный формат блок-схемы EV3.');
            }
            if (JSON.stringify(project).length > 2000000) fail('Размер блок-схемы больше 2 МБ.');
            const main = graph(project.main, 'main', errors);
            const functions = (project.functions || []).map(item => graph(item, 'function', errors));
            const tasks = (project.tasks || []).map(item => graph(item, 'task', errors));
            allGraphs = [main, ...functions, ...tasks];
            if (new Set(allGraphs.map(item => item.id)).size !== allGraphs.length) fail('Есть схемы с одинаковыми идентификаторами.');
            for (const routine of allGraphs) {
                analyzeRegions(routine, errors);
                for (const node of routine.nodes.values()) {
                    if (!routine.reachable.has(node.id) && node.kind !== 'end')
                        warnings.push({message:'Нет пути от начала схемы к этому блоку.', diagramId:routine.id, nodeId:node.id});
                }
            }
            const hasFork = allGraphs.some(routine => routine.parallelGroups.size);
            const useSynchronizedGlobals = hasFork || tasks.length > 0;
            const ports = portConstants(project, options);
            const callable = new Map(), callableIds = new Map(), taskIds = new Map(), shared = new Map();
            const globals = new Map(), uses = {arrays: false, timer: false};
            const register = (name, map, info) => {
                if (!isName(name) || map.has(name)) fail('Недопустимое или повторяющееся имя: ' + name);
                map.set(name, info);
            };
            for (const routine of [...functions, ...tasks]) {
                activeGraph = routine;
                const f = routine.definition || {};
                routine.params = [];
                routine.returnType = 'Void';
                try {
                    routine.name = f.name;
                    routine.cpp = cppName(f.name);
                    const returnType = routine.kind === 'task' ? 'Void' : (f.returnType || 'Void');
                    if (!scopeTypes.has(returnType)) fail('Недопустимый тип возвращаемого значения.');
                    routine.returnType = returnType;
                    if (routine.kind !== 'task' && f.parameters !== undefined) {
                        if (!Array.isArray(f.parameters)) fail('Некорректный список параметров подпрограммы.');
                        routine.params = f.parameters;
                    }
                    if (ports.has(f.name)) fail('Имя подпрограммы уже используется портом: ' + f.name);
                    register(f.name, callable, routine);
                    (routine.kind === 'task' ? taskIds : callableIds).set(routine.id, routine);
                } catch (error) { report(errors, error); }
            }
            for (const routine of allGraphs) {
                activeGraph = routine;
                routine.scope = routine.kind === 'main' ? globals : new Map();
                for (const param of routine.params || []) {
                    try {
                        if (!scopeTypes.has(param?.type) || param.type === 'Void') fail('Недопустимый тип параметра «' + (param?.name || '') + '».');
                        register(param.name, routine.scope, {name: param.name, cpp: cppName(param.name), type: param.type, parameter: true});
                    } catch (error) { report(errors, error); }
                }
                routine.ordered = [...routine.reachable].map(id => routine.nodes.get(id));
                for (const node of routine.ordered) {
                    activeNode = node;
                    try { node.parsed = parseNode(node); } catch (error) { report(errors, error); }
                }
                activeNode = null;
            }
            // Keep the initialized storage global when subprograms refer to it.
            const leadingAssignments = useSynchronizedGlobals ? new Set() : leadingLiteralAssignments(main);
            const lookup = (routine, name) => routine.scope.get(name) || globals.get(name);
            const declare = (routine, name, owner, syntax, array = false) => {
                if (routine.countersAt.get(owner.id)?.has(name)) fail('Счётчик цикла можно только читать.', syntax);
                if (!isName(name) || ports.has(name) || callable.has(name)) fail('Недопустимое имя переменной: ' + name, syntax);
                let found = lookup(routine, name);
                if (!found) {
                    found = {name, cpp: cppName(name), type: null, global: routine === main, declarations: []};
                    routine.scope.set(name, found);
                }
                if (!found.parameter) found.declarations.push(array ? syntax : null);
                return found;
            };
            function namedShared(ast, node) {
                const name = ast?.type === 'literal' ? ast.value : ast?.name;
                if (!isName(name) || ports.has(name) || callable.has(name)) fail('У общего значения должно быть допустимое имя.', ast || node);
                if (!shared.has(name)) shared.set(name, 'rm_shared_' + name);
                return shared.get(name);
            }
            for (const routine of allGraphs) {
                activeGraph = routine;
                for (const node of routine.ordered) {
                    if (!node.parsed) continue;
                    activeNode = node;
                    const parsed = node.parsed;
                    try {
                        for (const statement of parsed.statements || []) {
                            if (statement.type === 'arrayDeclaration') declare(routine, statement.name, node, statement, true);
                            if (statement.type === 'assignment' && statement.target.type === 'name') declare(routine, statement.target.name, node, statement);
                            if (statement.expression?.name === 'SharedValue') namedShared(statement.expression.args[0], statement);
                        }
                        if (parsed.result) declare(routine, parsed.result, node, node);
                        if (node.fields.commandId === 'SharedValue') namedShared(parsed.args?.[0] || commandDefault(catalog.byId.SharedValue.args[0]), node);
                    } catch (error) {
                        report(errors, error);
                        node.parsed = null;
                    }
                }
                activeNode = null;
            }
            for (const routine of allGraphs) {
                for (const symbol of routine.scope.values()) {
                    if (symbol.global && useSynchronizedGlobals) symbol.access = '.';
                    else if (routine !== main && routine.parallelGroups.size) symbol.access = '->';
                }
            }

            const enumRanges = {ColorSensorMode: [0, 4], ScreenFont: [0, 3], ScreenIcon: [0, 11], LEDColor: [0, 9], BrickButton: [1, 63]};
            const listOfSensors = options.robot?.sensors || project.sensors || [];
            const sensorByPort = new Map((Array.isArray(listOfSensors) ? listOfSensors : []).map(device => [Number(String(device.port).replace(/^S/i, '')), device]));
            const sensorCalls = {
                color: {reflected: 'GetColorReflected', ambient: 'GetColorAmbient', color: 'GetColor',
                    reflectedRaw: 'GetColorReflectionRaw', rgbRaw: 'GetColorRGBRaw'},
                ultrasonic: {distanceCm: 'GetUltrasonicDistance', distanceInches: 'GetUltrasonicDistanceInches',
                    singleCm: 'GetUltrasonicSingleDistance', singleInches: 'GetUltrasonicSingleDistanceInches', listen: 'GetUltrasonicListen'},
                gyro: {angle: 'GetGyroAngle', rate: 'GetGyroRate', angleAndRate: 'GetGyroAngleAndRate'},
                touch: {touch: 'GetTouch', bump: 'GetTouchBumps'},
                ir: {proximity: 'GetIRProximity', seeker: 'GetIRBeacon', remote: 'GetIRRemote', remoteAdvanced: 'GetIRRemoteAdvanced'}
            };
            const defaults = {color: 'reflected', ultrasonic: 'distanceCm', touch: 'touch', gyro: 'angle', ir: 'proximity'};
            const listModes = new Set(['rgb', 'all', 'positions', 'ac', 'dc']);
            const configuredModes = project.initialSensorModes;
            if (configuredModes !== undefined &&
                (!configuredModes || typeof configuredModes !== 'object' || Array.isArray(configuredModes))) {
                fail('Некорректные начальные режимы датчиков EV3.');
            }
            const initialModes = Object.entries(configuredModes || {});
            for (const [port, mode] of initialModes) {
                if (!/^[1-4]$/.test(port) || typeof mode !== 'string' || !/^[a-zA-Z0-9_]{1,64}$/.test(mode)) {
                    fail('Некорректные начальные режимы датчиков EV3.');
                }
                const device = sensorByPort.get(Number(port));
                if (Array.isArray(options.robot?.sensors) && (!device || device.type === 'none')) {
                    fail(`Укажи датчик на порту S${port} для начального режима.`);
                }
                const available = sensorCalls[device?.type];
                if (available && !owns(available, mode)) fail(`Начальный режим не подходит датчику на S${port}.`);
            }
            if (initialModes.length) commands.add('SetSensorMode');
            const toInteger = (item, syntax) => `RoboMost::Integer(${number(item, syntax)})`;
            function resolveSensor(short, syntax) {
                const device = sensorByPort.get(short), port = 'S' + short;
                if (!device || device.type === 'none') fail(`Укажи датчик на порту ${port}.`, syntax);
                const mode = configuredModes?.[short] || device.mode || defaults[device.type];
                const command = catalog.byId[(sensorCalls[device.type] || {})[mode]];
                if (command) {
                    commands.add(command.id);
                    const channel = mode === 'remoteAdvanced' ? 1 : Math.min(4, Math.max(1, Math.trunc(Number(device.settings?.channel ?? device.channel)) || 1));
                    const args = device.type === 'ir' && command.args.length === 2 ? [port, channel] : [port];
                    return commandResult(command, args);
                }
                commands.add(listModes.has(mode) ? 'GetSensorValues' : 'GetSensorValue');
                return listModes.has(mode) ? value(`GetSensorValues(${port})`, 'Array:Number') : value(`GetSensorValue(${port})`, 'Number', {nativeDouble: true});
            }
            function convertToArgument(item, arg, syntax, timeUnit) {
                const type = arg.type;
                if (arg.unit === 'seconds') {
                    if (timeUnit === 'seconds') return `RoboMost::Milliseconds(${number(item, syntax)})`;
                    const milliseconds = literalNumber(syntax);
                    if (Number.isInteger(milliseconds) && milliseconds >= 0 && milliseconds <= 2147483647) return String(milliseconds);
                    return `RoboMost::Milliseconds((${number(item, syntax)}) / 1000.0)`;
                }
                if (type === 'Number') {
                    return /^(?:x|y|x1|y1|x2|y2|line|width|height|radius|pixels|size|channel|index|volume|frequency|mask|minutes)$/.test(arg.name)
                        ? toInteger(item, syntax) : number(item, syntax);
                }
                if (type === 'Any') return item.intRange && item.priority ? number(item, syntax) : item.code;
                if (type === 'Boolean') return boolean(item, syntax);
                if (type === 'String') {
                    if (item.type === 'Void') fail('Здесь требуется значение.', syntax);
                    return item.type === 'String' ? string(item, syntax) : `RoboMost::Text(${item.code})`;
                }
                if (item.type === type) return item.code;
                if (type === 'MotorPort' || type === 'SensorPort') return `RoboMost::${type}Value(${number(item, syntax)})`;
                if (enumRanges[type]) return `RoboMost::EnumValue<${type}>(${number(item, syntax)}, ${enumRanges[type].join(', ')})`;
                fail(`Некорректный аргумент «${arg.label}».`, syntax);
            }
            function lowerDefault(arg, timeUnit, context) {
                if (Array.isArray(arg.default) && arg.type === 'RGB') return value(`RGB{${arg.default.join(', ')}}`, 'RGB');
                return text.lowerExpression(commandDefault(arg, timeUnit), context);
            }
            function taskReference(item, syntax) {
                if (item?.type === 'Function') return item.code;
                const name = syntax?.name ?? syntax?.value;
                const routine = taskIds.get(String(name)) || callable.get(String(name));
                if (routine?.kind === 'task') return '::' + routine.cpp;
                fail('Выбери существующую параллельную задачу.', syntax);
            }
            function callCommand(command, givenArgs, astArgs, syntax, context, timeUnit) {
                const port = command.args[0];
                let portCount = 1;
                if (port?.motorPorts && givenArgs[0]?.type === 'MotorPort')
                    while (givenArgs[portCount]?.type === 'MotorPort') ++portCount;
                if (port?.motorPorts && astArgs.some((arg, index) => arg?.fromPortList && index >= portCount))
                    fail('В списке допустимы только моторные порты A–D и их имена.', syntax);
                if (portCount > 4) fail('Можно указать до четырёх моторных портов.', syntax);
                const parameters = portCount > 1 ? [...Array(portCount - 1).fill(port), ...command.args] : command.args;
                if (givenArgs.length > parameters.length) fail(`Слишком много аргументов команды «${command.title}».`, syntax);
                if (portCount > 1 && new Set(givenArgs.slice(0, portCount).map(arg => arg.port || arg.code)).size !== portCount)
                    fail('Укажи разные моторные порты.', syntax);
                commands.add(command.id);
                if (taskCommands.has(command.id)) {
                    if (givenArgs[0]?.type === 'Task' && /^[A-Z]/.test(command.id) && command.id !== 'StartTask') {
                        return value(`${command.function}(${givenArgs[0].code})`, command.returnType);
                    }
                    const name = astArgs[0] || commandDefault(command.args[0], timeUnit);
                    const target = taskReference(givenArgs[0], name);
                    const functionName = command.id[0].toLowerCase() + command.id.slice(1);
                    return value(`${functionName}(${target})`, command.returnType);
                }
                if (command.id === 'task') fail('Создай параллельную задачу отдельной схемой.', syntax);
                if (command.id === 'SharedValue') {
                    const name = astArgs[0] || commandDefault(command.args[0], timeUnit);
                    const item = givenArgs[1] || lowerDefault(command.args[1], timeUnit, context);
                    return value(`${namedShared(name, syntax)}.Set(${number(item, astArgs[1] || syntax)})`, 'Void');
                }
                if (command.id === 'std::mt19937') {
                    const seed = givenArgs[0] || lowerDefault(command.args[0], timeUnit, context);
                    return value(`RoboMost::RandomSeed(${number(seed, astArgs[0] || syntax)})`, 'Void');
                }
                const args = parameters.map((arg, index) => {
                    const item = givenArgs[index] || lowerDefault(arg, timeUnit, context);
                    return convertToArgument(item, arg, astArgs[index] || syntax, timeUnit);
                });
                return commandResult(command, args);
            }
            function callFunction(routine, args, astArgs, syntax) {
                if (!routine || routine.kind !== 'function') fail('Выбери существующую подпрограмму.', syntax);
                if (args.length !== routine.params.length || args.some(item => !item)) {
                    fail(`У подпрограммы «${routine.name}» должно быть аргументов: ${routine.params.length}.`, syntax);
                }
                const actual = args.map((item, index) => requireType(item, routine.params[index].type, astArgs[index] || syntax));
                return value(`::${routine.cpp}(${actual.join(', ')})`, routine.returnType, {nativeDouble: routine.returnType === 'Number'});
            }
            function valueForSymbol(symbol) {
                return value(symbol.cpp + (symbol.access ? symbol.access + 'get()' : ''), symbol.type,
                    {symbol, nativeDouble: symbol.type === 'Number'});
            }
            function astIndex(target, index, syntax) {
                if (!arrayItem(target.type)) fail('Индекс допустим только для массива.', syntax);
                uses.arrays = true;
                const ast = syntax.index || syntax.target?.index;
                const size = target.symbol?.declarations.length === 1 ? target.symbol.declarations[0]?.size : null;
                const indexValue = literalNumber(ast), sizeValue = literalNumber(size);
                if (indexValue !== undefined && (!Number.isInteger(indexValue) || indexValue < 0)) {
                    fail('Индекс должен быть целым неотрицательным числом.', ast);
                }
                if (indexValue !== undefined && sizeValue !== undefined && indexValue >= sizeValue) {
                    fail('Индекс выходит за границы массива.', ast);
                }
                return `rm_arrayIndex(${number(index, ast || syntax)})`;
            }
            function indexExpr(target, index, syntax) {
                const checked = astIndex(target, index, syntax), type = arrayItem(target.type);
                let code = target.symbol?.access
                    ? `${target.symbol.cpp}${target.symbol.access}getAt(${checked})` : `(${target.code}).at(${checked})`;
                if (type === 'Boolean') code = 'static_cast<bool>(' + code + ')';
                return value(code, type, {nativeDouble: target.type === 'Array:Number'});
            }
            function arrayElement(items, syntax) {
                const type = items?.[0]?.type || 'Number';
                if (!validArrayElement(type) || items?.some(item => item.type !== type)) fail('У всех элементов массива должен быть один тип.', syntax);
                return type;
            }
            const assignSymbol = (symbol, item, syntax) => {
                setType(symbol, item.type, syntax);
                const code = requireType(item, symbol.type, syntax);
                if (leadingAssignments.has(syntax)) {
                    const numeric = literalNumber(syntax.value);
                    const integerLiteral = Number.isInteger(numeric) && numeric >= -2147483648 && numeric <= 2147483647 && !Object.is(numeric, -0);
                    symbol.initializer = {code: integerLiteral ? String(numeric) : code, node: activeNode, sourceLine: line(syntax)};
                    return '';
                }
                return symbol.access ? `${symbol.cpp}${symbol.access}set(${code});` : `${symbol.cpp} = ${code};`;
            };
            function contextFor(routine, node) {
                const context = {
                    resolveName(name, syntax) {
                        const counter = routine.countersAt.get(node.id)?.get(name);
                        if (counter) return value(counter.cpp, 'Number', {nativeDouble: true});
                        const symbol = lookup(routine, name);
                        if (symbol) {
                            if (!symbol.type) fail(`Сначала задай значение «${symbol.name}».`, syntax);
                            return valueForSymbol(symbol);
                        }
                        if (shared.has(name)) return value(shared.get(name) + '.Get()', 'Number', {nativeDouble: true});
                        if (ports.has(name)) return ports.get(name);
                        if (typedValues.has(name)) return typedValues.get(name);
                        if (callable.get(name)?.kind === 'task') return value('::' + callable.get(name).cpp, 'Function');
                        const encoder = /^encoder([A-D])$/.exec(name), sensor = /^sensor([1-4])$/.exec(name);
                        if (encoder) {
                            commands.add('GetMotorEncoder');
                            return value(`GetMotorEncoder(${encoder[1]})`, 'Number', {nativeDouble: true});
                        }
                        if (sensor) return resolveSensor(Number(sensor[1]), syntax);
                        if (name === 'pi') return value('3.14159265358979323846', 'Number', {nativeDouble: true});
                        if ([...routine.counterRegions.values()].some(item => item.name === name)) {
                            fail(`Счётчик «${name}» доступен только в теле цикла.`, syntax);
                        }
                    },
                    resolveCall(name, args, syntax) {
                        const func = callable.get(name);
                        if (func) return callFunction(func, args, syntax.args, syntax);
                        if (name === 'time') {
                            uses.timer = true;
                            if (args.length === 0) return value('rm_timerRead()', 'Number', {nativeDouble: true});
                            if (args.length === 1 && literalNumber(syntax.args[0]) === 0) return value('rm_timerReset()', 'Void');
                            fail('Используй time() для чтения или time(0) для сброса таймера.', syntax);
                        }
                        if (name === 'RGB') {
                            if (args.length !== 3 && args.length !== 4) fail('Укажи три или четыре канала RGB.', syntax);
                            return value(`RGB{${args.map((item, index) => toInteger(item, syntax.args[index])).join(', ')}}`, 'RGB');
                        }
                        if (name === 'len') {
                            if (args.length !== 1 || (!arrayItem(args[0].type) && args[0].type !== 'String')) fail('len принимает массив или строку.', syntax);
                            const item = args[0].type === 'String' ? string(args[0], syntax.args[0]) : args[0].code;
                            return value(`static_cast<double>((${item}).size())`, 'Number', {nativeDouble: true});
                        }
                        if (name === 'random') {
                            if (args.length !== 2) fail('Укажи нижнюю и верхнюю границы случайного числа.', syntax);
                            return value(`RoboMost::Random(${number(args[0], syntax.args[0])}, ${number(args[1], syntax.args[1])})`, 'Number', {nativeDouble: true});
                        }
                        if (name === 'SendMessage') name += ({Boolean: '.bool', String: '.text'})[args[1]?.type] || '.number';
                        const command = catalog.byId[name];
                        if (command) return callCommand(command, args, syntax.args, syntax, context, 'milliseconds');
                    },
                    resolveIndex: indexExpr,
                    resolveMember(item, name, syntax) {
                        const members = componentTypes[item.type];
                        if (!members || !owns(members, name)) fail(`У значения нет поля «${name}».`, syntax);
                        return value(`(${item.code}).${name}`, members[name]);
                    },
                    resolveAssignment(name, item, syntax) {
                        return assignSymbol(lookup(routine, name), item, syntax);
                    },
                    resolveIndexAssignment(target, index, item, syntax) {
                        if (!target.symbol) fail('Слева укажи элемент массива, сохранённого в переменной.', syntax);
                        const checked = astIndex(target, index, syntax), type = arrayItem(target.type);
                        if (item.type !== type) fail('Значение должно быть того же типа, что и элементы массива.', syntax);
                        const code = target.type === 'IntList' ? toInteger(item, syntax) : requireType(item, type, syntax);
                        return target.symbol.access
                            ? `${target.symbol.cpp}${target.symbol.access}setAt(${checked}, ${code});` : `${target.symbol.cpp}.at(${checked}) = ${code};`;
                    },
                    resolveArray(name, size, items, syntax) {
                        const type = arrayElement(items, syntax), symbol = lookup(routine, name);
                        const count = literalNumber(syntax.size);
                        if (count !== undefined && (!Number.isInteger(count) || count < 1)) {
                            fail('Размер массива должен быть целым положительным числом.', syntax.size);
                        }
                        if (count !== undefined && items?.length > count) fail('Значений больше, чем элементов массива.', syntax);
                        uses.arrays = true;
                        const initializer = (items || []).map((item, index) => type === 'Number'
                            ? number(item, syntax.items[index]) : requireType(item, type, syntax.items[index]));
                        return assignSymbol(symbol, value(`rm_makeArray<${cppType(type)}>(${number(size, syntax.size)}, {${initializer.join(', ')}})`, `Array:${type}`), syntax);
                    }
                };
                return context;
            }
            function nodeCall(node, context) {
                if (node.kind === 'timerRead') {
                    uses.timer = true;
                    return value('rm_timerRead()', 'Number', {nativeDouble: true});
                }
                const f = node.fields, ast = node.parsed.args;
                const args = ast.map(item => item && text.lowerExpression(item, context));
                if (node.kind === 'call') return callFunction(callableIds.get(f.functionId), args, ast, node);
                const command = catalog.byId[f.commandId];
                if (!command) fail('Не найдена команда EV3.', node);
                return callCommand(command, args, ast, node, context, f.timeUnit || 'milliseconds');
            }
            // Infer from assignments in every reachable block. A forward branch may make a different declaration visible first.
            const assignments = [];
            for (const routine of allGraphs) {
                for (const node of routine.ordered) {
                    if (!node.parsed) continue;
                    node.context = contextFor(routine, node);
                    const context = node.context;
                    for (const statement of node.parsed.statements || []) {
                        if (statement.type === 'arrayDeclaration') {
                            assignments.push({symbol: lookup(routine, statement.name), infer: () => `Array:${arrayElement(statement.items?.map(item => text.lowerExpression(item, context)), statement)}`});
                        }
                        if (statement.type === 'assignment' && statement.target.type === 'name' && statement.operator === '=') {
                            assignments.push({symbol: lookup(routine, statement.target.name), infer: () => text.lowerExpression(statement.value, context).type});
                        }
                    }
                    if (node.parsed.result) {
                        assignments.push({symbol: lookup(routine, node.parsed.result), infer: () => nodeCall(node, context).type});
                    }
                }
            }
            let uncertain = assignments;
            while (uncertain.length) {
                const skipped = [];
                for (const entry of uncertain) {
                    if (entry.symbol.type) continue;
                    try {
                        const type = entry.infer();
                        if (type === 'Void' || !cppType(type)) skipped.push(entry);
                        else entry.symbol.type = type;
                    } catch { skipped.push(entry); }
                }
                if (skipped.length === uncertain.length) break;
                uncertain = skipped;
            }
            for (const routine of allGraphs) {
                activeGraph = routine;
                for (const node of routine.ordered) {
                    if (!node.parsed) continue;
                    activeNode = node;
                    const context = node.context;
                    try {
                        const parsed = node.parsed;
                        const lower = item => text.lowerExpression(item, context);
                        node.statements = [];
                        switch (node.kind) {
                        case 'text':
                            node.statements = parsed.nativeSource !== undefined
                                ? parsed.nativeSource.split(/\r\n?|\n/).map((code, index) => ({code, sourceLine: index + 1}))
                                : text.lowerStatements(parsed.statements, context)
                                    .map((code, index) => ({code, sourceLine: line(parsed.statements[index])})).filter(item => item.code);
                            break;
                        case 'comment': node.statements = String(node.fields.text || '').split(/\r?\n/)
                            .map(item => ({code: '//   ' + item.replace(/[\r\u2028\u2029]/g, ' ').replace(/\\\s*$/, '')})); break;
                        case 'command': case 'call': case 'timerRead': {
                            const item = nodeCall(node, context);
                            if (node.kind === 'timerRead' && !parsed.result) fail('Укажи, в какую переменную записать время.', node);
                            node.statements = [{code: parsed.result ? assignSymbol(lookup(routine, parsed.result), item, node) : item.code + ';'}];
                            break;
                        }
                        case 'timerReset':
                            uses.timer = true;
                            node.statements = [{code: 'rm_timerReset();'}];
                            break;
                        case 'waitUntil': node.statements = [{code: `while (!(${boolean(lower(parsed.condition), parsed.condition)})) Wait(1);`}]; break;
                        case 'if': case 'while': node.condition = boolean(lower(parsed.condition), parsed.condition); break;
                        case 'repeat': node.count = unsignedCount(lower(parsed.count), parsed.count); break;
                        case 'for':
                            node.range = parsed.range.map(item => number(lower(item), item));
                            if (literalNumber(parsed.range[2]) === 0) fail('Шаг цикла должен отличаться от нуля.', parsed.range[2]);
                            break;
                        case 'switch': {
                            const choice = lower(parsed.expression);
                            if (!['Number', 'Boolean', 'String'].includes(choice.type)) fail('В «Выборе» укажи число, строку или логическое значение.', parsed.expression);
                            node.choice = choice;
                            node.cases = parsed.cases.map(item => {
                                const condition = lower(item);
                                return text.equalityOperand(condition, requireType(condition, choice.type, item));
                            });
                            break;
                        }
                        case 'end': {
                            if (routine.returnType && routine.returnType !== 'Void') fail('До «Конца» можно дойти без возвращаемого значения. Добавь «Вернуть значение».', node);
                            node.statements = [{code: routine.kind === 'main' ? 'return 0;' : 'return;'}];
                            break;
                        }
                        case 'return': {
                            if (routine.kind === 'main') fail('Для завершения главной схемы используй «Конец».', node);
                            if (routine.returnType === 'Void' && parsed.expression) fail('Подпрограмма объявлена без возвращаемого значения.', parsed.expression);
                            if (routine.returnType !== 'Void' && !parsed.expression) fail('Укажи возвращаемое значение.', node);
                            const item = parsed.expression && requireType(lower(parsed.expression), routine.returnType, parsed.expression);
                            node.statements = [{code: item ? `return ${item};` : 'return;'}];
                            break;
                        }
                        }
                    } catch (error) { report(errors, error); }
                }
                activeNode = null;
            }
            if (errors.length) return result();

            const lines = [];
            const emit = (code = '', level = 0, node, sourceLine, diagram) => {
                lines.push('    '.repeat(level) + code);
                if (node) sourceMap.push({line: lines.length, nodeId: node.id, diagramId: diagram.id, sourceLine});
            };
            const declaration = symbol => {
                const type = cppType(symbol.type);
                if (symbol.access === '.') return `rm_Global<${type}> ${symbol.cpp};`;
                if (symbol.access === '->') {
                    return `auto ${symbol.cpp} = std::make_shared<rm_Global<${type}>>(${symbol.parameter ? 'rm_arg_' + symbol.cpp : ''});`;
                }
                if (symbol.initializer) return `${type} ${symbol.cpp} = ${symbol.initializer.code};`;
                if (symbol.global && (symbol.type === 'Number' || symbol.type === 'Boolean')) return `${type} ${symbol.cpp};`;
                return `${type} ${symbol.cpp}{};`;
            };
            const signature = routine => {
                const args = routine.params.map(param => `${cppType(param.type)} ${routine.parallelGroups.size ? 'rm_arg_' : ''}${cppName(param.name)}`);
                return `${cppType(routine.returnType)} ${routine.cpp}(${args.join(', ')})`;
            };
            emit('#include "ev3.h"');
            emit();
            if (ports.size) {
                emit('// <EV3-STUDIO-PORTS>');
                if (options.programPorts || Object.keys(project.portNames || {}).length) emit('// RoboMost: program ports');
                emit('#ifndef EV3_STUDIO_PORT_DECLARATIONS');
                emit('#define EV3_STUDIO_PORT_DECLARATIONS');
                for (const port of ports.values()) emit(`inline constexpr ${port.type} ${port.code} = ${port.port};`);
                emit('#endif');
                emit('// </EV3-STUDIO-PORTS>');
                emit();
            }
            if (uses.arrays) for (const code of arraySupport.split('\n')) emit(code);
            if (hasFork || (useSynchronizedGlobals && globals.size)) for (const code of globalSupport.split('\n')) emit(code);
            if (hasFork) for (const code of parallelSupport.split('\n')) emit(code);
            if (uses.timer) for (const code of timerSupport.split('\n')) emit(code);
            if (allGraphs.some(routine => routine.counterRegions.size)) for (const code of forSupport.split('\n')) emit(code);
            for (const symbol of globals.values()) emit(declaration(symbol), 0, symbol.initializer?.node, symbol.initializer?.sourceLine, main);
            for (const name of shared.values()) emit(`SharedValue<double> ${name}{0};`);
            if (globals.size || shared.size) emit();
            for (const routine of [...functions, ...tasks]) emit(signature(routine) + ';');
            if (functions.length || tasks.length) emit();
            for (const routine of [...functions, ...tasks, main]) {
                emit((routine === main ? 'int main()' : signature(routine)) + ' {');
                if (routine === main) {
                    for (const [port, mode] of initialModes) emit(`SetSensorMode(S${port}, "${mode}");`, 1);
                    if (uses.timer) emit('rm_timerReset();', 1);
                }
                if (routine !== main) for (const symbol of routine.scope.values()) {
                    if (!symbol.parameter || symbol.access) emit(declaration(symbol), 1);
                }
                const body = makeBody(routine);
                for (const row of body) emit(row.code, row.level, row.node, row.sourceLine, routine);
                emit('}');
                emit();
            }
            // The runtime header supplies the additional standard library and block helpers.
            if (lines.some(code => /\b(?:RoboMost|std)::/.test(code))) {
                lines.splice(1, 0, '#include "blocks_runtime.h"');
                for (const item of sourceMap) item.line++;
            }
            return result(lines.join('\n'));
        } catch (error) {
            report(errors, error);
            return result();
        }
    }

    const arraySupport = `std::size_t rm_arrayIndex(double index) {
    if (index < 0 || std::trunc(index) != index)
        throw std::out_of_range("Индекс должен быть целым неотрицательным числом");
    return static_cast<std::size_t>(RoboMost::Integer(index, "Индекс выходит за границы массива"));
}

template <typename T>
std::vector<T> rm_makeArray(double count, std::initializer_list<T> initial) {
    if (count <= 0 || std::trunc(count) != count)
        throw std::out_of_range("Размер массива должен быть целым положительным числом");
    const auto size = static_cast<std::size_t>(RoboMost::Integer(count, "Слишком большой массив"));
    if (initial.size() > size)
        throw std::out_of_range("Значений больше, чем элементов массива");
    std::vector<T> result(initial);
    result.resize(size);
    return result;
}
`;
    const globalSupport = `template <typename T>
class rm_Global {
public:
    rm_Global() = default;
    explicit rm_Global(T value) : value_(std::move(value)) {}

    T get() const {
        const std::lock_guard<ev3studio::platform::Mutex> lock(mutex_);
        return value_;
    }

    void set(T value) {
        const std::lock_guard<ev3studio::platform::Mutex> lock(mutex_);
        value_ = std::move(value);
    }

    template <typename Array = T>
    typename Array::value_type getAt(std::size_t index) const {
        const std::lock_guard<ev3studio::platform::Mutex> lock(mutex_);
        return value_.at(index);
    }

    template <typename Array = T>
    void setAt(std::size_t index, typename Array::value_type value) {
        const std::lock_guard<ev3studio::platform::Mutex> lock(mutex_);
        value_.at(index) = std::move(value);
    }

private:
    mutable ev3studio::platform::Mutex mutex_;
    T value_{};
};
`;
    const parallelSupport = `void rm_runParallel(std::initializer_list<std::function<void()>> branches) {
    std::vector<Task> tasks;
    tasks.reserve(branches.size());
    try {
        for (const auto &branch : branches) tasks.push_back(StartTask(branch));
        while (!tasks.empty()) {
            ev3studio::detail::CheckCancelled();
            for (auto task = tasks.begin(); task != tasks.end();) {
                if (TaskRunning(*task)) {
                    ++task;
                } else {
                    WaitTask(*task);
                    task = tasks.erase(task);
                }
            }
            if (!tasks.empty()) ev3studio::platform::SleepMs(1);
        }
    } catch (...) {
        for (const auto &task : tasks) StopTask(task);
        throw;
    }
}
`;
    const timerSupport = `SharedValue<std::int64_t> rm_timerStart{0};

void rm_timerReset() {
    rm_timerStart.Set(Time());
}

double rm_timerRead() {
    const auto start = rm_timerStart.Get();
    return static_cast<double>(std::max<std::int64_t>(0, Time() - start));
}
`;
    const forSupport = `class rm_ForRange {
public:
    rm_ForRange() = default;
    rm_ForRange(double start, double end, double step) { reset(start, end, step); }

    void reset(double start, double end, double step) {
        if (!std::isfinite(start) || !std::isfinite(end) || !std::isfinite(step) || step == 0)
            throw std::invalid_argument("Для цикла укажи конечные числа и ненулевой шаг");
        start_ = current_ = start;
        end_ = end;
        step_ = step;
        active_ = true;
        index_ = 0;
    }

    bool active() const { return active_; }
    void clear() { active_ = false; }
    double value() const { return current_; }

    bool advance() {
        if (index_ > 0) {
            const double next = start_ + static_cast<double>(index_) * step_;
            if (next == current_) throw std::out_of_range("Шаг цикла слишком мал для текущего счётчика");
            current_ = next;
        }
        active_ = step_ > 0 ? current_ < end_ : current_ > end_;
        if (active_) ++index_;
        return active_;
    }

private:
    double start_ = 0, current_ = 0, end_ = 0, step_ = 0;
    std::uint64_t index_ = 0;
    bool active_ = false;
};
`;

    function makeBody(routine, entry = routine.start, ids = routine.reachable, boundary) {
        if (!routine.parallelGroups.size) return structured(routine) || dispatch(routine);
        const reachable = new Set(ids);
        if (boundary) reachable.add(boundary);
        for (const id of reachable) {
            const group = routine.parallelGroups.get(id);
            if (!group) continue;
            for (const member of group.members) reachable.delete(member);
        }
        const graph = {...routine, start: entry, reachable, ordered: [], nodes: new Map(), outgoing: new Map(), incoming: new Map()};
        for (const original of routine.ordered) {
            if (!reachable.has(original.id)) continue;
            const node = {...original}, group = routine.parallelGroups.get(node.id);
            if (node.id === boundary) {
                node.kind = 'end';
                node.statements = [{code: 'return;'}];
                graph.outgoing.set(node.id, new Map());
            } else if (group) {
                node.branches = group.branches.map(branch => makeBody(routine, branch.entry, branch.nodes, group.join));
                graph.outgoing.set(node.id, new Map([['next', group.join]]));
            } else graph.outgoing.set(node.id, routine.outgoing.get(node.id));
            graph.ordered.push(node);
            graph.nodes.set(node.id, node);
            graph.incoming.set(node.id, []);
        }
        for (const [id, outgoing] of graph.outgoing) {
            for (const target of outgoing.values()) graph.incoming.get(target).push(id);
        }
        return structured(graph) || dispatch(graph);
    }

    function branchStatements(node, level, write) {
        if (node.parsed?.nativeSource !== undefined) {
            write(level, '[&]() -> void {', node);
            // Preserve literal contents and continuations as well as the user's indentation.
            for (const item of node.statements) write(0, item.code, node, item.sourceLine);
            write(level, '}();', node);
        } else {
            for (const item of node.statements) write(level, item.code, node, item.sourceLine);
        }
        if (!node.branches) return;
        write(level, 'rm_runParallel({', node);
        node.branches.forEach((rows, index) => {
            write(level + 1, '[=]() {', node);
            for (const row of rows) write(row.level === 0 ? 0 : level + 1 + row.level, row.code, row.node, row.sourceLine);
            write(level + 1, '}' + (index + 1 < node.branches.length ? ',' : ''), node);
        });
        write(level, '});', node);
    }

    function components(allowed, graph) {
        const seen = new Map(), low = new Map(), stack = [], inStack = new Set(), result = new Map();
        function visit(id) {
            seen.set(id, seen.size);
            low.set(id, seen.get(id));
            stack.push(id);
            inStack.add(id);
            for (const destination of graph.outgoing.get(id).values()) {
                if (!allowed.has(destination)) continue;
                if (!seen.has(destination)) {
                    visit(destination);
                    low.set(id, Math.min(low.get(id), low.get(destination)));
                } else if (inStack.has(destination)) low.set(id, Math.min(low.get(id), seen.get(destination)));
            }
            if (low.get(id) !== seen.get(id)) return;
            const component = new Set();
            let node;
            do {
                node = stack.pop();
                inStack.delete(node);
                component.add(node);
                result.set(node, component);
            } while (node !== id);
        }
        for (const id of allowed) if (!seen.has(id)) visit(id);
        return result;
    }

    function commonTarget(targets, allowed, stops, graph) {
        const paths = [];
        for (const start of new Set(targets)) {
            const distances = new Map([[start, 0]]), pending = [start];
            for (let index = 0; index < pending.length; ++index) {
                const id = pending[index];
                if (stops.has(id) || !allowed.has(id)) continue;
                for (const target of graph.outgoing.get(id).values()) {
                    if (distances.has(target)) continue;
                    distances.set(target, distances.get(id) + 1);
                    pending.push(target);
                }
            }
            paths.push(distances);
        }
        let closest = null, best = Infinity;
        for (const id of paths[0].keys()) {
            const distances = paths.map(path => path.get(id));
            if (distances.includes(undefined)) continue;
            const score = distances.reduce((total, distance) => total + distance, 0);
            if (score < best) {
                best = score;
                closest = id;
            }
        }
        return closest;
    }

    function needsLoopCheckpoint(graph, header, component, conditionExit) {
        const pending = [header.id], visited = new Set(pending);
        // Cut paths at literal Wait calls. An uncut path back to the header can spin without yielding.
        for (let index = 0; index < pending.length; ++index) {
            const id = pending[index];
            const node = graph.nodes.get(id);
            if (node.parsed?.nativeSource === undefined && node.statements.some(item => /^Wait\(\d+\);$/.test(item.code))) continue;
            for (const target of graph.outgoing.get(id).values()) {
                if (id === header.id && target === conditionExit) continue;
                if (target === header.id || !component.has(target)) return true;
                if (!visited.has(target)) {
                    visited.add(target);
                    pending.push(target);
                }
            }
        }
        return false;
    }

    function structured(graph) {
        if (graph.reachable.size > 1000) return null;
        const emitted = new Set(), rows = [], fallback = Symbol('irreducible');
        let serial = 0, regionCount = 0;
        const emit = (level, code, node, sourceLine) => rows.push({level, code, node, sourceLine});
        const mark = node => {
            if (emitted.has(node.id)) throw fallback;
            emitted.add(node.id);
        };
        const statements = (node, level) => {
            branchStatements(node, level, emit);
            if (node.kind === 'start') emit(level, '// Начало', node);
            if (node.kind === 'merge' || node.kind === 'endIf') emit(level, '// Конец условия', node);
            if (node.kind === 'joinTasks') emit(level, '// Слияние задач', node);
        };
        function branch(node, allowed, stops, level) {
            const outgoing = graph.outgoing.get(node.id);
            if (node.kind === 'repeat' || node.kind === 'for') throw fallback;
            if (!['if', 'while', 'switch'].includes(node.kind)) {
                statements(node, level);
                return outgoing.get('next') || null;
            }
            const targets = outputs(node).map(output => outgoing.get(output));
            const join = commonTarget(targets, allowed, stops, graph);
            const boundaries = new Map(stops);
            if (join) boundaries.set(join, '');
            if (node.kind === 'switch') {
                const choice = `rm_choice${serial++}`;
                emit(level, `${cppType(node.choice.type)} ${choice} = ${node.choice.code};`, node);
                if (node.cases.length) {
                    node.cases.forEach((condition, index) => {
                        emit(level, `${index ? '} else ' : ''}if (${choice} == ${condition}) {`, node);
                        region(targets[index], allowed, boundaries, level + 1);
                    });
                    emit(level, '} else {', node);
                    region(targets[targets.length - 1], allowed, boundaries, level + 1);
                    emit(level, '}', node);
                } else region(targets[0], allowed, boundaries, level);
            } else {
                const [yes, no] = targets;
                emit(level, `if (${node.condition}) {`, node);
                region(yes, allowed, boundaries, level + 1);
                if (no !== join || (join && stops.get(join))) {
                    emit(level, '} else {', node);
                    region(no, allowed, boundaries, level + 1);
                }
                emit(level, '}', node);
            }
            return join;
        }
        function loop(header, component, allowed, stops, level) {
            const outgoing = graph.outgoing.get(header.id), otherExits = new Set();
            for (const id of component) {
                if (id !== header.id && graph.incoming.get(id).some(from => allowed.has(from) && !component.has(from))) throw fallback;
                for (const to of graph.outgoing.get(id).values()) if (!component.has(to)) otherExits.add(to);
            }
            if (otherExits.size > 1) throw fallback;
            const exit = [...otherExits][0];
            const inside = new Set(component);
            inside.delete(header.id);
            const boundaries = new Map(stops);
            boundaries.set(header.id, '');
            if (exit) boundaries.set(exit, 'break;');
            mark(header);
            const body = outgoing.get('body');
            if (['while', 'repeat', 'for'].includes(header.kind) && component.has(body) && outgoing.get('exit') === exit) {
                if (header.kind === 'repeat') {
                    const extraExit = [...inside].some(id => [...graph.outgoing.get(id).values()].includes(exit));
                    if (extraExit) throw fallback;
                    const counter = `rm_repeat${serial++}`;
                    emit(level, `for (int ${counter} = ${header.count}; ${counter} > 0; --${counter}) {`, header);
                } else if (header.kind === 'for') {
                    const counter = graph.counterRegions.get(header.id).cpp;
                    const range = counter + 'Range';
                    emit(level, `for (rm_ForRange ${range}(${header.range.join(', ')}); ${range}.advance();) {`, header);
                    emit(level + 1, `const double ${counter} = ${range}.value();`, header);
                } else emit(level, `while (${header.condition}) {`, header);
                if (needsLoopCheckpoint(graph, header, component, exit)) emit(level + 1, 'Wait(0);', header);
                region(body, inside, boundaries, level + 1);
            } else {
                emit(level, 'while (true) {', header);
                if (needsLoopCheckpoint(graph, header, component)) emit(level + 1, 'Wait(0);', header);
                const next = branch(header, inside, boundaries, level + 1);
                if (next) region(next, inside, boundaries, level + 1);
            }
            emit(level, '}', header);
            return exit;
        }
        function region(entry, allowed, stops, level) {
            if (++regionCount > 1300 || level > 100) throw fallback;
            if (!entry || stops.has(entry)) {
                if (entry && stops.get(entry)) emit(level, stops.get(entry), graph.nodes.get(entry));
                return;
            }
            const parts = components(allowed, graph);
            let next = entry;
            while (next) {
                if (stops.has(next)) {
                    if (stops.get(next)) emit(level, stops.get(next), graph.nodes.get(next));
                    return;
                }
                if (!allowed.has(next)) throw fallback;
                const node = graph.nodes.get(next), part = parts.get(next);
                if (part.size > 1 || [...graph.outgoing.get(next).values()].includes(next)) {
                    next = loop(node, part, allowed, stops, level);
                } else {
                    mark(node);
                    next = branch(node, allowed, stops, level);
                }
            }
        }
        try {
            region(graph.start, graph.reachable, new Map(), 1);
            return emitted.size === graph.reachable.size ? rows : null;
        } catch (error) {
            if (error !== fallback) throw error;
            return null;
        }
    }

    function dispatch(graph) {
        const rows = [], steps = new Map(graph.ordered.map((node, index) => [node.id, index]));
        const add = (level, code, node, sourceLine) => rows.push({level, code, node, sourceLine});
        for (const node of graph.ordered) if (node.kind === 'repeat') add(1, `int rm_repeat${steps.get(node.id)} = -1;`, node);
        const regions = [...graph.counterRegions.values()].filter(region => graph.reachable.has(region.id));
        for (const region of regions) {
            const node = graph.nodes.get(region.id);
            add(1, `rm_ForRange ${region.cpp}Range;`, node);
            add(1, `double ${region.cpp} = 0;`, node);
        }
        add(1, `int rm_step = ${steps.get(graph.start)};`);
        add(1, 'while (true) {');
        add(2, 'ev3studio::detail::CheckCancelled();');
        add(2, 'switch (rm_step) {');
        for (const node of graph.ordered) {
            const destinations = graph.outgoing.get(node.id), step = output => steps.get(destinations.get(output));
            const index = steps.get(node.id);
            add(2, `case ${index}: {`, node);
            branchStatements(node, 3, add);
            if (node.kind === 'if' || node.kind === 'while') {
                const [first, second] = outputs(node);
                add(3, `rm_step = ${node.condition} ? ${step(first)} : ${step(second)};`, node);
            } else if (node.kind === 'repeat') {
                const counter = `rm_repeat${index}`;
                add(3, `if (${counter} < 0) ${counter} = ${node.count};`, node);
                add(3, `if (${counter} > 0) {`, node);
                add(4, `--${counter};`, node);
                add(4, `rm_step = ${step('body')};`, node);
                add(3, '} else {', node);
                add(4, `${counter} = -1;`, node);
                add(4, `rm_step = ${step('exit')};`, node);
                add(3, '}', node);
            } else if (node.kind === 'for') {
                const counter = graph.counterRegions.get(node.id).cpp, range = counter + 'Range';
                add(3, `if (!${range}.active()) ${range}.reset(${node.range.join(', ')});`, node);
                add(3, `if (${range}.advance()) {`, node);
                add(4, `${counter} = ${range}.value();`, node);
                add(4, `rm_step = ${step('body')};`, node);
                add(3, '} else {', node);
                add(4, `rm_step = ${step('exit')};`, node);
                add(3, '}', node);
            } else if (node.kind === 'switch') {
                const choice = `rm_choice${index}`;
                add(3, `${cppType(node.choice.type)} ${choice} = ${node.choice.code};`, node);
                node.cases.forEach((condition, i) => add(3, `${i ? 'else ' : ''}if (${choice} == ${condition}) rm_step = ${step('case:' + i)};`, node));
                add(3, `${node.cases.length ? 'else ' : ''}rm_step = ${step('default')};`, node);
            } else if (!terminals.has(node.kind)) add(3, `rm_step = ${step('next')};`, node);
            if (!terminals.has(node.kind)) {
                for (const region of regions) {
                    if (!(region.body.has(node.id) || region.id === node.id) ||
                        ![...destinations.values()].includes(region.exit)) continue;
                    add(3, `if (rm_step == ${steps.get(region.exit)}) ${region.cpp}Range.clear();`, node);
                }
                add(3, 'break;', node);
            }
            add(2, '}', node);
        }
        add(2, 'default: throw std::logic_error("Неверный переход между блоками");');
        add(2, '}');
        add(1, '}');
        return rows;
    }

    function zmGenerator() {
        return typeof module === 'object' && module.exports
            ? require('./zmrobo-diagram-generator.js') : globalThis.RoboMostZmDiagramGenerator;
    }

    function identifier(name, controller) {
        return ['E6', 'M6', 'E7', 'SPIKE'].includes(controller) ? zmGenerator().identifier(name) : isName(name);
    }

    return {generate, outputs, outputTitle, identifier, graph, analyzeRegions, orderDiagnostics, components, commonTarget};
});
