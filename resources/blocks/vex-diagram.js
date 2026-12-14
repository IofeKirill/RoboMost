(function (root, factory) {
    const common = typeof module === 'object' && module.exports;
    const api = factory(
        common ? require('./vex-code.js') : root.RoboMostVexCode,
        common ? require('./ev3-diagram-expressions.js') : root.RoboMostDiagramExpressions);
    if (common) module.exports = api;
    else root.RoboMostVexDiagram = api;
})(globalThis, function (vex, expressions) {
    'use strict';
    function catalogue(controller, language) {
        const commands = vex.catalogue(controller, language).map(row => ({
            ...row,
            args: row.args.map(a => ({...a, default: /^\d+$/.test(a.default) && a.type === 'Port' ? Number(a.default) : a.default})),
            icon: row.icon || commandIcon(row)
        }));
        const categories = typeof module === 'object' && module.exports ? require('./vex-catalog.js').categories : globalThis.RoboMostVexData.categories;
        return {commands, categories, ports: Array.from({length:12},(_,i)=>String(i+1)),
            byId:Object.fromEntries(commands.map(c=>[c.id,c]))};
    }
    function commandIcon(row) {
        const action=row.id.split('.').at(-1);
        const actions={
            spin:'SetMotorSpeed',stop:'StopMotor',spinFor:'SetMotorEncoder',spinTo:'SetMotorEncoder',
            speed:'SetMotorSpeed',stopping:'SetMotorBrakeMode',position:'GetMotorEncoder',
            setPosition:'ResetMotorEncoder',resetPosition:'ResetMotorEncoder',velocity:'GetMotorSpeed',
            current:'GetMotorValue',temperature:'GetMotorValue',done:'WaitUntilMotorStop',timeout:'Wait',
            installed:'MotorConnected',turn:'TurnRobot',turnSpeed:'TurnRobot',drive:'SetMotorSync',
            distance:'GetDistance',detected:'GetDistance',hue:'GetColor',brightness:'GetLight',
            pressing:'TouchSensor',calibrate:'ResetGyro',calibrating:'ResetGyro',reset:'ResetGyro',
            resetHeading:'ResetGyro',heading:'GetGyro',rotation:'GetGyro',pumpOn:'PneumaticPump',
            pumpOff:'PneumaticStop',extend1:'PneumaticExtend',extend2:'PneumaticExtend',
            retract1:'PneumaticRetract',retract2:'PneumaticRetract',print:'PrintText',
            clear:'ScreenClear',next:'PrintText',cursor:'PrintText',line:'DrawLine',tone:'PlayTone',
            battery:'Battery',timer:'Timer',resetTimer:'ResetTimer',wait:'Wait'
        };
        if (row.device==='drive' && action==='distance') return 'SetMotorSyncEncoder';
        if (row.device==='controller') return action.startsWith('axis')?'ControllerAxis':'ControllerButton';
        if (row.device==='touchled' && ['on','off','brightness','color'].includes(action)) return 'LED';
        return actions[action] || 'GetSensorValue';
    }
    function generate(project, options, flow) {
        const {controller} = project;
        const errors = [], warnings = [], sourceMap = [];
        const graphs = [flow.graph(project.main, 'main', errors),
            ...(project.functions || []).map(def => flow.graph(def, 'function', errors))];
        if (project.tasks?.length) errors.push({message:'Для VEX IQ используй подпрограммы без отдельных задач.'});
        const functions = new Map(graphs.slice(1).map(graph=>[graph.id,graph.definition]));
        const w = vex.makeWriter(controller, project.codeLanguage, options.robot, (name,parameters) =>
            [...functions.values()].some(f=>f.name===name && f.parameters.length===parameters &&
                (!f.returnType || f.returnType==='Void')));
        const py = w.py, end = py ? '' : ';';
        const names = new Set();
        for (const fn of functions.values()) {
            const parameters = fn.parameters || [];
            if (!vex.identifier(fn.name) || names.has(fn.name) ||
                parameters.some(name=>!vex.identifier(name)) || new Set(parameters).size !== parameters.length)
                errors.push({message:'Проверь имя и параметры подпрограммы.',diagramId:fn.id});
            names.add(fn.name);
        }
        let current;
        const parse = value => expressions.parseExpression(String(value), {dottedCalls:true});
        function name(value) {
            if (!vex.identifier(value)) throw Error('Недопустимое имя переменной «'+value+'».');
            return value;
        }
        function expression(e) {
            switch(e.type) {
            case 'literal': return w.literal(e.value);
            case 'name': return name(e.name);
            case 'index': return expression(e.target)+'[int('+expression(e.index)+')]';
            case 'unary': return '('+(e.operator==='!' && py ? 'not ' : e.operator)+expression(e.value || e.operand)+')';
            case 'binary': {
                const op = py ? {'&&':'and','||':'or'}[e.operator] || e.operator : {and:'&&',or:'||'}[e.operator] || e.operator;
                const left = expression(e.left), right = expression(e.right);
                if (!py && e.operator === '%') return 'fmod('+left+', '+right+')';
                if (!py && e.operator === '**') return 'pow('+left+', '+right+')';
                return '('+left+' '+op+' '+right+')';
            }
            case 'call': {
                const args = e.args.map(expression);
                if (e.name.startsWith('vex.')) return w.command(e.name,e.args,expression);
                if (names.has(e.name)) return e.name+'('+args.join(', ')+')';
                const math = ['sin','cos','tan','sqrt','floor','ceil','pow','abs','round'];
                if (math.includes(e.name)) return (py && !['abs','round','pow'].includes(e.name) ? 'math.' : '')+(e.name==='abs'&&!py?'fabs':e.name)+'('+args.join(', ')+')';
                throw Error('Неизвестная функция «'+e.name+'».');
            }
            default: throw Error('Недопустимое выражение VEX IQ.');
            }
        }
        const read = value => expression(parse(value));
        const template = catalogue(controller,w.language);
        function commandArgs(fields, spec) {
            return (fields.args || []).map((value, i) => {
                if (value == null || String(value).trim() === '') return null;
                const arg = spec?.args?.[i];
                if (arg?.options || ['Callback','Symbol'].includes(arg?.type)) return {type:'literal',value:String(value)};
                if (arg?.type === 'Boolean' && /^(?:true|false)$/i.test(String(value)))
                    return {type:'literal',value:String(value).toLowerCase()==='true'};
                return parse(value);
            });
        }
        function compileGraph(graph) {
            const variables = new Map(), parameters = graph.definition.parameters || [];
            const nodes = [...graph.reachable].map(id=>graph.nodes.get(id));
            const counters = nodes.filter(n=>['repeat','for'].includes(n.kind));
            const countersById = new Map(counters.map((n,i)=>[n.id,'rm_loop'+i]));
            function assign(identifier, value, type = 'Number', op = '=') {
                const symbol = name(identifier);
                if (!parameters.includes(symbol) && !variables.has(symbol)) variables.set(symbol,type);
                return symbol+' '+op+' '+value;
            }
            function statements(node) {
                const f=node.fields;
                switch(node.kind) {
                case 'start': case 'merge': case 'endIf': return [];
                case 'comment': return String(f.text || '').split('\n').map(s=>(py?'# ':'// ')+s);
                case 'text':
                    if (f.mode==='native') return String(f.text || '').split('\n');
                    return expressions.parseText(f.text || '',{dottedCalls:true}).map(s=>{
                        if (s.type==='assignment') {
                            const value=expression(s.value);
                            return (s.target.type==='name' ? assign(s.target.name,value,typeof s.value.value==='string'?'String':'Number',s.operator)
                                : expression(s.target)+' '+s.operator+' '+value)+end;
                        }
                        if (s.type==='arrayDeclaration') {
                            const size=expression(s.size),items=s.items.map(expression).join(', ');
                            const symbol=name(s.name);
                            variables.set(symbol,'Array');
                            return py ? symbol+' = (['+items+'] + [0] * int('+size+'))[:int('+size+')]'
                                : symbol+' = std::vector<double>{'+items+'}; '+symbol+'.resize(int('+size+'));';
                        }
                        return expression(s.expression || s.value || s)+end;
                    });
                case 'command': {
                    const spec=template.byId[f.commandId];
                    const code=w.command(f.commandId,commandArgs(f,spec),expression);
                    if (f.result && spec?.returnType==='Void') throw Error('Команда не возвращает значение.');
                    return [(f.result ? assign(f.result,code,spec?.returnType) : code)+end];
                }
                case 'call': {
                    const fn=functions.get(f.functionId);
                    if(!fn || (f.args || []).length!==fn.parameters.length) throw Error('Проверь подпрограмму и её параметры.');
                    const code=fn.name+'('+(f.args || []).map(read).join(', ')+')';
                    return [(f.result ? assign(f.result,code,fn.returnType) : code)+end];
                }
                case 'timerReset': return [w.command('vex.resetTimer',[],expression)+end];
                case 'timerRead': return [assign(f.result,w.command('vex.timer',[],expression))+end];
                default: return [];
                }
            }
            const functionName=graph.kind==='main' ? (py ? 'rm_main' : 'main') : graph.definition.name;
            const returnType=graph.kind==='main'?'int':({Number:'double',Boolean:'bool',String:'const char *'})[graph.definition.returnType]||'void';
            const signature=(py?'def ':returnType+' ')+functionName+'('+parameters.map(s=>py?s:'double '+s).join(', ')+')';
            const index=id=>nodes.findIndex(n=>n.id===id);
            const state = (n, output) => index(graph.outgoing.get(n.id).get(output));
            const jump=(n,output)=>'rm_step = '+state(n,output)+end;
            const switchTest=(cond, body, alt)=>py ? ['if '+cond+':',...body.map(s=>'    '+s),...(alt.length?['else:',...alt.map(s=>'    '+s)]:[])]
                : ['if ('+cond+') {',...body.map(s=>'    '+s),...(alt.length?['} else {',...alt.map(s=>'    '+s)]:[]),'}'];
            const linear=nodes.every(n=>flow.outputs(n).length <= 1 && n.kind!=='waitUntil') &&
                nodes.at(-1)?.kind.match(/^(?:end|return)$/);
            const branchRows = [];
            for (const node of nodes) {
                current={diagramId:graph.id,nodeId:node.id};
                const f=node.fields, out=statements(node);
                if (node.kind==='end' || node.kind==='return') {
                    if (node.kind==='end' && graph.kind!=='main' && returnType!=='void') throw Error('Подпрограмма должна вернуть значение.');
                    const value=node.kind==='return' && String(f.value || '').trim() ? ' '+read(f.value) : graph.kind==='main'&&!py?' 0':'';
                    out.push('return'+value+end);
                } else if (node.kind==='if'||node.kind==='while') {
                    const condition=read(f.condition);
                    out.push(...switchTest(condition, [jump(node,node.kind==='if'?'yes':'body')],[jump(node,node.kind==='if'?'no':'exit')]));
                } else if (node.kind==='waitUntil') {
                    const condition=read(f.condition);
                    out.push(...switchTest(condition,[jump(node,'next')],[w.wait(1)+end]));
                } else if (node.kind==='repeat'||node.kind==='for') {
                    const key=countersById.get(node.id), variable=node.kind==='for'?name(f.variable || 'i'):key+'_index';
                    if (node.kind==='for'&&!parameters.includes(variable)) variables.set(variable,'Number');
                    const repeat=node.kind==='repeat', start=repeat?'0':read(f.start??0), limit=read(repeat?(f.count??1):(f.end??10));
                    const step=repeat?'1':read(f.step??1);
                    out.push(...switchTest(py?'not '+key+'_active':'!'+key+'_active',
                        [key+'_active = '+w.literal(true)+end,key+'_end = '+limit+end,key+'_step = '+step+end,variable+' = '+start+end],
                        [variable+' += '+key+'_step'+end]));
                    const and=py?' and ':' && ', or=py?' or ':' || ';
                    const condition=repeat?variable+' < '+key+'_end':'('+key+'_step > 0'+and+variable+' <= '+key+'_end)'+or+
                        '('+key+'_step < 0'+and+variable+' >= '+key+'_end)';
                    out.push(...switchTest(condition,[jump(node,'body')],[key+'_active = '+w.literal(false)+end,jump(node,'exit')]));
                } else if (node.kind==='switch') {
                    const value=read(f.value);
                    let choices=[jump(node,'default')];
                    for (let i=(f.cases || []).length-1;i>=0;i--)
                        choices=switchTest(value+' == '+read(f.cases[i]),[jump(node,'case:'+i)],choices);
                    out.push(...choices);
                } else if (['parallel','joinTasks'].includes(node.kind)) throw Error('Параллельные ветки VEX IQ пока недоступны.');
                else if (!linear) out.push(jump(node,'next'));
                branchRows.push({node,rows:out});
            }
            const out=[{text:signature+(py?':':' {')}];
            const emit=(level,text,node)=>out.push({text:'    '.repeat(level)+text,node,graph:graph.id});
            const typeName=type=>({String:'const char *',Boolean:'bool',Array:'std::vector<double>'})[type]||'double';
            for (const [v,type] of variables) {
                const initial=type==='String'?'""':type==='Boolean'?w.literal(false):'0';
                emit(1,(py?'':typeName(type)+' ')+v+(type==='Array'?(py?' = []':';'):' = '+initial+end));
            }
            if (linear) for (const branch of branchRows) for (const row of branch.rows) emit(1,row,branch.node.id);
            else {
                for (const node of counters) {
                    const key = countersById.get(node.id);
                    emit(1,(py?'':'bool ')+key+'_active = '+w.literal(false)+end);
                    for (const suffix of ['_index','_end','_step']) emit(1,(py?'':'double ')+key+suffix+' = 0'+end);
                }
                emit(1,(py?'':'int ')+'rm_step = 0'+end);
                emit(1,py?'while True:':'while (true) {');
                if (!py) emit(2,'switch (rm_step) {');
                for (const [i,branch] of branchRows.entries()) {
                    emit(py?2:3,py?(i?'elif ':'if ')+'rm_step == '+i+':':'case '+i+': {',branch.node.id);
                    for (const row of branch.rows) emit(py?3:4,row,branch.node.id);
                    if (!py) { emit(4,'break;'); emit(3,'}'); }
                }
                if (!py) {emit(3,'default: return'+(returnType==='void'?'':' {}')+';');emit(2,'}');emit(1,'}');}
            }
            if (!py) emit(0,'}');
            return {out, signature, arrays:[...variables.values()].includes('Array')};
        }
        let code='';
        try {
            if (!errors.length) {
                const routines=graphs.map(compileGraph);
                const rows = [...(!py && routines.some(r=>r.arrays)?['#include <vector>']:[]),w.header().trimEnd(),''];
                if (!py) rows.push(...routines.slice(1).map(r=>r.signature+';'),'');
                let line=rows.join('\n').split('\n').length+1;
                for (const routine of [...routines.slice(1),routines[0]]) {
                    for (const row of routine.out) {
                        if (row.node) sourceMap.push({line,nodeId:row.node,diagramId:row.graph});
                        rows.push(row.text);
                        line++;
                    }
                    rows.push('');
                    line++;
                }
                if (py) rows.push('rm_main()','');
                code=rows.join('\n');
            }
        } catch (error) {errors.push({...current,message:error.message});}
        const diagnostics=errors.map(e=>({...e,severity:'error'}));
        return {code,source:code,errors,warnings,sourceMap,diagnostics,firstDiagnostic:diagnostics[0],commands:[...w.used]};
    }
    return {catalogue,generate};
});
