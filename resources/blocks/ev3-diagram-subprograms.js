(function (root, factory) {
    const api = factory();
    if (typeof module === 'object' && module.exports) module.exports = api;
    else root.RoboMostDiagramSubprograms = api;
})(globalThis, function () {
    'use strict';

    const format = 'robomost-diagram-subprogram';
    const maxBytes = 2 * 1024 * 1024;
    const copy = value => JSON.parse(JSON.stringify(value));
    const taskCommands = new Set(['StartTask', 'StopTask', 'WaitTask', 'TaskRunning',
        'startTask', 'stopTask', 'waitTask', 'taskRunning']);
    const identifier = /^[\p{L}_][\p{L}\p{M}\p{N}_]*$/u;
    const tokens = /(?<literal>R"(?<delimiter>[^ ()\\\t\r\n]{0,16})\([\s\S]*?\)\k<delimiter>"|"""[\s\S]*?(?:"""|$)|'''[\s\S]*?(?:'''|$)|"(?:\\[\s\S]|[^"\\])*"|'(?:\\[\s\S]|[^'\\])*')|(?<name>[\p{L}_][\p{L}\p{M}\p{N}_]*)|::|->|\S/u;
    const diagramTokens = new RegExp(/(?<comment>\/\/[^\r\n]*|#[^\r\n]*|\/\*[\s\S]*?(?:\*\/|$))/.source + '|' + tokens.source, 'gu');
    const cppTokens = new RegExp(/(?<comment>\/\/[^\r\n]*|\/\*[\s\S]*?(?:\*\/|$))/.source + '|' + tokens.source, 'gu');
    const pythonTokens = new RegExp(/(?<comment>#[^\r\n]*)/.source + '|' + tokens.source, 'gu');

    function taskArgument(value, replace) {
        if (typeof value !== 'string') return value;
        const quote = /^(['"])(.*?)\1$/u.exec(value);
        const target = replace('task', quote ? quote[2] : value);
        return target ? (quote ? quote[1] + target + quote[1] : target) : value;
    }

    function rewriteCode(source, replace, syntax) {
        if (typeof source !== 'string' || !source) return source;
        const words = [...source.matchAll(syntax)].filter(token => !token.groups.comment);
        let result = '', offset = 0;
        const write = (token, value) => {
            if (!value || value === token[0]) return;
            result += source.slice(offset, token.index) + value;
            offset = token.index + token[0].length;
        };
        for (let index = 0; index + 1 < words.length; ++index) {
            const token = words[index];
            const name = token.groups.name;
            if (!name || words[index + 1][0] !== '(' || ['.', '::', '->'].includes(words[index - 1]?.[0])) continue;
            write(token, replace('name', name));
            const argument = words[index + 2];
            if (taskCommands.has(name) && argument &&
                (argument.groups.literal || argument.groups.name) && words[index + 3]?.[0] === ')')
                write(argument, taskArgument(argument[0], replace));
        }
        return result + source.slice(offset);
    }

    function visitReferences(diagram, replace, platform) {
        for (const {kind, fields} of diagram.nodes) {
            if (!fields || kind === 'comment') continue;
            if (kind === 'call' && typeof fields.functionId === 'string') {
                const id = replace('functionId', fields.functionId);
                if (id) fields.functionId = id;
            }
            if (kind === 'text' && typeof fields.text === 'string') {
                const syntax = fields.mode !== 'native' ? diagramTokens : platform === 'zmrobo' ? pythonTokens : cppTokens;
                fields.text = rewriteCode(fields.text, replace, syntax);
            }
            for (const key of ['displayVar','condition', 'count', 'start', 'end', 'step', 'value']) {
                if (typeof fields[key] === 'string') fields[key] = rewriteCode(fields[key], replace, diagramTokens);
            }
            if (Array.isArray(fields.cases))
                fields.cases = fields.cases.map(value => rewriteCode(value, replace, diagramTokens));
            if (Array.isArray(fields.args)) {
                fields.args = fields.args.map((value, index) => kind === 'command' && index === 0 && taskCommands.has(fields.commandId)
                    ? taskArgument(value, replace) : rewriteCode(value, replace, diagramTokens));
            }
        }
    }

    function renameCalls(project, previous, name) {
        if (previous === name) return;
        for (const diagram of [project.main, ...project.functions, ...project.tasks]) {
            visitReferences(diagram, (kind, ref) => kind === 'name' && ref === previous ? name : undefined, project.platform);
        }
    }

    function exportSubprogram(project, entryId, extra=[]) {
        const entry = project.functions.find(item => item.id === entryId);
        if (!entry) throw new Error('Выбери подпрограмму для сохранения.');
        const routines = [...project.functions, ...project.tasks];
        const byName = new Map(routines.map(item => [item.name, item]));
        const byId = new Map(routines.map(item => [item.id, item]));
        const selected=[entry,...project.functions.filter(fn=>extra.includes(fn.id)&&fn!==entry)];
        const included = new Set(selected);
        const queue = [...selected];
        for (const item of queue) {
            visitReferences(copy(item), (kind, key) => {
                const dependency = kind === 'name' ? byName.get(key)
                    : kind === 'task' ? byId.get(key) || byName.get(key) : byId.get(key);
                if (dependency && !included.has(dependency)) {
                    included.add(dependency);
                    queue.push(dependency);
                }
            }, project.platform);
        }
        return {format, version: 1, platform: project.platform, name: selected.map(e=>e.name).join(' + ').slice(0,100), entryId,
            functions: project.functions.filter(item => included.has(item)).map(copy),
            tasks: project.tasks.filter(item => included.has(item)).map(copy)};
    }

    function validDiagram(diagram) {
        if (typeof diagram?.id !== 'string' || !diagram.id || !identifier.test(diagram.name || '') ||
            !Array.isArray(diagram.nodes) || !Array.isArray(diagram.edges) ||
            diagram.nodes.length > 2500 || diagram.edges.length > 8000) return false;
        const ids = new Set();
        for (const node of diagram.nodes) {
            if (typeof node?.id !== 'string' || !node.id || ids.has(node.id) || typeof node.kind !== 'string' ||
                (node.fields != null && (typeof node.fields !== 'object' || Array.isArray(node.fields)))) return false;
            ids.add(node.id);
        }
        return diagram.edges.every(edge => edge && typeof edge.id === 'string' &&
            ids.has(edge.from) && ids.has(edge.to) && typeof edge.output === 'string');
    }

    function importSubprogram(project, file, newId) {
        const invalid = 'Некорректный файл подпрограммы RoboMost.';
        if (file?.format !== format || file.version !== 1 || !Array.isArray(file.functions) || !Array.isArray(file.tasks))
            throw new Error(invalid);
        if (file.platform !== project.platform)
            throw new Error('Эта подпрограмма предназначена для другой платформы.');
        const imported = [...file.functions, ...file.tasks];
        if (!file.functions.some(item => item?.id === file.entryId) ||
            !imported.every(validDiagram) ||
            new Set(imported.map(item => item.id)).size !== imported.length ||
            new Set(imported.map(item => item.name)).size !== imported.length) throw new Error(invalid);
        const types = new Set(['Number', 'Boolean', 'String', 'Array:Number', 'Array:Boolean', 'Array:String']);
        for (const fn of file.functions) {
            if ((fn.returnType != null && fn.returnType !== 'Void' && !types.has(fn.returnType)) ||
                (fn.parameters != null && (!Array.isArray(fn.parameters) || fn.parameters.some(parameter =>
                    !identifier.test(parameter?.name || '') || !types.has(parameter.type)) ||
                    new Set(fn.parameters.map(parameter => parameter.name)).size !== fn.parameters.length))) throw new Error(invalid);
        }

        const existing = [...project.functions, ...project.tasks];
        const occupiedNames = new Set(existing.map(item => item.name));
        const reservedNames = new Set([...occupiedNames, ...imported.map(item => item.name)]);
        const reservedIds = new Set([project.main.id || 'main', ...existing.map(item => item.id)]);
        const names = new Map(), ids = new Map();
        for (const item of imported) {
            if (occupiedNames.has(item.name)) {
                let suffix = 2;
                while (reservedNames.has(item.name + '_' + suffix)) ++suffix;
                const name = item.name + '_' + suffix;
                names.set(item.name, name);
                reservedNames.add(name);
            }
            let id;
            do { id = newId(); } while (reservedIds.has(id));
            reservedIds.add(id);
            ids.set(item.id, id);
        }

        const functionIds = new Set(file.functions.map(item => item.id));
        const importDiagram = item => {
            const graph = copy(item);
            graph.id = ids.get(item.id);
            graph.name = names.get(item.name) || item.name;
            for (const node of graph.nodes) node.fields ||= {};
            visitReferences(graph, (kind, ref) => {
                if (kind === 'functionId') {
                    if (!functionIds.has(ref)) throw new Error('В файле отсутствует вызываемая подпрограмма.');
                    return ids.get(ref);
                }
                return kind === 'task' ? ids.get(ref) || names.get(ref) : names.get(ref);
            }, project.platform);
            return graph;
        };
        const functions = file.functions.map(item => ({
            ...importDiagram(item), parameters: copy(item.parameters ?? []), returnType: item.returnType || 'Void'
        }));
        const tasks = file.tasks.map(importDiagram);
        const combined = {...project, functions: [...project.functions, ...functions], tasks: [...project.tasks, ...tasks]};
        if (new TextEncoder().encode(JSON.stringify(combined)).length > maxBytes)
            throw new Error('Блок-схема превышает 2 МБ после загрузки подпрограммы.');
        return {functions, tasks, entryId: ids.get(file.entryId)};
    }

    return {exportSubprogram, importSubprogram, renameCalls};
});
