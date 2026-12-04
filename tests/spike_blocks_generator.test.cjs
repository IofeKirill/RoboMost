const test=require('node:test'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process');
const generator=require('../resources/blocks/spike-generator.js'),catalog=require('../resources/blocks/spike-catalog.js');
const l=value=>({type:'literal',value}),e=(type,value)=>({type:'enum',enumType:type,value}),v=id=>({type:'variable',id}),cmd=(id,...args)=>({type:'command',id,args});
const p=(body=[],extra={})=>({version:1,controller:'SPIKE',variables:[],functions:[],body,...extra});
function parse(sources){const r=spawnSync(process.env.PYTHON||'python3',['-c','import ast,json,sys\nfor source in json.load(sys.stdin): ast.parse(source)'],{input:JSON.stringify(sources),encoding:'utf8'});assert.equal(r.status,0,r.stderr);}
test('all official SPIKE cards generate syntactically valid controller Python',()=>{
 const sources=[];for(const c of catalog.commands){const args=c.args.map(a=>catalog.enums[a.type]?e(a.type,a.default):l(a.default));const call=cmd(c.id,...args),result=generator.generate(p(c.output?[{type:'set',id:'result',value:call}]:[call],{variables:c.output?[{id:'result',name:'result'}]:[]}));assert.deepEqual(result.errors,[],c.id);assert.ok(!/RoboMost|#include|rcu\.|sensor\.Get|std::/.test(result.code),c.id);assert.ok(result.code.includes(c.name+'('),c.id);if(c.async)assert.ok(result.code.includes('await '+c.name));sources.push(result.code);}parse(sources);assert.equal(sources.length,39);
});
test('custom blocks, loops, named ports and parallel tasks use runloop and await',()=>{
 const ast=p([
  {type:'set',id:'result',value:{type:'procedure',id:'square',args:[l(3)]}},
  {type:'repeat',count:l(3),body:[cmd('motor.run',e('Port','LEFT_DRIVE'),v('result'))]},
 ],{variables:[{id:'result',name:'result'}],functions:[{id:'square',name:'Square',args:[{id:'x',name:'x'}],body:[{type:'returnValue',value:{type:'binary',op:'*',left:v('x'),right:v('x')}}]}],tasks:[{id:'2',body:[cmd('WaitSeconds',l(.02))]}]});
 const r=generator.generate(ast,{aliases:{LEFT_DRIVE:'port.B'}});assert.deepEqual(r.errors,[]);assert.match(r.code,/async def Square\(x\)/);assert.match(r.code,/await Square\(3\)/);assert.match(r.code,/LEFT_DRIVE = port.B/);assert.match(r.code,/await runloop.sleep_ms\(0\)/);assert.match(r.code,/runloop.run\(task2\(\), main\(\)\)|runloop.run\(main\(\), task2\(\)\)/);parse([r.code]);
 const stub=`import asyncio,sys,types
calls=[]
hub=types.ModuleType('hub');sys.modules['hub']=hub
hub.port=types.SimpleNamespace(**{chr(65+i):i for i in range(6)})
for n in ['button','light_matrix','motion_sensor','sound','light']:setattr(hub,n,types.SimpleNamespace())
for n in ['motor','motor_pair','runloop','color_sensor','distance_sensor','force_sensor','color','device']:sys.modules[n]=types.ModuleType(n)
async def sleep_ms(ms):calls.append(('sleep',ms));await asyncio.sleep(0)
async def gather(coros):await asyncio.gather(*coros)
sys.modules['runloop'].sleep_ms=sleep_ms
sys.modules['runloop'].run=lambda *coros:asyncio.run(gather(coros))
sys.modules['motor'].run=lambda port,speed:calls.append(('motor',port,speed))
`;
 const run=spawnSync(process.env.PYTHON||'python3',['-c',stub+r.code+"\nassert result==9\nassert len([c for c in calls if c[0]=='motor'])==3\nassert any(c==('sleep',20) for c in calls)\n"],{encoding:'utf8'});assert.equal(run.status,0,run.stderr);
});
test('invalid controller, ports and foreign firmware calls never return stale source',()=>{
 for(const ast of [p([],{controller:'EV3'}),p([cmd('SetMotorSpeed',l(1),l(50))]),p([cmd('motor.run',e('Port','OUT_A'),l(20))])]){const r=generator.generate(ast);assert.ok(r.errors.length);assert.equal(r.code,'');}
});
