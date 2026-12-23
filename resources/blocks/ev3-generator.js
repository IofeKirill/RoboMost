/* RoboMost Blocks -> readable, native C++17. No interpreter is shipped or used. */
(function (root, factory) {
    const common = typeof module === 'object' && module.exports;
    const api = factory(root, common ? require('./ev3-catalog.js') : root.RoboMostCatalog,
        common ? require('./ev3-blocks.js') : root.RoboMostBlocks);
    if (common) module.exports = api;
    root.RoboMostGenerator = api;
})(typeof globalThis !== 'undefined' ? globalThis : this, function (root, catalog, blocks) {
    'use strict';
    const reserved = new Set(('alignas alignof and and_eq asm atomic_cancel atomic_commit atomic_noexcept auto bitand bitor bool break case catch char char8_t char16_t char32_t class compl concept const consteval constexpr constinit const_cast continue co_await co_return co_yield decltype default delete do double dynamic_cast else enum explicit export extern false float for friend goto if inline int long mutable namespace new noexcept not not_eq nullptr operator or or_eq private protected public reflexpr register reinterpret_cast requires return short signed sizeof static static_assert static_cast struct switch synchronized template this thread_local throw true try typedef typeid typename union unsigned using virtual void volatile wchar_t while xor xor_eq main ev3_user_main std Task RGB HSV RawReflection GyroReading IRBeacon ScreenSize MotorPort SensorPort BrickButton LEDColor ColorID ColorSensorMode ScreenFont ScreenIcon SharedValue A B C D E F S1 S2 S3 S4 S5 S6 IN1 IN2 IN3 IN4 IN5 IN6 Up Enter Down Right Left Back Off Green Red Orange GreenFlash RedFlash OrangeFlash GreenPulse RedPulse OrangePulse NoColor Black Blue GreenColor Yellow RedColor White Brown NULL EOF RoboMost RoboMostProgram').split(' '));
    for (const command of catalog.commands) reserved.add(command.function);
    for (const name of ['task','startTask','stopTask','waitTask','taskRunning','taskHandle']) reserved.add(name);
    const cppGlobals=new Set(('time clock difftime mktime localtime gmtime asctime ctime timespec_get rand srand random srandom malloc calloc realloc free abort exit atexit at_quick_exit quick_exit getenv system bsearch qsort abs labs llabs div ldiv lldiv atof atoi atol atoll strtod strtof strtold strtol strtoll strtoul strtoull printf fprintf sprintf snprintf scanf fscanf sscanf puts putchar getchar gets fopen freopen fclose fflush fread fwrite fseek ftell rewind remove rename perror feof ferror clearerr stdin stdout stderr errno sin cos tan asin acos atan atan2 sinh cosh tanh asinh acosh atanh sqrt cbrt hypot pow exp exp2 expm1 log log2 log10 log1p fabs floor ceil trunc round lround llround remainder fmod copysign nan nextafter nexttoward fmin fmax fdim fma isfinite isinf isnan isnormal signbit fpclassify fenv_t fexcept_t FILE size_t clock_t time_t tm').split(' '));
    function identifier(name) {
        return typeof name === 'string' && /^[\p{L}][\p{L}\p{N}_]*$/u.test(name) &&
            name.normalize('NFKC') === name && !reserved.has(name) && !/^rm_|^task\d+$/.test(name);
    }
    function literal(value) {
        if (typeof value === 'boolean') return value ? 'true' : 'false';
        if (typeof value === 'number' && Number.isFinite(value)) {
            const text=String(value); return /[.eE]/.test(text) ? text : text+'.0';
        }
        if (typeof value === 'string') {
            return '"'+value.replace(/[\x00-\x1f\\"]/g,c=>({'\n':'\\n','\r':'\\r','\t':'\\t','\\':'\\\\','"':'\\"'}[c] || '\\'+c.charCodeAt(0).toString(8).padStart(3,'0'))) +'"';
        }
        throw Error('Недопустимое значение блока.');
    }
    function generate(input, options = {}) {
        const errors=[], warnings=[], diagnostics=[], used = new Set();
        let currentBlock;
        try {
            let program=input, temporary;
            if (input?.getTopBlocks) program=root.RoboBlocks.workspaceToProgram(input,options.controller||'EV3');
            else if (input?.workspace?.xml && !Array.isArray(input.body)) {
                if (!root.Blockly || !root.RoboBlocks) throw Error('Открой блочный проект в редакторе перед компиляцией.');
                temporary=new root.Blockly.Workspace();
                root.Blockly.Events.disable();
                try {
                    root.RoboBlocks.loadXml(root.Blockly.Xml.textToDom(input.workspace.xml),temporary);
                    program=root.RoboBlocks.workspaceToProgram(temporary,input.controller||options.controller||'EV3');
                } finally {
                    try { temporary.dispose(); } finally {root.Blockly.Events.enable();}
                }
            }
            if (!program || program.version!==1 || program.controller!=='EV3' || !Array.isArray(program.variables) || !Array.isArray(program.functions) || !Array.isArray(program.body))
                throw Error('Неверный формат программы EV3.');
            if (JSON.stringify(program).length>2000000) throw Error('Блочная программа больше 2 МБ.');
            const names=new Map(), funcs=new Map(), usedNames=new Set(), taskBodies=new Map(), taskRefs=new Set(), taskSymbols=new Map(), shared=new Map();
            const aliasNames=new Set(), motorAliases=normalAliases(options.motorAliases), sensorAliases=normalAliases(options.sensorAliases);
            for (const [name,port]of [...Object.entries(motorAliases),...Object.entries(sensorAliases)]) {
                if (!identifier(name) || !/^(?:[A-F]|S[1-6]|IN[1-6])$/.test(port) || aliasNames.has(name)) throw Error('Некорректное или повторяющееся имя порта: '+name);
                aliasNames.add(name); usedNames.add(name);
            }
            let serial=0, nodes=0;
            function declare(id,name,map) {
                if (typeof id!=='string' || !id || map.has(id) || !identifier(name) || usedNames.has(name))
                    throw Error('Недопустимое или повторяющееся имя: '+name);
                map.set(id,name);usedNames.add(name);
            }
            for(const value of program.variables)declare(value.id,value.name,names);
            for(const fn of program.functions)declare(fn.id,fn.name,funcs);
            for(const task of program.tasks || []) {
                const id=taskId(task.id);if(taskBodies.has(id))throw Error('Повторяется задача '+id);
                if(!Array.isArray(task.body))throw Error('Некорректное тело задачи '+id);
                taskBodies.set(id,task.body);
                if (task.name && task.name !== 'task'+id) {
                    if (!identifier(task.name) || usedNames.has(task.name)) throw Error('Недопустимое или повторяющееся имя задачи: '+task.name);
                    usedNames.add(task.name); taskSymbols.set(id,task.name);
                }
            }
            if(!taskBodies.has('1') || program.body.length)taskBodies.set('1',program.body);
            const taskSymbol = id => taskSymbols.get(taskId(id)) || 'task'+taskId(id);
            // Block names are not C++ declarations: retain their project labels
            // while avoiding global C-library names such as time and sqrt.
            const cppNameAliases=new Map();
            for (const map of [names,funcs,taskSymbols]) for(const [id,name] of map) if(cppGlobals.has(name)) {
                let replacement=name+'Value',n=2;
                while(usedNames.has(replacement))replacement=name+'Value'+n++;
                usedNames.add(replacement);map.set(id,replacement);cppNameAliases.set(name,replacement);
            }
            function namedTask(call) {
                const name=call.args?.[0]?.value, task=(program.tasks || []).find(task=>task.name===name);
                if (!task) throw Error('Нет определения задачи '+name+'. Выбери задачу из списка.');
                return taskId(task.id);
            }
            function scan(node,depth=0) {
                if(depth>100)throw Error('Слишком большая вложенность программы.');
                if(!node || typeof node!=='object')return;
                if(node.blockId)currentBlock=node.blockId;
                if(['taskRef','taskFunction','taskStart','taskStop','taskWait','taskRunning'].includes(node.type))taskRefs.add(taskId(node.id));
                if(node.type==='command' && ['startTask','stopTask','waitTask','taskRunning'].includes(node.id))taskRefs.add(namedTask(node));
                if(node.type==='command' && ['StartTask','StopTask','WaitTask','TaskRunning','TaskShouldStop'].includes(node.id))taskRefs.add('1');
                if(node.type==='command' && node.id==='SharedValue') {
                    const name=node.args?.[0]?.value;
                    if(!identifier(name))throw Error('У общего значения должно быть допустимое постоянное имя.');
                    shared.set(name,'rm_shared_'+name);
                }
                for(const value of Object.values(node)) if(value && typeof value==='object')
                    Array.isArray(value)?value.forEach(v=>scan(v,depth+1)):scan(value,depth+1);
            }
            scan(program);
            for(const id of taskRefs)if(!taskBodies.has(id))throw Error('Нет определения задачи '+id+'. Добавь блок начала этой задачи.');
            const parallel=taskBodies.size>1 || taskRefs.size>0;
            function visit(n,fn) {
                if(++nodes>20000)throw Error('Слишком много блоков.');
                if(!n || typeof n!=='object')throw Error('Не заполнено поле блока.');
                if(n.blockId)currentBlock=n.blockId;
                return fn();
            }
            const raw=(code,type='Value')=>({code,type});
            const number=e=>e.type==='Number'?e.code:'RoboMost::Number('+e.code+')';
            const boolean=e=>e.type==='Boolean'?e.code:'RoboMost::Boolean('+e.code+')';
            const text=e=>e.type==='String'?'std::string('+e.code+')':'RoboMost::Text('+e.code+')';
            const value=e=>e.type==='Value'?e.code:'RoboMost::Value('+e.code+')';
            function variable(id,ctx) {
                if(ctx?.args.has(id))return {code:ctx.args.get(id),parameter:true};
                if(!names.has(id))throw Error('Неизвестная переменная: '+id);
                return {code:names.get(id),parameter:false};
            }
            function readVariable(id,ctx) {const target=variable(id,ctx);return raw(target.code+(target.parameter?'':'.Get()'));}
            function assign(id,e,ctx,change=false) {
                const target=variable(id,ctx);
                return target.parameter ? target.code+' = '+(change?'RoboMost::Number('+target.code+') + '+number(e):e.code)+';' :
                    target.code+(change?'.Change(':'.Set(')+e.code+');';
            }
            function enumExpr(n) {
                const allowed=blocks.enums[n.enumType];
                if(!allowed)throw Error('Неизвестный тип переключателя: '+n.enumType);
                const field=String(n.value);
                const motorCount=program.controller==='SPIKE'?6:program.controller==='NXT'?3:4;
                const sensorCount=program.controller==='SPIKE'?6:4;
                const resolved=n.enumType==='MotorPort'?(motorAliases[field]||field):n.enumType==='SensorPort'?(sensorAliases[field]||field):field;
                if((n.enumType==='MotorPort'&&/^[A-F]$/.test(resolved)&&resolved.charCodeAt(0)-65>=motorCount)||
                   (n.enumType==='SensorPort'&&/^(?:S|IN)[1-6]$/.test(resolved)&&Number(resolved.match(/\d+/)[0])>sensorCount)||
                   (n.enumType==='BrickButton'&&(program.controller==='NXT'?['Up','Down'].includes(field):program.controller==='SPIKE'?!['Left','Right','Enter'].includes(field):false)))
                    throw Error('Этот порт или кнопка недоступны у '+program.controller+': '+field);
                if(allowed.some(o=>o[1]===field))return raw('::'+field,n.enumType==='ColorID'?'Number':n.enumType);
                const aliases=n.enumType==='MotorPort'?motorAliases:n.enumType==='SensorPort'?sensorAliases:{};
                if(Object.prototype.hasOwnProperty.call(aliases,field))return raw('::'+field,n.enumType);
                throw Error('Неизвестный порт или значение переключателя: '+field);
            }
            function convert(e,type) {
                if(type==='Number'||type==='Any')return type==='Number'?number(e):e.code;
                if(type==='Boolean')return boolean(e);
                if(type==='String'||type==='Identifier')return text(e);
                if(e.type===type)return e.code;
                const struct={RGB:'RGBValue',HSV:'HSVValue',RawReflection:'ReflectionValue',GyroReading:'GyroValue',IRBeacon:'BeaconValue',ScreenSize:'ScreenSizeValue',Task:'TaskValue'};
                if(struct[type])return 'RoboMost::'+struct[type]+'('+e.code+')';
                if(type==='MotorPort')return 'RoboMost::MotorPortValue('+number(e)+')';
                if(type==='SensorPort')return 'RoboMost::SensorPortValue('+number(e)+')';
                const range={ColorSensorMode:[0,4],ScreenFont:[0,3],ScreenIcon:[0,11],LEDColor:[0,9],BrickButton:[1,63]};
                if(range[type])return 'RoboMost::EnumValue<'+type+'>('+number(e)+', '+range[type].join(', ')+')';
                throw Error('Неизвестный тип параметра '+type);
            }
            function duration(n,ctx) {
                if(n.type==='literal' && typeof n.value==='number' && Number.isFinite(n.value) && n.value>=0 && n.value<=2147483647/1000)
                    return String(Math.round(n.value*1000));
                return 'RoboMost::Milliseconds('+number(expr(n,ctx))+')';
            }
            function call(n,ctx) {
                const command=catalog.byId[n.id==='WaitSeconds'?'Wait':n.id];
                if(!command)throw Error('Команда LEGO недоступна: '+n.id);
                if(!blocks.available(command,program.controller))throw Error('Команда недоступна у NXT: '+n.id);
                if(!Array.isArray(n.args)||n.args.length!==command.args.length)throw Error('Проверь параметры: '+command.title);
                used.add(command.id);
                if(command.id==='task')throw Error('Объявление задачи задаётся блоком начала задачи с именем.');
                if(['startTask','stopTask','waitTask','taskRunning'].includes(command.id)) {
                    const id=namedTask(n);
                    return raw(command.id+'('+taskSymbol(id)+')',command.returnType);
                }
                if(command.id==='SharedValue') {
                    const name=n.args[0].value;
                    if(!shared.has(name))throw Error('Некорректное имя общего значения.');
                    return raw(shared.get(name)+'.Set('+number(expr(n.args[1],ctx))+')','Void');
                }
                if(command.id==='std::mt19937')return raw('RoboMost::RandomSeed('+number(expr(n.args[0],ctx))+')','Void');
                const args=command.args.flatMap((arg,i)=>{
                    const item=n.args[i];
                    if (arg.motorPorts && item?.type==='enum' && item.enumType==='MotorPort') {
                        const ports=catalog.parseMotorPorts(item.value);
                        if (!ports) throw Error('Укажи от одного до четырёх разных портов через запятую, например B, C.');
                        const resolved=ports.map(port=>motorAliases[port]||port);
                        if (!resolved.every(port=>/^[A-D]$/.test(port))) throw Error('В списке допустимы только моторные порты A–D и их имена.');
                        if (new Set(resolved).size!==ports.length) throw Error('Укажи разные моторные порты.');
                        if (ports.length>1) return ports;
                        return enumExpr({...item,value:ports[0]}).code;
                    }
                    if(arg.unit==='seconds')return duration(item,ctx);
                    const e=expr(item,ctx);
                    if(arg.type==='Function') {
                        if(e.type!=='Function')throw Error('Выбери задачу для запуска.');return e.code;
                    }
                    if(command.id==='Watch'&&arg.name==='value')return text(e);
                    let result=convert(e,arg.type);
                    if(arg.type==='Number' && /^(?:x|y|x1|y1|x2|y2|line|width|height|radius|pixels|size|channel|index|volume|frequency|mask|minutes)$/.test(arg.name))
                        result='RoboMost::Integer('+result+')';
                    return result;
                });
                return raw(command.function+'('+args.join(', ')+')',command.returnType);
            }
            function expr(n,ctx) {
                return visit(n,()=>{
                    switch(n.type) {
                    case 'literal':
                        if(n.hex) {
                            if(!Number.isInteger(n.value)||n.value<0||n.value>0xffffff)throw Error('Некорректный цвет RGB.');
                            return raw('0x'+n.value.toString(16).toUpperCase(),'Number');
                        }
                        return raw(literal(n.value),typeof n.value==='boolean'?'Boolean':typeof n.value==='number'?'Number':'String');
                    case 'enum':return enumExpr(n);
                    case 'variable':return readVariable(n.id,ctx);
                    case 'rgb': {
                        if(!Array.isArray(n.channels)||n.channels.length!==4)throw Error('RGB должен содержать четыре канала.');
                        return raw('RGB{'+n.channels.map(c=>'RoboMost::Integer('+number(expr(c,ctx))+')').join(', ')+'}','RGB');
                    }
                    case 'component': {
                        const fields={RGB:{red:'Number',green:'Number',blue:'Number',background:'Number'},HSV:{hue:'Number',saturation:'Number',value:'Number'},RawReflection:{light:'Number',background:'Number'},GyroReading:{angle:'Number',rate:'Number'},IRBeacon:{heading:'Number',distance:'Number',detected:'Boolean'},ScreenSize:{width:'Number',height:'Number'}};
                        const type=fields[n.structType]?.[n.property];if(!type)throw Error('Неизвестный канал показаний датчика.');
                        const source=expr(n.value,ctx);return raw('('+convert(source,n.structType)+').'+n.property,type);
                    }
                    case 'list':
                        if(!Array.isArray(n.items))throw Error('Некорректный список.');
                        return raw('RoboMost::Value::MakeList({'+n.items.map(x=>expr(x,ctx).code).join(', ')+'})');
                    case 'binary': {
                        const a=expr(n.left,ctx),b=expr(n.right,ctx);
                        if(['+','-','*','/'].includes(n.op))return raw('('+number(a)+' '+n.op+' '+number(b)+')','Number');
                        if(n.op==='%')return raw('RoboMost::Modulo('+number(a)+', '+number(b)+')','Number');
                        if(n.op==='**')return raw('std::pow('+number(a)+', '+number(b)+')','Number');
                        if(['<','<=','>','>=','==','!='].includes(n.op))return raw('(RoboMost::Compare('+a.code+', '+b.code+') '+n.op+' 0)','Boolean');
                        if(n.op==='and'||n.op==='or')return raw('('+boolean(a)+(n.op==='and'?' && ':' || ')+boolean(b)+')','Boolean');
                        if(n.op==='in')return raw('RoboMost::Contains('+b.code+', '+a.code+')','Boolean');
                        throw Error('Неизвестный оператор.');
                    }
                    case 'not':return raw('(!'+boolean(expr(n.value,ctx))+')','Boolean');
                    case 'command':return call(n,ctx);
                    case 'procedure': {
                        const f=program.functions.find(f=>f.id===n.id);
                        if(!f||!Array.isArray(n.args)||n.args.length!==f.args.length)throw Error('Неизвестный Мой блок или неверные аргументы.');
                        return raw(funcs.get(n.id)+'('+n.args.map(x=>expr(x,ctx).code).join(', ')+')');
                    }
                    case 'builtin': {
                        if(!Array.isArray(n.args)||n.args.length!==1)throw Error('Проверь параметр преобразования.');
                        const arg=expr(n.args[0],ctx);
                        if(n.name==='str')return raw(text(arg),'String');
                        if(n.name==='bool')return raw(boolean(arg),'Boolean');
                        if(n.name==='float')return raw(number(arg),'Number');
                        if(n.name==='int')return raw('::trunc('+number(arg)+')','Number');
                        if(n.name==='abs')return raw('std::fabs('+number(arg)+')','Number');
                        if(n.name==='round')return raw('RoboMost::Round('+number(arg)+')','Number');
                        if(n.name==='sgn')return raw('Sign('+number(arg)+')','Number');
                        if(n.name==='len')return raw('RoboMost::Length('+arg.code+')','Number');
                        if(n.name==='sum')return raw('RoboMost::ListSum('+arg.code+')','Number');
                        if(n.name==='min'||n.name==='max')return raw('RoboMost::ListMinimum('+arg.code+', '+(n.name==='max'?'true':'false')+')');
                        if(n.name==='sorted')return raw('RoboMost::ListSorted('+arg.code+')');
                        if(n.name==='list')return raw('RoboMost::ListCopy('+arg.code+')');
                        throw Error('Неизвестная функция преобразования: '+n.name);
                    }
                    case 'math': {
                        const allowed=['sqrt','sin','cos','tan','asin','acos','atan','log','log10','exp','floor','ceil'];
                        if(!allowed.includes(n.name))throw Error('Неизвестная математическая функция.');
                        const a=number(expr(n.value,ctx));
                        if(['sin','cos','tan'].includes(n.name))return raw('std::'+n.name+'(DegreesToRadians('+a+'))','Number');
                        if(['asin','acos','atan'].includes(n.name))return raw('RadiansToDegrees(std::'+n.name+'('+a+'))','Number');
                        return raw('std::'+n.name+'('+a+')','Number');
                    }
                    case 'constant': {
                        const constants={pi:'3.14159265358979323846',e:'2.71828182845904523536',inf:'std::numeric_limits<double>::infinity()',sqrt2:'std::sqrt(2.0)',sqrt_half:'std::sqrt(0.5)',golden:'((1.0 + std::sqrt(5.0)) / 2.0)'};
                        if(!Object.prototype.hasOwnProperty.call(constants,n.name))throw Error('Неизвестная математическая константа.');
                        return raw(constants[n.name],'Number');
                    }
                    case 'random':return raw('RoboMost::Random('+number(expr(n.low,ctx))+', '+number(expr(n.high,ctx))+')','Number');
                    case 'join':
                        if(!Array.isArray(n.items))throw Error('Некорректное соединение текста.');
                        return raw('RoboMost::Join({'+n.items.map(x=>expr(x,ctx).code).join(', ')+'})','String');
                    case 'index': {
                        const target=expr(n.list,ctx),index=expr(n.index,ctx);
                        return raw('RoboMost::'+(target.type==='String'?'Letter':'ListItem')+'('+target.code+', '+(target.type==='String'?number(index):index.code)+')');
                    }
                    case 'listItem':return raw('RoboMost::ListItem('+expr(n.list,ctx).code+', '+expr(n.index,ctx).code+')');
                    case 'listIndex':return raw('RoboMost::ListFind('+expr(n.list,ctx).code+', '+expr(n.value,ctx).code+')','Number');
                    case 'listRepeat':return raw('RoboMost::ListRepeat('+expr(n.value,ctx).code+', '+number(expr(n.count,ctx))+')');
                    case 'taskRef':return raw('taskHandle('+taskSymbol(n.id)+')','Task');
                    case 'taskFunction':return raw(taskSymbol(n.id),'Function');
                    case 'taskRunning':return raw('taskRunning('+taskSymbol(n.id)+')','Boolean');
                    case 'sharedGet':
                        if(!shared.has(n.name))throw Error('Неизвестное общее значение: '+n.name);
                        return raw(shared.get(n.name)+'.Get()','Number');
                    default:throw Error('Неизвестное выражение: '+n.type);
                    }
                });
            }
            function motorSpeedPair(first, second, ctx, indent) {
                const speedBlock = block => block?.type === 'command' && block.id === 'SetMotorSpeed' &&
                    block.args?.length === 2 && block.args[0]?.type === 'enum' &&
                    block.args[0].enumType === 'MotorPort' &&
                    ['literal', 'variable'].includes(block.args[1]?.type);
                if (!speedBlock(first) || !speedBlock(second)) return '';
                const firstPorts = catalog.parseMotorPorts(first.args[0].value);
                const secondPorts = catalog.parseMotorPorts(second.args[0].value);
                if (firstPorts?.length !== 1 || secondPorts?.length !== 1) return '';
                const firstPort = motorAliases[firstPorts[0]] || firstPorts[0];
                const secondPort = motorAliases[secondPorts[0]] || secondPorts[0];
                if (firstPort === secondPort || !/^[A-D]$/.test(firstPort) || !/^[A-D]$/.test(secondPort)) return '';
                const firstSpeed = number(expr(first.args[1], ctx));
                const secondSpeed = visit(second, () => number(expr(second.args[1], ctx)));
                used.add('SetMotorSpeed');
                // Both targets reach the 2D model together, before its next physics step.
                return indent + '{\n' +
                    indent + '    const double rm_firstSpeed = ' + firstSpeed + ';\n' +
                    indent + '    const double rm_secondSpeed = ' + secondSpeed + ';\n' +
                    indent + '    ::SetMotorSpeedPair(::' + firstPorts[0] + ', rm_firstSpeed, ::' + secondPorts[0] + ', rm_secondSpeed);\n' +
                    indent + '}\n';
            }
            function body(rows,depth,ctx,loop=0) {
                if(!Array.isArray(rows))throw Error('Некорректное тело блока.');
                if(depth>80)throw Error('Слишком большая вложенность блоков.');
                const p='    '.repeat(depth);
                let pairedIndex = -1;
                return rows.map((n,index)=>index === pairedIndex ? '' : visit(n,()=>{
                    const pair = motorSpeedPair(n, rows[index + 1], ctx, p);
                    if (pair) {
                        pairedIndex = index + 1;
                        return pair;
                    }
                    const expression=x=>expr(x,ctx),num=x=>number(expression(x)),test=x=>boolean(expression(x));
                    const nested=r=>body(r,depth+1,ctx,loop),inLoop=r=>body(r,depth+1,ctx,loop+1);
                    switch(n.type) {
                    case 'set':case 'change':return p+assign(n.id,expression(n.value),ctx,n.type==='change')+'\n';
                    case 'command':case 'procedure':return p+expression(n).code+';\n';
                    case 'print':return p+'ScreenTextLine(0, '+text(expression(n.value))+');\n';
                    case 'if':return p+'if ('+test(n.condition)+') {\n'+nested(n.then)+p+'}'+(n.else!==undefined?' else {\n'+nested(n.else)+p+'}':'')+'\n';
                    case 'repeat': {
                        const id=serial++;return p+'for (double rm_repeat'+id+' = 0, rm_count'+id+' = std::max(0.0, ::trunc('+num(n.count)+')); rm_repeat'+id+' < rm_count'+id+'; ++rm_repeat'+id+') {\n'+inLoop(n.body)+p+'    Wait(0);\n'+p+'}\n';
                    }
                    case 'for': {
                        const id=serial++,from=num(n.from),to=num(n.to),step=num(n.step);
                        return p+'{\n'+p+'    const double rm_from'+id+' = '+from+', rm_to'+id+' = '+to+', rm_step'+id+' = std::fabs('+step+');\n'+p+'    if (!std::isfinite(rm_from'+id+') || !std::isfinite(rm_to'+id+') || !std::isfinite(rm_step'+id+') || rm_step'+id+' == 0) throw std::invalid_argument("Некорректные границы или шаг цикла");\n'+p+'    for (double rm_i'+id+' = rm_from'+id+'; rm_from'+id+' <= rm_to'+id+' ? rm_i'+id+' <= rm_to'+id+' : rm_i'+id+' >= rm_to'+id+'; rm_i'+id+' += rm_from'+id+' <= rm_to'+id+' ? rm_step'+id+' : -rm_step'+id+') {\n'+p+'        '+assign(n.id,raw('rm_i'+id,'Number'),ctx)+'\n'+body(n.body,depth+2,ctx,loop+1)+p+'        Wait(0);\n'+p+'    }\n'+p+'}\n';
                    }
                    case 'foreach': {
                        const id=serial++;return p+'for (const auto &rm_item'+id+' : RoboMost::Value('+expression(n.list).code+').AsList()->Snapshot()) {\n'+p+'    '+assign(n.id,raw('rm_item'+id),ctx)+'\n'+inLoop(n.body)+p+'    Wait(0);\n'+p+'}\n';
                    }
                    case 'while':case 'until':return p+'while ('+(n.type==='until'?'!(':'')+test(n.condition)+(n.type==='until'?')':'')+') {\n'+inLoop(n.body)+p+'    Wait(0);\n'+p+'}\n';
                    case 'forever':return p+'while (true) {\n'+inLoop(n.body)+p+'    Wait(0);\n'+p+'}\n';
                    case 'waitUntil':return p+'while (!('+test(n.condition)+')) Wait(1);\n';
                    case 'append':return p+'RoboMost::ListAppend('+expression(n.list).code+', '+expression(n.value).code+');\n';
                    case 'setIndex':case 'listReplace':return p+'RoboMost::ListReplace('+expression(n.list).code+', '+expression(n.index).code+', '+expression(n.value).code+');\n';
                    case 'listClear':return p+'RoboMost::ListClear('+expression(n.list).code+');\n';
                    case 'listDelete':return p+'RoboMost::ListDelete('+expression(n.list).code+', '+expression(n.index).code+');\n';
                    case 'listInsert':return p+'RoboMost::ListInsert('+expression(n.list).code+', '+expression(n.index).code+', '+expression(n.value).code+');\n';
                    case 'raw':
                        if(typeof n.source!=='string'||n.source.length>20000)throw Error('Некорректный блок C++.');
                        return remapRaw(n.source,cppNameAliases,taskSymbol).split('\n').map(line=>p+line).join('\n')+'\n';
                    case 'break':case 'continue':
                        if(!loop)throw Error('Прерывание доступно только внутри цикла.');
                        return (n.type==='continue'?p+'Wait(0);\n':'')+p+n.type+';\n';
                    case 'returnValue':
                        if(!ctx || ctx.isEntry)throw Error('Возврат значения доступен внутри Моего блока.');
                        return p+'return '+expression(n.value).code+';\n';
                    case 'return':
                        if(!ctx || ctx.isEntry)throw Error('Возврат доступен внутри Моего блока.');
                        return p+'if ('+test(n.condition)+') return '+(n.value?expression(n.value).code:'RoboMost::Value()')+';\n';
                    case 'taskStart':return p+'startTask('+taskSymbol(n.id)+');\n';
                    case 'taskStop':return p+'stopTask('+taskSymbol(n.id)+');\n';
                    case 'taskWait':return p+'waitTask('+taskSymbol(n.id)+');\n';
                    case 'sharedSet':
                        if(!shared.has(n.name))throw Error('Неизвестное общее значение: '+n.name);
                        return p+shared.get(n.name)+'.Set('+num(n.value)+');\n';
                    default:throw Error('Неизвестный блок: '+n.type);
                    }
                })).join('');
            }
            const prototypes=program.functions.map(f=>{
                if(!Array.isArray(f.args)||!Array.isArray(f.body))throw Error('Некорректное определение Моего блока.');
                const argNames=new Set(), argIds=new Set();
                for(const arg of f.args) {
                    if(typeof arg.id!=='string'||!identifier(arg.name)||argNames.has(arg.name)||argIds.has(arg.id)||usedNames.has(arg.name))throw Error('Недопустимое или занятое имя параметра: '+arg.name);
                    argNames.add(arg.name); argIds.add(arg.id);
                }
                return 'RoboMost::Value '+funcs.get(f.id)+'('+f.args.map(a=>'RoboMost::Value '+a.name).join(', ')+');\n';
            }).join('');
            const definitions=program.functions.map(f=>{
                const ctx={args:new Map(f.args.map(a=>[a.id,a.name]))};
                let source=body(f.body,1,ctx);
                if(f.result)source+='    return '+expr(f.result,ctx).code+';\n';
                source+='    return RoboMost::Value();\n';
                return 'RoboMost::Value '+funcs.get(f.id)+'('+f.args.map(a=>'RoboMost::Value '+a.name).join(', ')+') {\n'+source+'}\n\n';
            }).join('');
            const globals=program.variables.map(v=>{
                const init=v.kind==='list'?'RoboMost::Value::MakeList()':literal(v.initial??0);
                return 'RoboMost::Variable '+names.get(v.id)+'{'+init+'};\n';
            }).join('')+[...shared].map(([,cpp])=>'SharedValue<double> '+cpp+'{0};\n').join('');
            let taskCode='', main;
            if(parallel) {
                taskCode=[...taskBodies].map(([id,rows])=>'task '+taskSymbol(id)+'() {\n'+body(rows,1,{args:new Map(),isEntry:true})+'}\n\n').join('');
                const symbols=[...taskBodies.keys()].map(taskSymbol);
                main='int main() {\n    startTask({'+symbols.join(', ')+'});\n'+symbols.map(name=>'    waitTask('+name+');\n').join('')+'    return 0;\n}\n';
            } else main='int main() {\n'+body(taskBodies.get('1'),1,{args:new Map(),isEntry:true})+'    return 0;\n}\n';
            const aliases=Object.entries(motorAliases).map(([n,p])=>'inline constexpr MotorPort '+n+' = '+p+';\n').join('')+
                Object.entries(sensorAliases).map(([n,p])=>'inline constexpr SensorPort '+n+' = '+p+';\n').join('');
            const aliasCode=options.programPorts
                ? '// <EV3-STUDIO-PORTS>\n// RoboMost: program ports\n#ifndef EV3_STUDIO_PORT_DECLARATIONS\n#define EV3_STUDIO_PORT_DECLARATIONS\n'+aliases+'#endif\n// </EV3-STUDIO-PORTS>\n\n'
                : aliases?'#ifndef EV3_STUDIO_PORT_DECLARATIONS\n#define EV3_STUDIO_PORT_DECLARATIONS\n'+aliases+'#endif\n\n':'';
            // Every generated source includes exactly the same API as a text project.
            const generatedBody=globals+(globals?'\n':'')+prototypes+(prototypes?'\n':'')+definitions+taskCode+main;
            const code='#include "ev3.h"\n'+(generatedBody.includes('RoboMost::')?'#include "blocks_runtime.h"\n':'')+'\n'+aliasCode+generatedBody;
            return {code,source:code,errors,warnings,diagnostics,commands:[...used],unsupported:[],raw:JSON.stringify(program).includes('"type":"raw"')};
        } catch(error) {
            const message=error instanceof Error?error.message:String(error);
            errors.push(message);diagnostics.push({blockId:error?.blockId||currentBlock||null,message,severity:'error'});
            return {code:'',source:'',errors,warnings,diagnostics,commands:[...used],unsupported:[],raw:false};
        }
    }
    // Only C++ tokens are renamed. Text, comments and qualified system calls
    // such as ::time(nullptr) keep their exact meaning in old raw blocks.
    function remapRaw(source, names, taskSymbol) {
        let result='',i=0,previous='';
        while(i<source.length) {
            if(source.startsWith('//',i)) {let end=source.indexOf('\n',i);if(end<0)end=source.length;result+=source.slice(i,end);i=end;continue;}
            if(source.startsWith('/*',i)) {let end=source.indexOf('*/',i+2);end=end<0?source.length:end+2;result+=source.slice(i,end);i=end;continue;}
            const raw=source.slice(i).match(/^(?:u8|u|U|L)?R"([^ ()\\\t\r\n]{0,16})\(/);
            if(raw) {const close=')'+raw[1]+'"',at=source.indexOf(close,i+raw[0].length),end=at<0?source.length:at+close.length;result+=source.slice(i,end);i=end;previous='literal';continue;}
            const quoted=source.slice(i).match(/^(?:u8|u|U|L)?["']/);
            if(quoted) {const quote=quoted[0].slice(-1),start=i;i+=quoted[0].length;while(i<source.length){if(source[i]==='\\'){i=Math.min(i+2,source.length);continue;}if(source[i++]===quote)break;}result+=source.slice(start,i);previous='literal';continue;}
            const word=source.slice(i).match(/^[\p{L}_][\p{L}\p{N}_]*/u);
            if(word) {
                const name=word[0],qualified=['.','->','::'].includes(previous);
                const legacy=!qualified&&source.slice(i).match(/^rm_task([1-9]|1[0-6])\s*\.\s*Get\s*\(\s*\)/);
                if(legacy) {result+='taskHandle('+taskSymbol(legacy[1])+')';i+=legacy[0].length;previous=')';continue;}
                result+=!qualified&&names.has(name)?names.get(name):name;i+=name.length;previous=name;continue;
            }
            const pair=source.slice(i,i+2);
            if(pair==='::'||pair==='->'){result+=pair;i+=2;previous=pair;continue;}
            const ch=source[i++];result+=ch;if(!/\s/.test(ch))previous=ch;
        }
        return result;
    }
    function taskId(value) {
        const id=String(value);if(!/^(?:[1-9]|1[0-6])$/.test(id))throw Error('Номер задачи должен быть от 1 до 16.');return id;
    }
    function normalAliases(value) {
        if(!value)return {};
        if(Array.isArray(value))return Object.fromEntries(value.map(x=>[x.name||x.alias,x.port]));
        if(typeof value!=='object')throw Error('Некорректные имена портов.');
        return {...value};
    }
    return {generate,identifier,literal,taskId};
});
