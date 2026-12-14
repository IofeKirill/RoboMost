'use strict';
const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path'),cp=require('node:child_process');
const base='../resources/blocks/';
const literal=value=>({type:'literal',value});
const program=(controller,body,extra={})=>({version:1,controller,variables:[],functions:[],body,...extra});
function registry(){
 const json=new Map(),fields=new Map(),noop=function(){};
 function Field(value){this.text_=value;} Field.prototype.getValue=function(){return this.text_;};Field.prototype.setValue=function(v){this.text_=v;};Field.prototype.render_=noop;Field.prototype.init=noop;
 return {json,fields,Colours:{},Field:Object.assign(Field,{register:(name,field)=>fields.set(name,field)}),FieldTextInput:Field,FieldVariable:Field,FieldVariableGetter:Field,
  Blocks:new Proxy({},{get:(target,key)=>target[key]||(target[key]={init:noop,domToMutation:noop})}),
  Procedures:{getCallers:()=>[],allProcedureMutations:()=>[]},
  defineBlocksWithJsonArray(rows){for(const row of rows){json.set(row.type,row);this.Blocks[row.type]={init(){this.jsonInit?.(row);}};}}
 };
}
function register(file,controller){
 global.ControllerProfile={controller,language:controller==='NXT'?'nxc':'python'};
 const api=require(base+file),B=registry(),reference=file==='zmrobo-controls.js'?require(base+'zmrobo-robocode-reference.json'):{groups:[{id:'brick',color:'#855cd6',icon:'controller'}],blocks:[{id:'rc_start',group:'brick',text:'задача {TASK}',output:'hat',args:[{name:'TASK',kind:'dropdown',value:1,options:Array.from({length:16},(_,i)=>[String(i+1),i+1])}]}]};
 api.register(B,reference,[]);return {api,B};
}
function block(type,fields={},inputs={},next=null){return {type,id:type+Math.random(),disabled:false,getFieldValue:key=>fields[key],getInputTargetBlock:key=>inputs[key]||null,getNextBlock:()=>next};}
function workspace(expression){const variable={getId:()=> 'result',name:'result',type:''};const setter=block('data_setvariableto',{VARIABLE:'result'},{VALUE:expression}),start=block('rc_start',{TASK:'1',NAME:'task1'},{},setter);return {getAllVariables:()=>[variable],getTopBlocks:()=>[start],getAllBlocks:()=>[start,setter,expression]};}

test('all four editors expose one arithmetic tile and keep every legacy operator readable',()=>{
 for(const [file,controller] of [['controls.js','EV3'],['platform-controls.js','NXT'],['platform-controls.js','SPIKE'],['zmrobo-controls.js','E6']]){
  const {api,B}=register(file,controller),palette=api.builtin?.operators() || api.toolbox(controller);
  assert.equal((palette.match(/type="rc_arithmetic"/g)||[]).length,1,controller);
  for(const type of ['operator_add','operator_subtract','operator_multiply','operator_divide'])assert(!palette.includes('type="'+type+'"'));
  for(const [op,type] of [['+','operator_add'],['-','operator_subtract'],['*','operator_multiply'],['/','operator_divide']]){
   for(const expression of [block('rc_arithmetic',{OP:op}),block(type)]){
    const ast=api.workspaceToProgram(workspace(expression),controller);
    assert.equal(ast.body[0].value.type,'binary');assert.equal(ast.body[0].value.op,op);
   }
  }
  const options=[['sqrt','sqrt'],['abs','abs'],['sin','sin'],['asin','asin']],field={getOptions:()=>options};
  B.Blocks.operator_mathop.init.call({getField:()=>field,setTooltip(){}});
  assert.equal(field.menuGenerator_[field.menuGenerator_.findIndex(o=>o[1]==='abs')+1][1],'sgn');
  assert(field.menuGenerator_.find(o=>o[1]==='sin')[0].includes('°'));
  assert(field.menuGenerator_.find(o=>o[1]==='asin')[0].includes('ответ °'));
  if(controller==='EV3')for(const type of ['operator_join','operator_letter_of','operator_length','operator_contains','operator_strToNum','operator_numToStr'])assert(!palette.includes('type="'+type+'"'));
 }
});

test('EV3 palette hides literals, Watch and deprecated cards while import definitions remain usable',()=>{
 const blocks=require(base+'ev3-blocks.js'),catalog=require(base+'ev3-catalog.js'),xml=blocks.toolboxXml();
 for(const type of ['ev3_motor_port','ev3_sensor_port','ev3_button','ev3_led','ev3_font','ev3_icon','ev3_sensor_mode','ev3_color','ev3_Watch'])assert(!xml.includes('type="'+type+'"'),type);
 for(const c of catalog.commands.filter(c=>c.visible===false))assert(!xml.includes('<block type="'+c.type+'"'),c.id);
 for(const id of ['SinDegrees','CosDegrees','Sign','std::sqrt','std::fabs','std::floor','std::ceil','round','std::exp','std::log','std::log10'])assert(!xml.includes('<block type="'+catalog.byId[id].type+'"'),id);
 for(const id of ['std::sin','std::cos','std::tan','std::asin','std::acos','std::atan','std::atan2','std::pow','DegreesToRadians','RadiansToDegrees'])assert(xml.includes('<block type="'+catalog.byId[id].type+'"'),id);
 assert.equal(blocks.toAst(block('ev3_motor_port',{VALUE:'B'}),()=>null).value,'B');
 assert.equal(blocks.toAst(block('ev3_button_mask',{VALUE:'32'}),()=>null).value,32);
 assert.equal(blocks.toAst(block('ev3_file_mode',{VALUE:'TRUE'}),()=>null).value,true);
 assert(blocks.blockXml(catalog.byId.WaitForButtonPress).includes('ev3_button_mask'));
 assert(blocks.blockXml(catalog.byId.WriteTextFile).includes('ev3_file_mode'));
 const {api}=register('controls.js','EV3');assert(!api.builtin.control().includes('control_RunCpp'));
});

test('EV3 file block writes text and appends the value of an encoder expression', () => {
 const blocks = require(base + 'ev3-blocks.js');
 const generator = require(base + 'ev3-generator.js');
 const encoder = {type:'command', id:'GetMotorEncoder', args:[{type:'enum', enumType:'MotorPort', value:'B'}]};
 const addTwo = {type:'binary', op:'+', left:encoder, right:literal(2)};
 const file = (value, append) => ({type:'command', id:'WriteTextFile', args:[literal('data.txt'), value, literal(append)]});
 const result = generator.generate(program('EV3', [file(literal('encoder='), false), file(addTwo, true), file(encoder, true)]));
 assert.deepEqual(result.errors, []);
 assert.match(result.code, /WriteTextFile\(std::string\("data\.txt"\), std::string\("encoder="\), false\)/);
 assert.match(result.code, /WriteTextFile\(std::string\("data\.txt"\), RoboMost::Text\([^;]+GetMotorEncoder\(::B\)[^;]+\+ 2[^;]+, true\)/);
 assert.match(result.code, /WriteTextFile\(std::string\("data\.txt"\), RoboMost::Text\(GetMotorEncoder\(::B\)\), true\)/);

 const output = block('ev3_GetMotorEncoder', {PORT:'B'});
 const write = block('ev3_WriteTextFile', {}, {TEXT:output});
 const read = value => blocks.toAst(value, (key, fallback) => {
  const child = value.getInputTargetBlock(key);
  return child ? read(child) : literal(fallback);
 });
 assert.deepEqual(read(write).args[1], encoder);
});

test('SmartEye uses embedded RGB controls and preserves the eight independent Python arguments',()=>{
 const {api,B}=register('zmrobo-controls.js','E6'),ref=require(base+'zmrobo-robocode-reference.json'),catalog=require(base+'zmrobo-catalog.json');
 const field=Array.from(B.fields.values())[0],colour=new field('#ff0000');colour.setValue('#001122');assert.equal(colour.getValue(),'#001122');colour.setValue('bad');assert.equal(colour.getValue(),'#001122');
 for(const id of ['rc_eye_mode','rc_eye_colors']){
  const d=ref.blocks.find(b=>b.id===id),spec=B.json.get(id);assert(d.text.startsWith('Умный глаз'));
  const rgb=d.args.filter(a=>a.kind==='colour');assert.equal(spec.args0.filter(a=>a.type==='field_rgb_colour').length,rgb.length);
  const values=Object.fromEntries(d.args.filter(a=>a.kind!=='colour').map(a=>[a.name,JSON.stringify(a.value)]));
  rgb.forEach((a,i)=>values[a.name]='#'+(i+1).toString(16).padStart(6,'0'));
  const eye=block(id,values),start=block('rc_start',{TASK:'1'},{},eye),ws={getAllVariables:()=>[],getTopBlocks:()=>[start],getAllBlocks:()=>[start,eye]};
  const ast=api.workspaceToProgram(ws,'E6'),call=ast.body[0];
  assert.equal(call.id,d.call);assert.deepEqual(call.args.slice(id==='rc_eye_mode'?2:1).map(a=>a.value),rgb.map((a,i)=>i+1));
  const source=require(base+'zmrobo-generator.js').generate(ast,catalog).source;
  assert(source.includes(d.call+'(1, '+(id==='rc_eye_mode'?'9, 0x000001':'0x000001, 0x000002, 0x000003, 0x000004, 0x000005, 0x000006, 0x000007, 0x000008')+')'));
 }
});

test('sgn preserves negative and positive fractions and zero in all target languages',()=>{
 const values=[-.25,0,.25],body=values.map(value=>({type:'print',value:{type:'builtin',name:'sgn',args:[literal(value)]}}));
 for(const [file,controller] of [['zmrobo-generator.js','E6'],['spike-generator.js','SPIKE']]){
  const generator=require(base+file),result=generator.generate(program(controller,body),controller==='E6'?require(base+'zmrobo-catalog.json'):undefined),source=result.source||result.code;
  const prelude=controller==='SPIKE'?'import sys,types,asyncio\nhub=types.ModuleType("hub")\nfor name in ["port","button","light_matrix","motion_sensor","sound","light"]: setattr(hub,name,types.SimpleNamespace())\nsys.modules["hub"]=hub\nfor name in ["motor","motor_pair","runloop","color_sensor","distance_sensor","force_sensor","color","device"]: sys.modules[name]=types.ModuleType(name)\nsys.modules["runloop"].run=lambda coro:asyncio.run(coro)\n':'';
  const run=cp.spawnSync('python3',['-c',prelude+source],{encoding:'utf8'});assert.equal(run.status,0,run.stderr);assert.equal(run.stdout,'-1\n0\n1\n');
 }
 const ev3=require(base+'ev3-generator.js').generate(program('EV3',body));assert.deepEqual(ev3.errors,[]);assert(ev3.code.includes('Sign(-0.25)')&&ev3.code.includes('Sign(0.25)'));
 const nxt=require(base+'nxt-generator.js').generate(program('NXT',body));assert.deepEqual(nxt.errors,[]);assert(nxt.code.includes('rm_nxc_sgn(-0.25)'));
 const dir=fs.mkdtempSync(path.join(os.tmpdir(),'robomost-sign-'));try{
  const source='#include <iostream>\n#define LCD_LINE1 0\nvoid NumOut(int,int,float value) { std::cout << value << "\\n"; }\n'+nxt.code.replace('task main()','void rm_test_main()')+'\nint main(){rm_test_main();}\n';
  const compiled=cp.spawnSync('g++',['-x','c++','-','-o',dir+'/sign'],{input:source,encoding:'utf8'});assert.equal(compiled.status,0,compiled.stderr);
  assert.equal(cp.spawnSync(dir+'/sign',[],{encoding:'utf8'}).stdout,'-1\n0\n1\n');
 }finally{fs.rmSync(dir,{recursive:true,force:true});}
});

test('named task operations use stable ids and reject missing declarations',()=>{
 for(const [file,controller] of [['controls.js','EV3'],['platform-controls.js','NXT']]){
  const {api}=register(file,controller),one=block('rc_start',{TASK:'1',NAME:'Main'}),two=block('rc_start',{TASK:'2',NAME:'Monitor'}),ws={getAllBlocks:()=>[one,two]};
  assert.deepEqual(api.taskOptions({workspace:ws,getFieldValue:()=> '2'}),[['Main','1'],['Monitor','2']]);
  const ast=program(controller,[{type:'taskStart',id:'2'},{type:'taskWait',id:'2'},{type:'print',value:{type:'taskRunning',id:'2'}}],{tasks:[{id:'1',name:'Main',body:[]},{id:'2',name:'Monitor',body:[]}]});
  const generator=require(base+(controller==='EV3'?'ev3-generator.js':'nxt-generator.js')),result=generator.generate(ast);assert.deepEqual(result.errors,[]);assert(result.code.includes('Monitor()'));
  assert(generator.generate({...ast,body:[{type:'taskStart',id:'3'}]}).errors.length);
  if(controller==='NXT')assert(generator.generate({...ast,body:[{type:'taskStop',id:'2'}]}).errors.some(e=>e.includes('enhanced firmware')));
 }
});
