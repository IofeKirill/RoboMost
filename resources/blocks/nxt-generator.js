/* Scratch AST -> genuine NXC source. Runtime translation belongs to NXCCompiler;
 * exported code contains NXC tasks, typed variables and firmware API calls. */
(function(root,factory){const api=factory(root,typeof module==='object'&&module.exports?require('./nxt-catalog.js'):root.NXT_CATALOG);if(typeof module==='object'&&module.exports)module.exports=api;root.NXTGenerator=api;})(typeof globalThis!=='undefined'?globalThis:this,function(root,catalog){
'use strict';
const reserved=new Set(('task main int short long float byte char string bool void unsigned signed mutex const if else while until repeat for do switch case default break continue return struct typedef inline true false start stop asm NXCDefs rm_nxc_').split(' '));
for(const c of catalog.commands)reserved.add(c.name);
for(const values of Object.values(catalog.enums))for(const [,v]of values)reserved.add(v);
function identifier(name){return typeof name==='string'&&/^[A-Za-z_][A-Za-z_0-9]*$/.test(name)&&!reserved.has(name)&&!/^rm_nxc_/.test(name);}
function literal(value){if(typeof value==='boolean')return value?'true':'false';if(typeof value==='number'&&Number.isFinite(value))return String(value);if(typeof value==='string')return JSON.stringify(value).replace(/\\u0000/g,'');throw Error('Недопустимая константа NXC.');}
function taskId(value){const id=String(value);if(!/^(?:[1-9]|1[0-6])$/.test(id))throw Error('Номер задачи должен быть от 1 до 16.');return id;}
function generate(input,options={}){
 const errors=[],warnings=[],diagnostics=[],used=new Set();let currentBlock=null;
 try{
  let program=input;if(input?.getTopBlocks){const convert=root.NXTBlocks?.workspaceToProgram||root.RoboBlocks?.workspaceToProgram;if(!convert)throw Error('Редактор NXT ещё не готов.');program=convert(input,'NXT');}
  if(!program||program.version!==1||program.controller!=='NXT'||!Array.isArray(program.variables)||!Array.isArray(program.functions)||!Array.isArray(program.body))throw Error('Неверный формат блочной программы NXT.');
  if(JSON.stringify(program).length>2000000)throw Error('Программа NXT больше 2 МБ.');
  let serial=0,nodes=0;const names=new Map(),funcs=new Map(),types=new Map(),listTypes=new Map(),usedNames=new Set(),taskBodies=new Map(),taskSymbols=new Map(),functionReturns=new Map(),argTypes=new Map(),helpers=new Set();
  const aliases={};
  function aliasesFrom(value,kind){if(Array.isArray(value))value=Object.fromEntries(value.map(x=>[x.name||x.alias,x.port]));for(const [name,raw]of Object.entries(value||{})){
   const port=kind==='motor'?({A:'OUT_A',B:'OUT_B',C:'OUT_C'}[raw]||raw):({S1:'IN_1',S2:'IN_2',S3:'IN_3',S4:'IN_4',IN1:'IN_1',IN2:'IN_2',IN3:'IN_3',IN4:'IN_4'}[raw]||raw);
   if(!identifier(name)||usedNames.has(name)||!(kind==='motor'?/^OUT_[ABC]$/:/^IN_[1-4]$/).test(port))throw Error('Недопустимое или повторяющееся имя порта NXT: '+name);
   aliases[name]={port,type:kind==='motor'?'OutputPort':'InputPort'};usedNames.add(name);
  }}
  aliasesFrom(options.motorAliases,'motor');aliasesFrom(options.sensorAliases,'sensor');for(const [name,port] of Object.entries(options.aliases||{}))if(!aliases[name])aliasesFrom({[name]:port},/^OUT_/.test(port)?'motor':'sensor');
  function declare(id,name,map){if(typeof id!=='string'||!id||map.has(id)||!identifier(name)||usedNames.has(name))throw Error('Недопустимое или повторяющееся имя NXC: '+name);map.set(id,name);usedNames.add(name);}
  for(const v of program.variables){declare(v.id,v.name,names);types.set(v.id,v.kind==='list'?'List':typeof v.initial==='string'?'String':'Number');}
  for(const f of program.functions)declare(f.id,f.name,funcs);
  for(const t of program.tasks||[]){const id=taskId(t.id);if(taskBodies.has(id)||!Array.isArray(t.body))throw Error('Некорректное или повторяющееся определение задачи '+id);taskBodies.set(id,t.body);if(t.name&&t.name!=='task'+id){if(!identifier(t.name)||usedNames.has(t.name))throw Error('Недопустимое или повторяющееся имя задачи NXC: '+t.name);usedNames.add(t.name);if(id!=='1')taskSymbols.set(id,t.name);}}
  if(!taskBodies.has('1')||program.body.length)taskBodies.set('1',program.body);
  const taskSymbol=id=>taskId(id)==='1'?'main':taskSymbols.get(taskId(id))||'rm_nxc_task'+taskId(id);
  let taskState=false;
  function walk(node,visitor,depth=0){if(depth>100)throw Error('Слишком большая вложенность программы NXT.');if(!node||typeof node!=='object')return;visitor(node);for(const x of Object.values(node))if(x&&typeof x==='object')Array.isArray(x)?x.forEach(y=>walk(y,visitor,depth+1)):walk(x,visitor,depth+1);}
  function inferred(node){if(!node)return 'Number';if(node.type==='literal')return typeof node.value==='string'?'String':typeof node.value==='boolean'?'Boolean':'Number';if(node.type==='join'||(node.type==='builtin'&&node.name==='str'))return 'String';if(node.type==='variable')return types.get(node.id)||argTypes.get(node.id)||'Number';if(node.type==='procedure')return functionReturns.get(node.id)||'Number';if(node.type==='command')return catalog.byId[node.id]?.returnType||'Number';if(['not'].includes(node.type)||node.type==='binary'&&['<','<=','>','>=','==','!=','and','or','in'].includes(node.op))return 'Boolean';return 'Number';}
  for(let pass=0;pass<3;pass++)walk(program,node=>{if(node.type==='set'&&types.has(node.id)&&types.get(node.id)!=='List'&&inferred(node.value)==='String')types.set(node.id,'String');});
  walk(program,node=>{
   if(node.blockId)currentBlock=node.blockId;
   if(['taskStart','taskStop','taskWait','taskRunning','taskRef','taskFunction'].includes(node.type)&&!taskBodies.has(taskId(node.id)))throw Error('Нет определения задачи '+node.id+'.');
   if(['taskStop','taskWait','taskRunning'].includes(node.type))taskState=true;
   if(['append','listSet','listInsert'].includes(node.type)&&node.list?.type==='variable'){
    const id=node.list.id,t=inferred(node.value)==='String'?'String':'Number';if(listTypes.has(id)&&listTypes.get(id)!==t)throw Error('Массив NXC должен содержать значения одного типа. Раздели текст и числа на разные списки.');listTypes.set(id,t);
   }
  });
  for(const f of program.functions){if(!Array.isArray(f.args)||!Array.isArray(f.body))throw Error('Неверное определение функции NXC.');let ret=f.result?inferred(f.result):'Void';walk(f.body,node=>{if(node.type==='returnValue')ret=inferred(node.value);});functionReturns.set(f.id,ret);}
  for(let pass=0;pass<8;pass++){
   walk(program,node=>{if(node.type==='procedure'){const f=program.functions.find(x=>x.id===node.id);if(f&&Array.isArray(node.args))f.args.forEach((a,i)=>{if(inferred(node.args[i])==='String')argTypes.set(a.id,'String');});}if(node.type==='set'&&types.has(node.id)&&types.get(node.id)!=='List'&&inferred(node.value)==='String')types.set(node.id,'String');});
   for(const f of program.functions){let ret=f.result?inferred(f.result):'Void';walk(f.body,node=>{if(node.type==='returnValue'){const t=inferred(node.value);if(ret!=='String')ret=t;}});functionReturns.set(f.id,ret);}
  }
  const raw=(code,type='Number')=>({code,type});
  const n=e=>e.type==='String'?'StrToNum('+e.code+')':e.type==='Boolean'?'('+e.code+' ? 1 : 0)':e.code;
  const str=e=>e.type==='String'?e.code:'NumToStr('+n(e)+')';
  const test=e=>e.type==='String'?'(StrLen('+e.code+') != 0)':e.type==='List'?'(ArrayLen('+e.code+') != 0)':'('+e.code+')';
  const typed=(e,type)=>type==='String'?str(e):type==='Boolean'?test(e):n(e);
  function visit(node,fn){if(++nodes>20000)throw Error('Слишком много блоков NXC.');if(!node||typeof node!=='object')throw Error('Не заполнено поле блока.');if(node.blockId)currentBlock=node.blockId;return fn();}
  function variable(id,ctx){if(ctx?.args.has(id))return raw(ctx.args.get(id),argTypes.get(id)||'Number');if(!names.has(id))throw Error('Неизвестная переменная NXC: '+id);return raw(names.get(id),types.get(id));}
  function array(node,ctx){const value=expr(node,ctx);if(value.type!=='List')throw Error('Для этой операции нужен массив NXC.');return value;}
  function expr(node,ctx){return visit(node,()=>{switch(node.type){
   case'literal':return raw(literal(node.value),inferred(node));
   case'variable':return variable(node.id,ctx);
   case'enum':{let value=String(node.value),type=node.enumType;
    if(aliases[value])return raw(value,aliases[value].type);
    if(type==='MotorPort'){value={A:'OUT_A',B:'OUT_B',C:'OUT_C'}[value]||value;type='OutputPort';}
    if(type==='SensorPort'){value={S1:'IN_1',S2:'IN_2',S3:'IN_3',S4:'IN_4',IN1:'IN_1',IN2:'IN_2',IN3:'IN_3',IN4:'IN_4'}[value]||value;type='InputPort';}
    const allowed=catalog.enums[type];if(!allowed?.some(x=>x[1]===value))throw Error('Недоступный порт или переключатель NXT: '+value);return raw(value,type);}
   case'binary':{const a=expr(node.left,ctx),b=expr(node.right,ctx),op=node.op;
    if(['+','-','*','/'].includes(op))return raw('('+n(a)+' '+op+' '+n(b)+')');
    if(op==='%'){helpers.add('floor');return raw('('+n(a)+' - '+n(b)+' * rm_nxc_floor('+n(a)+' / '+n(b)+'))');}
    if(op==='**'){if(!options.enhancedFirmware)throw Error('Степень в NXC требует enhanced firmware и сборки NBC с -EF.');warnings.push('Для математических функций нужна enhanced firmware NXT (-EF).');return raw('pow('+n(a)+', '+n(b)+')');}
    if(['<','<=','>','>=','==','!='].includes(op))return raw('('+(a.type==='String'&&b.type==='String'?a.code+' '+op+' '+b.code:n(a)+' '+op+' '+n(b))+')','Boolean');
    if(op==='and'||op==='or')return raw('('+test(a)+(op==='and'?' && ':' || ')+test(b)+')','Boolean');
    throw Error('Оператор '+op+' пока не поддерживается в блоках NXC.');}
   case'not':return raw('(!'+test(expr(node.value,ctx))+')','Boolean');
   case'command':{if(node.id==='WaitSeconds'){if(node.args?.length!==1)throw Error('У ожидания нужен один параметр.');return raw('Wait('+n(expr(node.args[0],ctx))+' * 1000)','Void');}const c=catalog.byId[node.id];if(!c)throw Error('Команда '+node.id+' не относится к NXT/NXC.');if(!Array.isArray(node.args)||node.args.length!==c.args.length)throw Error('Проверь параметры команды '+c.title);if(c.category==='math'&&!options.enhancedFirmware)throw Error('Для этой математической функции нужна enhanced firmware NXT (-EF).');
    used.add(c.id);
    const args=c.args.map((a,i)=>{const e=expr(node.args[i],ctx);if(['Number','String','Boolean'].includes(a.type))return typed(e,a.type);if(e.type===a.type||a.type==='SingleOutputPort'&&e.type==='OutputPort'&&/^OUT_[ABC]$/.test(e.code))return e.code;throw Error('Неверный тип параметра '+a.name+' команды '+c.title);});return raw(c.name+'('+args.join(', ')+')',c.returnType);}
   case'procedure':{const f=program.functions.find(f=>f.id===node.id);if(!f||node.args?.length!==f.args.length)throw Error('Неизвестная функция или неверное число аргументов.');return raw(funcs.get(node.id)+'('+node.args.map((v,i)=>typed(expr(v,ctx),argTypes.get(f.args[i].id)||'Number')).join(', ')+')',functionReturns.get(node.id));}
   case'builtin':{const e=expr(node.args?.[0],ctx);switch(node.name){case'str':return raw(str(e),'String');case'float':return raw(n(e));case'int':return raw('rm_nxc_int('+n(e)+')');case'bool':return raw(test(e),'Boolean');case'abs':return raw('abs('+n(e)+')');case'round':helpers.add('round');return raw('rm_nxc_round('+n(e)+')');case'sgn':helpers.add('sgn');return raw('rm_nxc_sgn('+n(e)+')');case'len':return raw((e.type==='String'?'StrLen':'ArrayLen')+'('+e.code+')');default:throw Error('Преобразование '+node.name+' пока не поддерживается в NXC.');}}
   case'math':{const allowed=['sqrt','sin','cos','tan','asin','acos','atan','log','log10','exp','floor','ceil'];if(!allowed.includes(node.name))throw Error('Недоступная математическая функция NXC.');if(['floor','ceil'].includes(node.name)){helpers.add(node.name);return raw('rm_nxc_'+node.name+'('+n(expr(node.value,ctx))+')');}if(node.name!=='sqrt'&&!options.enhancedFirmware)throw Error('Функция '+node.name+' требует enhanced firmware NXT и сборки NBC с -EF.');let value=n(expr(node.value,ctx));if(['sin','cos','tan'].includes(node.name))value='('+value+' * 0.0174532925199433)';const out=node.name+'('+value+')';return raw(['asin','acos','atan'].includes(node.name)?'('+out+' * 57.2957795130823)':out);}
   case'constant':{const values={pi:'3.141592653589793',e:'2.718281828459045',sqrt2:'1.4142135623730951',sqrt_half:'0.7071067811865476',golden:'1.618033988749895'};if(!(node.name in values))throw Error('Недоступная константа NXC.');return raw(values[node.name]);}
   case'random':{helpers.add('random');return raw('rm_nxc_random('+n(expr(node.low,ctx))+', '+n(expr(node.high,ctx))+')');}
   case'join':{if(!Array.isArray(node.items))throw Error('Неверное соединение текста.');return raw(node.items.length?'StrCat('+node.items.map(x=>str(expr(x,ctx))).join(', ')+')':'""','String');}
   case'index':case'listItem':{if(node.list?.type==='literal'&&typeof node.list.value==='string')return raw('SubStr('+literal(node.list.value)+', rm_nxc_int('+n(expr(node.index,ctx))+')-1, 1)','String');const list=array(node.list,ctx);const itemType=listTypes.get(node.list.id)||'Number';return raw(list.code+'[rm_nxc_int('+n(expr(node.index,ctx))+')-1]',itemType);}
   case'taskRef':case'taskFunction':return raw(taskSymbol(node.id),'Task');
   case'taskRunning':return raw('rm_nxc_active'+taskId(node.id),'Boolean');
   default:throw Error('Выражение '+node.type+' пока не поддерживается в NXC.');
  }});}
  function body(rows,depth=1,ctx={args:new Map(),entry:true},loop=false){if(!Array.isArray(rows))throw Error('Неверное тело программы NXT.');const pad='    '.repeat(depth);return rows.map(node=>visit(node,()=>{const ex=v=>expr(v,ctx);switch(node.type){
   case'command':return pad+expr(node,ctx).code+';\n';
   case'print':{const value=ex(node.value);return pad+(value.type==='String'?'TextOut(0, LCD_LINE1, '+str(value)+')':'NumOut(0, LCD_LINE1, '+n(value)+')')+';\n';}
   case'expression':return pad+ex(node.value).code+';\n';
   case'set':case'change':{const v=variable(node.id,ctx);if(v.type==='List')throw Error('Для изменения массива используй блоки списков.');const value=typed(ex(node.value),v.type);return pad+v.code+(node.type==='change'?' += ':' = ')+value+';\n';}
   case'if':return pad+'if ('+test(ex(node.condition))+') {\n'+body(node.then,depth+1,ctx,loop)+pad+'}'+(node.else?.length?' else {\n'+body(node.else,depth+1,ctx,loop)+pad+'}':'')+'\n';
   case'repeat':{const name='rm_nxc_repeat'+(++serial);return pad+'repeat ('+n(ex(node.count))+') {\n'+body(node.body,depth+1,ctx,true)+pad+'}\n';}
   case'forever':return pad+'while (true) {\n'+body(node.body,depth+1,ctx,true)+pad+'    Wait(1);\n'+pad+'}\n';
   case'while':case'until':return pad+'while ('+(node.type==='until'?'!':'')+test(ex(node.condition))+') {\n'+body(node.body,depth+1,ctx,true)+pad+'    Wait(1);\n'+pad+'}\n';
   case'waitUntil':return pad+'until ('+test(ex(node.condition))+') { Wait(1); }\n';
   case'wait':return pad+'Wait('+n(ex(node.value||node.seconds))+' * 1000);\n';
   case'append':{const list=array(node.list,ctx),kind=listTypes.get(node.list.id)||'Number';return pad+'ArrayBuild('+list.code+', '+list.code+', '+typed(ex(node.value),kind)+');\n';}
   case'listSet':{const list=array(node.list,ctx),kind=listTypes.get(node.list.id)||'Number';return pad+list.code+'[rm_nxc_int('+n(ex(node.index))+')-1] = '+typed(ex(node.value),kind)+';\n';}
   case'listClear':return pad+'ArrayInit('+array(node.list,ctx).code+', '+(listTypes.get(node.list.id)==='String'?'""':'0')+', 0);\n';
   case'listDelete':case'listInsert':throw Error('Вставка и удаление отдельных элементов NXC пока доступны в текстовом редакторе через ArraySubset и ArrayBuild.');
   case'break':case'continue':if(!loop)throw Error('Прерывание доступно внутри цикла.');return pad+node.type+';\n';
   case'returnValue':if(ctx.entry)throw Error('Возврат значения доступен внутри функции.');return pad+'return '+typed(ex(node.value),ctx.returnType)+';\n';
   case'return':if(ctx.entry)throw Error('Возврат доступен внутри функции.');return pad+'if ('+test(ex(node.condition))+') return'+(node.value?' '+typed(ex(node.value),ctx.returnType):ctx.returnType==='String'?' ""':ctx.returnType==='Void'?'':' 0')+';\n';
   case'taskStart':return pad+(taskState?'rm_nxc_active'+taskId(node.id)+' = true;\n'+pad:'')+'StartTask('+taskSymbol(node.id)+');\n';
   case'taskStop':if(!options.enhancedFirmware)throw Error('Остановка задачи требует enhanced firmware NXT и сборки NBC с -EF.');return pad+'rm_nxc_active'+taskId(node.id)+' = false;\n'+pad+'StopTask('+taskSymbol(node.id)+');\n';
   case'taskWait':return pad+'while (rm_nxc_active'+taskId(node.id)+') { Wait(1); }\n';
   case'raw':if(typeof node.source!=='string'||node.source.length>20000)throw Error('Неверный текст NXC.');return node.source.split('\n').map(l=>pad+l).join('\n')+'\n';
   default:throw Error('Блок '+node.type+' пока не поддерживается в NXC.');
  }})).join('');}
  const type=t=>t==='String'?'string':t==='Boolean'?'bool':t==='Void'?'void':'float';
  let code='// NXT · NXC\n';const aliasRows=Object.entries(aliases);if(aliasRows.length||options.programPorts)code+='// <RoboMost:NXT ports>\n'+(options.programPorts?'// RoboMost: program ports\n':'')+aliasRows.map(([name,a])=>'#define '+name+' '+a.port+'\n').join('')+'// </RoboMost:NXT ports>\n';
  for(const v of program.variables){const t=types.get(v.id);if(t==='List')code+=(listTypes.get(v.id)==='String'?'string':'float')+' '+v.name+'[];\n';else code+=type(t)+' '+v.name+' = '+literal(t==='String'?String(v.initial??''):v.initial??0)+';\n';}
  code+='long rm_nxc_int(float value) { return value; }\nfloat rm_nxc_random(float low, float high);\nfloat rm_nxc_floor(float value);\nfloat rm_nxc_ceil(float value);\nfloat rm_nxc_round(float value);\nint rm_nxc_sgn(float value);\n';
  if(taskState)for(const id of taskBodies.keys())code+='bool rm_nxc_active'+id+' = false;\n';
  for(const f of program.functions){const argNames=new Set();for(const a of f.args)if(!identifier(a.name)||usedNames.has(a.name)||argNames.has(a.name))throw Error('Недопустимое имя аргумента NXC: '+a.name);else argNames.add(a.name);code+=type(functionReturns.get(f.id))+' '+f.name+'('+f.args.map(a=>type(argTypes.get(a.id)||'Number')+' '+a.name).join(', ')+');\n';}
  for(const f of program.functions){const ret=functionReturns.get(f.id),ctx={args:new Map(f.args.map(a=>[a.id,a.name])),entry:false,returnType:ret};code+='\n'+type(ret)+' '+f.name+'('+f.args.map(a=>type(argTypes.get(a.id)||'Number')+' '+a.name).join(', ')+') {\n'+body(f.body,1,ctx);if(f.result)code+='    return '+typed(expr(f.result,ctx),ret)+';\n';else if(ret!=='Void')code+='    return '+(ret==='String'?'""':'0')+';\n';code+='}\n';}
  let taskCode='';for(const [id,rows]of taskBodies)taskCode+='\ntask '+taskSymbol(id)+'() {\n'+(taskState?'    rm_nxc_active'+id+' = true;\n':'')+(id==='1'?[...taskBodies.keys()].filter(x=>x!=='1').map(x=>(taskState?'    rm_nxc_active'+x+' = true;\n':'')+'    StartTask('+taskSymbol(x)+');\n').join(''):'')+body(rows,1,{args:new Map(),entry:true})+(taskState?'    rm_nxc_active'+id+' = false;\n':'')+'}\n';
  if(helpers.has('floor'))code+='\nfloat rm_nxc_floor(float value) { long whole = value; if (whole > value) whole--; return whole; }\n';
  if(helpers.has('sgn'))code+='\nint rm_nxc_sgn(float value) { if (value > 0) return 1; if (value < 0) return -1; return 0; }\n';
  if(helpers.has('ceil'))code+='\nfloat rm_nxc_ceil(float value) { long whole = value; if (whole < value) whole++; return whole; }\n';
  if(helpers.has('round'))code+='\nfloat rm_nxc_round(float value) { if (value < 0) return rm_nxc_int(value-0.5); return rm_nxc_int(value+0.5); }\n';
  if(helpers.has('random'))code+='\nfloat rm_nxc_random(float low, float high) { float swap; long lo, hi; if (low > high) { swap=low; low=high; high=swap; } lo=low; hi=high; if (lo==low && hi==high && hi-lo < 65535) return lo + Random(hi-lo+1); return low + Random(32767) / 32766.0 * (high-low); }\n';
  code+=taskCode;
  return {code,source:code,errors,warnings,diagnostics,commands:[...used],unsupported:[],raw:JSON.stringify(program).includes('"type":"raw"')};
 }catch(error){const message=error instanceof Error?error.message:String(error);errors.push(message);diagnostics.push({blockId:currentBlock,message,severity:'error'});return {code:'',source:'',errors,warnings,diagnostics,commands:[...used],unsupported:[],raw:false};}
}
return {generate,identifier,literal,taskId};
});
