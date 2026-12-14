(function (root, factory) {
    const common = typeof module === 'object' && module.exports;
    const api = factory(common ? require('./vex-catalog.js') : root.RoboMostVexData);
    if (common) module.exports = api;
    else root.RoboMostVexCode = api;
})(globalThis, function (data) {
    'use strict';
    const isVex = controller => controller === 'IQ1' || controller === 'IQ2';
    const languageFor = (controller, selected) => controller === 'IQ2' && selected === 'python' ? 'python' : 'cpp';
    const reserved = new Set(('and as assert auto bool break Brain brain case catch char class const continue def default delete double else enum except false False float for from global if import in int lambda long namespace new None not or pass print private public raise return short signed static struct switch template this throw True true try typedef unsigned using virtual void while yield').split(' '));
    const identifier = name => typeof name === 'string' && /^[a-zA-Z_][a-zA-Z_0-9]*$/.test(name) && !name.startsWith('rm_') && !reserved.has(name);
    const hardware = Object.fromEntries(data.hardware.map(device => [device.id,device]));
    const sensorDevice = sensor => sensor?.vexDevice ||
        ({color:'optical',ultrasonic:'distance',touch:'bumper',gyro:'gyro'})[sensor?.type];
    function smartPorts(robot = {}) {
        return Array.from({length:12},(_,i) => {
            const port=i+1, letter=String.fromCharCode(65+i);
            const sensor=(robot.sensors || []).find(item=>Number(item.port)===port);
            const motor=robot.motorTypes?.[letter]==='large';
            const id=motor?'motor':sensorDevice(sensor);
            return {port,device:hardware[id],name:motor?robot.motorNames?.[letter]:sensor?.name};
        });
    }
    const signature = command => command.id.slice(4) + '(' + command.args.map(arg => arg.name).join(', ') + ')';
    function catalogue(controller, language) {
        const generation = controller === 'IQ1' ? 1 : 2;
        return data.commands.filter(c => (!c.generation || c.generation === generation) && c[language]).map(c => ({
            ...c, signature: signature(c), type: 'vex_' + c.id.slice(4).replaceAll('.', '_'),
            output: c.returnType !== 'Void', function: c.id, portArgs: c.device === 'drive' ? 2 : 0,
            args: c.args.map(a => ({...a, key: a.name, options: data.enums[a.type]?.map(([id, label]) => [id, label])}))
        }));
    }
    function makeWriter(controller, selected, robot = {}, callbackExists) {
        const language = languageFor(controller, selected);
        const py = language === 'python', commands = new Map(catalogue(controller, language).map(c => [c.id, c]));
        const declarations = new Map(), ports = new Map(), used = new Set();
        const configured=smartPorts(robot);
        const literal = value => {
            if (typeof value === 'string') return JSON.stringify(value);
            if (typeof value === 'boolean') return py ? value ? 'True' : 'False' : String(value);
            if (typeof value === 'number' && Number.isFinite(value)) return String(value);
            throw Error('Введи число, строку или логическое значение.');
        };
        const portNumber = value => {
            const n = Number(value);
            if (!Number.isInteger(n) || n < 1 || n > 12) throw Error('Укажи порт VEX IQ от 1 до 12.');
            return n;
        };
        function motorGroup(name, numbers) {
            if (declarations.has(name)) return name;
            if (!Array.isArray(numbers) || numbers.length < 2 || new Set(numbers.map(Number)).size !== numbers.length)
                throw Error('Назначь группе как минимум два разных мотора.');
            const motors=numbers.map(port=>device('motor',port)).join(', ');
            declarations.set(name, py ? name+' = MotorGroup('+motors+')' : 'motor_group '+name+'('+motors+');');
            return name;
        }
        function device(type, requestedPort) {
            if (type === 'motorGroup') {
                const group=Number(requestedPort ?? 1);
                if (!Number.isInteger(group) || group<1 || group>4) throw Error('Укажи группу моторов от 1 до 4.');
                return motorGroup('rm_motor_group_'+group,robot.vexMotorGroups?.[group]);
            }
            if (['controller','inertial','drive','smartdrive'].includes(type)) {
                const name = 'rm_' + type;
                if (declarations.has(name)) return name;
                if (type === 'controller') declarations.set(name, py ? name + ' = Controller()' : 'controller ' + name + ';');
                if (type === 'inertial')
                    declarations.set(name, py ? name+' = Inertial()' :
                        'inertial '+name+(robot.vexInertialDirection==='left'?'(turnType::left)':'')+';');
                if (type === 'drive' || type === 'smartdrive') {
                    const left = (robot.vexLeftPorts ?? [robot.vexLeftPort ?? 1]).map(portNumber);
                    const right = (robot.vexRightPorts ?? [robot.vexRightPort ?? 6]).map(portNumber);
                    if (!left.length || left.length !== right.length || left.length > 2 ||
                        new Set([...left,...right]).size !== left.length + right.length)
                        throw Error('Назначь колёсной базе по одному или два разных мотора на каждую сторону.');
                    const side=(key,values)=>values.length===1 ? device('motor',values[0]) : motorGroup('rm_drive_'+key,values);
                    const args=[side('left',left),side('right',right)];
                    if (type === 'smartdrive') args.push(device('inertial'));
                    args.push(200,145.3966,101.6,py?'MM':'mm',1);
                    const constructor=type==='drive'?(py?'DriveTrain':'drivetrain'):(py?'SmartDrive':'smartdrive');
                    declarations.set(name, (py ? name + ' = ' + constructor : constructor + ' ' + name) +
                        '(' + args.join(', ') + (py ? ')' : ');'));
                }
                return name;
            }
            const n = portNumber(requestedPort);
            const port=configured[n-1];
            const name=port.device?.id===type && identifier(port.name) ? port.name : 'rm_' + type + '_' + n;
            if (ports.has(n) && ports.get(n) !== type)
                throw Error('На порт ' + n + ' назначены два разных устройства.');
            if (declarations.has(name)) {
                if (ports.get(n)===type) return name;
                throw Error('Имя устройства «'+name+'» уже используется.');
            }
            ports.set(n, type);
            const [cppClass, pythonClass] = data.devices[type];
            const reverse=robot.vexMotorReverse?.[n] ?? (robot.vexRightPorts ?? [robot.vexRightPort ?? 6]).includes(n);
            const args = (py ? 'Ports.PORT' : 'PORT') + n + (type === 'motor' ? ', ' + literal(reverse) : '');
            declarations.set(name, (py ? name + ' = ' + pythonClass + '(' : cppClass + ' ' + name + '(') + args + (py ? ')' : ');'));
            return name;
        }
        function enumValue(arg, value) {
            const item = data.enums[arg.type]?.find(([id]) => id === String(value));
            if (!item) throw Error('Недопустимое значение параметра «' + arg.label + '».');
            if (py) return item[2];
            if (arg.type === 'Color') return 'colorType::' + item[0];
            return item[0];
        }
        function command(id, args, lower) {
            if (id === 'WaitSeconds') return wait(lower(args[0]) + ' * 1000');
            const row = commands.get(id);
            if (!row) throw Error('Команда ' + id + ' недоступна для выбранного контроллера и языка.');
            if (args.length > row.args.length) throw Error('Лишние параметры команды «' + row.title + '».');
            let object = '';
            const rendered = row.args.map((arg, i) => {
                const value = args[i] ?? {type: 'literal', value: arg.default};
                if (arg.type === 'Port' || arg.type === 'MotorGroup') {
                    object = device(row.device, value.value ?? value.name);
                    return '';
                }
                if (arg.type === 'Callback' || arg.type === 'Symbol') {
                    const name=value.value ?? value.name;
                    if (!identifier(name)) throw Error('Укажи имя для параметра «'+arg.label+'».');
                    if (arg.type==='Symbol') return name;
                    if (callbackExists && !callbackExists(name,arg.parameters))
                        throw Error('Создай подпрограмму «'+name+'» без результата с числом параметров '+arg.parameters+'.');
                    if (!py && arg.parameters===4)
                        return '[](axisType axis,double x,double y,double z){ '+name+'(static_cast<int>(axis), x, y, z); }';
                    return name;
                }
                if (data.enums[arg.type]) return enumValue(arg, value.value ?? value.name);
                return lower(value);
            });
            if (row.device && !object) object = device(row.device);
            used.add(id);
            return row[language].replace('@', object).replace(/\$(\d+)/g, (_, i) => rendered[Number(i)]);
        }
        function header() {
            const list = [...declarations.values()].join('\n');
            return (py ? 'from vex import *\nimport math\n\nbrain = Brain()\n'
                : '#include "vex.h"\n#include <math.h>\n\nusing namespace vex;\n\nbrain Brain;\n') + (list ? list + '\n' : '') + '\n';
        }
        const wait = millis => 'wait(' + millis + (py ? ', MSEC)' : ', msec)');
        const print = (value, string) => py ? 'brain.screen.print(' + value + ')'
            : string ? 'Brain.Screen.print("%s", ' + value + ')' : 'Brain.Screen.print("%g", double(' + value + '))';
        return {py, language, command, header, literal, wait, print, used};
    }

    function generate(program, options = {}) {
        let blockId;
        try {
            const w = makeWriter(program.controller, options.codeLanguage, options.robot, (name,parameters) =>
                (program.functions || []).some(f=>f.name===name && f.args.length===parameters &&
                    !f.result && !f.returnsValue && (!f.returnType || f.returnType==='Void')));
            if (program.version !== 1 || !isVex(program.controller)) throw Error('Неверный формат программы VEX IQ.');
            if ((program.tasks || []).some(task => String(task.id) !== '1')) throw Error('Для VEX IQ используй одну начальную задачу.');
            const variables = new Map(), functions = new Map(), symbols = new Set();
            function declare(map, item) {
                if (!identifier(item.name) || map.has(item.id) || symbols.has(item.name)) throw Error('Недопустимое или повторяющееся имя «' + item.name + '».');
                map.set(item.id, item); symbols.add(item.name);
            }
            for (const v of program.variables || []) declare(variables, v);
            for (const f of program.functions || []) declare(functions, f);
            const py = w.py, end = py ? '' : ';';
            let count = 0, usesLists = false, serial = 0;
            const variable = (id, args) => {
                const v = args.get(id) || variables.get(id);
                if (!v) throw Error('Переменная не определена.');
                return v.name;
            };
            const listIndex = (list, index) => list + '[int(' + index + ') - 1]';
            function expression(e, args) {
                if (!e || ++count > 30000) throw Error('Слишком много блоков или пропущен параметр.');
                if (e.blockId) blockId = e.blockId;
                const sub = value => expression(value, args);
                switch (e.type) {
                case 'literal': return w.literal(e.value);
                case 'variable': return variable(e.id, args);
                case 'command': return w.command(e.id, e.args, sub);
                case 'procedure': {
                    const f = functions.get(e.id);
                    if (!f || e.args.length !== f.args.length) throw Error('Проверь параметры вызова функции.');
                    return f.name + '(' + e.args.map(sub).join(', ') + ')';
                }
                case 'not': return (py ? '(not ' : '(!') + sub(e.value) + ')';
                case 'binary': {
                    const a = sub(e.left), b = sub(e.right);
                    const op = {and: py ? 'and' : '&&', or: py ? 'or' : '||'}[e.op] || e.op;
                    if (!py && e.op === '%') return 'fmod(' + a + ', ' + b + ')';
                    if (!py && e.op === '**') return 'pow(' + a + ', ' + b + ')';
                    if (!['+','-','*','/','%','**','==','!=','<=','>=','<','>','and','or','&&','||'].includes(op)) throw Error('Недопустимый оператор.');
                    return '(' + a + ' ' + op + ' ' + b + ')';
                }
                case 'math': {
                    if (!['sin','cos','tan','asin','acos','atan','sqrt','floor','ceil','log','log10','exp'].includes(e.name)) throw Error('Недопустимая функция.');
                    return (py ? 'math.' : '') + e.name + '(' + sub(e.value) + ')';
                }
                case 'builtin': {
                    const name = (py ? {str:'str',int:'int',float:'float',abs:'abs',round:'round',bool:'bool',len:'len'}
                        : {int:'int',float:'double',abs:'fabs',round:'round',bool:'bool'})[e.name];
                    if (!name) throw Error('Преобразование ' + e.name + ' недоступно для этого языка.');
                    return name + '(' + e.args.map(sub).join(', ') + ')';
                }
                case 'list': usesLists = true; return (py ? '[' : 'std::vector<double>{') + e.items.map(sub).join(', ') + (py ? ']' : '}');
                case 'index': case 'listItem': return listIndex(sub(e.list), sub(e.index));
                case 'listLength': return py ? 'len(' + sub(e.list) + ')' : sub(e.list) + '.size()';
                case 'constant': {
                    const value = {pi:Math.PI,e:Math.E,sqrt2:Math.SQRT2,sqrt_half:Math.SQRT1_2,golden:(1+Math.sqrt(5))/2}[e.name];
                    return w.literal(value);
                }
                default: throw Error('Выражение «' + e.type + '» пока недоступно для VEX IQ.');
                }
            }
            function body(rows, level, args, loop) {
                const pad = '    '.repeat(level), sub = e => expression(e, args);
                const suite = (label, condition, children, nested = loop, closing = true) => {
                    const head = py ? label + (condition ? ' ' + condition : '') + ':' : label + (condition ? ' (' + condition + ')' : '') + ' {';
                    return pad + head + '\n' + body(children,level+1,args,nested) + (!py && closing ? pad + '}\n' : '');
                };
                if (!rows.length) return py ? pad + 'pass\n' : '';
                const line = code => pad + code + end + '\n';
                return rows.map(node => {
                    if (++count > 30000 || level > 100) throw Error('Слишком много или слишком глубоко вложены блоки.');
                    if (node.blockId) blockId = node.blockId;
                    switch (node.type) {
                    case 'command': case 'procedure': return line(sub(node));
                    case 'print': return line(w.print(sub(node.value), typeof node.value?.value === 'string'));
                    case 'expression': return line(sub(node.value));
                    case 'set': case 'change': return line(variable(node.id,args) + (node.type === 'change' ? ' += ' : ' = ') + sub(node.value));
                    case 'if': return suite('if',sub(node.condition),node.then || []) + (node.else?.length ? suite('else','',node.else) : '');
                    case 'repeat': {
                        const name = 'rm_repeat_' + (++serial), amount = sub(node.count);
                        return suite('for',py ? name + ' in range(int(' + amount + '))'
                            : 'int ' + name + ' = 0, ' + name + '_end = int(' + amount + '); ' + name + ' < ' + name + '_end; ++' + name, node.body, true);
                    }
                    case 'while': case 'until': case 'forever': {
                        const condition = node.type === 'forever' ? w.literal(true) : sub(node.condition);
                        const test = node.type !== 'until' ? condition : (py ? 'not (' : '!(') + condition + ')';
                        return suite('while', test, [...node.body, {type:'wait',value:{type:'literal',value:.001}}], true);
                    }
                    case 'wait': return line(w.wait('(' + sub(node.value || node.seconds) + ') * 1000'));
                    case 'waitUntil': return suite('while', (py ? 'not (' : '!(') + sub(node.condition) + ')', [{type:'wait',value:{type:'literal',value:.001}}], true);
                    case 'break': case 'continue':
                        if (!loop) throw Error('Этот блок должен быть внутри цикла.');
                        return line(node.type);
                    case 'returnValue': return line('return ' + sub(node.value));
                    case 'return':
                        return suite('if',sub(node.condition),node.value ? [{type:'returnValue',value:node.value}] : [{type:'raw',source:'return'+end}]);
                    case 'append': return line(sub(node.list) + (py ? '.append(' : '.push_back(') + sub(node.value) + ')');
                    case 'listSet': case 'listReplace': return line(listIndex(sub(node.list),sub(node.index)) + ' = ' + sub(node.value));
                    case 'listClear': return line(sub(node.list) + '.clear()');
                    case 'listDelete': {
                        const list = sub(node.list), index = sub(node.index);
                        return line(py ? 'del ' + listIndex(list,index) : list + '.erase(' + list + '.begin() + int(' + index + ') - 1)');
                    }
                    case 'listInsert': {
                        const list = sub(node.list), index = sub(node.index), value = sub(node.value);
                        return line(py ? list + '.insert(int(' + index + ') - 1, ' + value + ')'
                            : list + '.insert(' + list + '.begin() + int(' + index + ') - 1, ' + value + ')');
                    }
                    case 'raw': return String(node.source || '').split('\n').map(l => pad + l + '\n').join('');
                    default: throw Error('Блок «' + node.type + '» пока недоступен для VEX IQ.');
                    }
                }).join('');
            }
            const argsFor = f => {
                if (f.args.some(a => !identifier(a.name) || symbols.has(a.name)) || new Set(f.args.map(a=>a.name)).size !== f.args.length)
                    throw Error('Недопустимое имя параметра функции «' + f.name + '».');
                return f.args.map(a => py ? a.name : 'double ' + a.name).join(', ');
            };
            const declarations = [...variables.values()].map(v => {
                if (v.kind === 'list') {
                    usesLists = true;
                    return py ? v.name + ' = []' : 'std::vector<double> ' + v.name + ';';
                }
                const initial = v.initial ?? 0;
                const type = typeof initial === 'string' ? 'const char *' : typeof initial === 'boolean' ? 'bool ' : 'double ';
                return (py ? '' : type) + v.name + ' = ' + w.literal(initial) + end;
            }).join('\n');
            const global = py && variables.size ? '    global ' + [...variables.values()].map(v=>v.name).join(', ') + '\n' : '';
            const cppType = f => f.result || f.returnType && f.returnType !== 'Void' || f.returnsValue ? 'double' : 'void';
            const signatures = [...functions.values()].map(f => (py ? 'def ' : cppType(f) + ' ') + f.name + '(' + argsFor(f) + ')');
            const routines = [...functions.values()].map((f,i)=>{
                const args = new Map(f.args.map(a=>[a.id,a]));
                const tail = f.result ? [{type:'returnValue',value:f.result}] : [];
                return signatures[i] + (py ? ':\n' : ' {\n') + global + body([...f.body,...tail],1,args) + (py ? '\n' : '}\n');
            });
            const main = body(program.body || [],py ? 0 : 1,new Map());
            const extra = ['<vector>'].filter(()=>usesLists&&!py).map(x=>'#include '+x+'\n').join('');
            const prototypes = !py && signatures.length ? signatures.join(';\n') + ';\n\n' : '';
            const code = extra + w.header() + (declarations ? declarations + '\n\n' : '') + prototypes
                + routines.join('\n') + (py ? main.replace(/^pass\n$/,'') : 'int main() {\n' + main + '    return 0;\n}\n');
            return {code,source:code,errors:[],warnings:[],commands:[...w.used]};
        } catch (error) {
            return {code:'',errors:[{message:error.message,blockId}],warnings:[]};
        }
    }

    return {isVex, languageFor, identifier, catalogue, makeWriter, generate, smartPorts, hardware};
});
