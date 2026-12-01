import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath}from'node:url';
import {createRequire}from'node:module';
const require=createRequire(import.meta.url), root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const catalog=require(root+'/resources/blocks/ev3-catalog.js');
const blocks=require(root+'/resources/blocks/ev3-blocks.js');
const generator=require(root+'/resources/blocks/ev3-generator.js');
let checks=0;const ok=(test,message)=>{assert.ok(test,message);++checks;};
const lit=value=>({type:'literal',value});
const cmd=(id,...args)=>({type:'command',id,args});
const program=(body=[],extra={})=>({version:1,controller:'EV3',variables:[],functions:[],body,...extra});
const variable=id=>({type:'variable',id});
const enumValue=(enumType,value)=>({type:'enum',enumType,value});
const callArgs=command=>command.args.map(arg=>arg.type==='Function'?{type:'taskFunction',id:'1'}:
 blocks.enums[arg.type]?enumValue(arg.type,String(arg.default)):
 arg.type==='RGB'?{type:'rgb',channels:arg.default.map(lit)}:
 arg.type==='Task'?{type:'taskRef',id:'1'}:lit(arg.default));
const source=fs.readFileSync(root+'/src/editor/CommandCatalog.cpp','utf8');
const ids=[...source.matchAll(/\badd\(\s*"([^"]+)"/g)].map(m=>m[1]);
assert.deepEqual(catalog.commands.map(c=>c.id).sort(),ids.sort());++checks;
ok(catalog.commands.length===166,'every public EV3 command is exposed');
ok(!catalog.byId.Print,'console Print is not a block');
ok(catalog.byId.SetPixel.args.find(a=>a.name==='black').type==='Boolean','black-pixel flag is not an RGB object');
ok(catalog.byId.SetColorCalibration.args.find(a=>a.name==='black').type==='RGB','black calibration is RGB');
ok(catalog.byId['std::pow'].args.length===2,'power takes base and exponent');
for(const command of catalog.commands){
 if(command.id==='task'){ok(command.visible===false,'task declaration uses the named task hat');continue;}
 const call=cmd(command.id,...callArgs(command));
 const extra=['startTask','stopTask','waitTask','taskRunning'].includes(command.id)?{tasks:[{id:'2',name:'Monitor',body:[]}]}:{};
 const result=generator.generate(program([command.returnType==='Void'?call:{type:'set',id:'result',value:call}],{variables:command.returnType==='Void'?[]:[{id:'result',name:'result'}],...extra}));
 ok(!result.errors.length,command.id+': '+result.errors.join('; '));
 ok(result.commands.includes(command.id),command.id+' is tracked');
 ok(result.code.includes('int main()'),'generated C++ has entry point');
 ok(blocks.blockXml(command).includes(command.type),'palette entry exists for '+command.id);
}
let r=generator.generate(program([cmd('WaitSeconds',lit(1.25))]));ok(r.code.includes('Wait(1250);'),'seconds convert to milliseconds');
r=generator.generate(program([cmd('SetMotorTime',enumValue('MotorPort','B'),lit(30),lit(.125),lit(true))]));ok(r.code.includes('125'),'motor duration scales once');
r=generator.generate(program([cmd('SetMotorTime',enumValue('MotorPort','A, B, C, D'),lit(30),lit(.125),lit(true))]));
ok(!r.errors.length&&r.code.includes('SetMotorTime(A, B, C, D, 30.0, 125, true);'),'four EV3 motor ports share one duration');
r=generator.generate(program([cmd('SetMotorSpeed',enumValue('MotorPort','B+C'),lit(30))]));
ok(!r.errors.length&&r.code.includes('SetMotorSpeed(B, C, 30.0);'),'old EV3 port pairs still compile');
for (const invalid of ['B,B','B,E','A,B,C,D,B','B,,C','B,']) {
 r=generator.generate(program([cmd('SetMotorSpeed',enumValue('MotorPort',invalid),lit(30))]));
 ok(r.errors.length,'reject malformed motor list '+invalid);
}
r=generator.generate(program([{type:'set',id:'result',value:cmd('GetMotorSpeed',enumValue('MotorPort','B,C'))}],{variables:[{id:'result',name:'result'}]}));
ok(r.errors.length,'single-motor read rejects paired ports');
r=generator.generate(program([cmd('ScreenTextLine',lit(0),lit('Привет "мир"\n\0'))]));ok(r.code.includes('\\"мир\\"\\n\\000'),'C++ strings escape control characters and quotes');
for(const invalid of ['class','return','main','Task','SetMotorSpeed','1bad','x y','_hidden','rm_private'])ok(!generator.identifier(invalid),'reject identifier '+invalid);
for(const valid of ['speed','MyFunction','свет','счётчик2'])ok(generator.identifier(valid),'allow identifier '+valid);
for(const bad of [
 program([{type:'mystery'}]),program([cmd('Missing')]),program([cmd('SetMotorSpeed',enumValue('MotorPort','S1'),lit(10))]),
 program([cmd('GetColorReflected',enumValue('SensorPort','S5'))]),program([{type:'break'}]),
 program([{type:'returnValue',value:lit(1)}]),program([{type:'taskStart',id:'2'}]),
 program([],{controller:'E6'}),program([],{variables:[{id:'x',name:'class'}]}),
 program([],{variables:[{id:'x',name:'speed'},{id:'y',name:'speed'}]}),
 program([],{tasks:[{id:'2',body:[]},{id:'2',body:[]}]}),
 program([{type:'set',id:'missing',value:lit(2)}]),program([cmd('SetMotorSpeed',enumValue('MotorPort','B'))]),
 program([{type:'component',structType:'RGB',property:'red; system("oops")',value:lit(2)}]),
]){r=generator.generate(bad);ok(r.errors.length>0,'malformed program is rejected');ok(r.code==='','invalid program never supplies stale code');}
r=generator.generate(program([cmd('SetMotorSpeed',enumValue('MotorPort','LEFT_MOTOR'),lit(40))]),{motorAliases:{LEFT_MOTOR:'B'}});
ok(r.errors.length===0&&r.code.includes('inline constexpr MotorPort LEFT_MOTOR = B;'),'named ports are declared and usable');
r=generator.generate(program([cmd('SetMotorSpeed',enumValue('MotorPort','LEFT_MOTOR'),lit(40))]));ok(r.errors.length>0,'unknown named port is not silently substituted');
r=generator.generate(program([{type:'repeat',count:lit(4),body:[{type:'continue'}]}]));ok(!r.errors.length&&r.code.includes('Wait(0);\n        continue;'),'continue does not bypass cooperative cancellation');
r=generator.generate(program([{type:'command',id:'SharedValue',args:[lit('counter'),lit(0)]},{type:'sharedSet',name:'counter',value:lit(4)},{type:'set',id:'result',value:{type:'sharedGet',name:'counter'}}],{variables:[{id:'result',name:'result'}]}));ok(!r.errors.length&&r.code.includes('SharedValue<double> rm_shared_counter'),'shared API values have typed storage');
r=generator.generate(program([],{tasks:[{id:'1',body:[]},{id:'2',body:[cmd('WaitSeconds',lit(.1))]}]}));
ok(!r.errors.length&&r.code.includes('startTask({task1, task2});')&&r.code.includes('waitTask(task1);')&&r.code.includes('waitTask(task2);'),'all start hats are executed and joined');
ok(r.code.includes('task task1()')&&r.code.includes('task task2()')&&!/TaskSlot|TaskGate|rm_run|namespace RoboMostProgram/.test(r.code),'generated tasks use the short named API and runtime-owned group synchronization');
const fn={id:'Square %s',name:'Square',args:[{id:'arg:x',name:'x'}],body:[{type:'returnValue',value:{type:'binary',op:'*',left:variable('arg:x'),right:variable('arg:x')}}]};
r=generator.generate(program([{type:'set',id:'result',value:{type:'procedure',id:fn.id,args:[lit(7)]}}],{variables:[{id:'result',name:'result'}],functions:[fn]}));
ok(!r.errors.length&&r.code.includes('RoboMost::Value Square(RoboMost::Value x)'),'parameterized returning custom blocks are real C++ functions');
ok(r.code.includes('return (RoboMost::Number(x) * RoboMost::Number(x));'),'procedure return expression is generated');
const xml=blocks.toolboxXml();ok(xml.startsWith('<xml>')&&xml.endsWith('</xml>'),'complete EV3 toolbox XML');
ok(!xml.includes('Python')&&!xml.includes('E6RCU'),'palette has no old language or controller');
ok(xml.includes('ev3_rgb_component')&&xml.includes('ev3_task_start'),'structured sensor channels and task controls have blocks');
const fixtures=program([
 {type:'set',id:'count',value:lit(1)},
 {type:'set',id:'time',value:lit(5)},
 {type:'repeat',count:lit(3),body:[{type:'change',id:'count',value:lit(2)}]},
 {type:'repeat',count:lit(2),body:[{type:'continue'}]},
 {type:'append',list:variable('items'),value:variable('count')},
 {type:'append',list:variable('items'),value:lit('семь')},
 {type:'if',condition:{type:'binary',op:'in',left:lit('СЕМЬ'),right:variable('items')},then:[cmd('ScreenTextLine',lit(0),{type:'join',items:[lit('счёт='),{type:'procedure',id:fn.id,args:[variable('count')]}]})],else:[cmd('ScreenTextLine',lit(0),lit('error'))]},
 {type:'set',id:'count',value:lit('8')},{type:'change',id:'count',value:lit(2)},cmd('ScreenTextLine',lit(1),variable('count')),
 {type:'set',id:'channels',value:cmd('GetColorRGBRaw',enumValue('SensorPort','S1'))},
 cmd('ScreenTextLine',lit(2),{type:'component',structType:'RGB',property:'green',value:variable('channels')}),
 cmd('SetMotorTime',enumValue('MotorPort','A'),lit(30),lit(.125),lit(true)),cmd('WaitSeconds',lit(.5))
],{variables:[{id:'count',name:'count'},{id:'items',name:'items',kind:'list'},{id:'channels',name:'channels'},{id:'time',name:'time'}],functions:[fn]});
const generated=generator.generate(fixtures);ok(!generated.errors.length,'functional fixture generates successfully');
if(process.argv.includes('--write-fixture')){
 fs.mkdirSync(root+'/tests/fixtures',{recursive:true});fs.writeFileSync(root+'/tests/fixtures/blocks_generated.cpp',generated.code);
 fs.writeFileSync(root+'/tests/fixtures/blocks_generated_ast.json',JSON.stringify(fixtures,null,2)+'\n');
}else{
 assert.equal(fs.readFileSync(root+'/tests/fixtures/blocks_generated.cpp','utf8'),generated.code,'fixture is produced by current generator');++checks;
}
const parallelAst=JSON.parse(fs.readFileSync(root+'/tests/fixtures/blocks_parallel_ast.json','utf8'));
assert.equal(fs.readFileSync(root+'/tests/fixtures/blocks_parallel_generated.cpp','utf8'),generator.generate(parallelAst).code,'parallel fixture is current generator output');++checks;
for(const controller of ['NXT','SPIKE']){
 r=generator.generate(program([],{controller}));ok(r.errors.length>0&&r.code==='','EV3 C++ generator rejects other controller language '+controller);
}
console.log(checks+' block catalog/generator checks passed');
