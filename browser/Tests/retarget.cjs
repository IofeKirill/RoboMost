const assert=require('node:assert/strict');
module.exports=async(p,sleep,url)=>{
 await p.goto(url);await sleep(250);
 const choose=async b=>{
  await p.waitForFunction(()=>!document.querySelector('#target').disabled);
  await p.selectOption('#target',b);
  await p.waitForFunction(b=>document.querySelector('#meta').textContent.startsWith(b)&&!document.querySelector('#target').disabled,b);
 };
 const home=async()=>{await p.click('#home');await p.waitForSelector('#start')};
 const text=()=>p.locator('#code .cm-line').allTextContents();
 const save=async()=>{
  await p.click('#menuline summary >> nth=0');await p.click('#save');
  await p.waitForFunction(()=>document.querySelector('#save').textContent==='Сохранено')
 };
 const read=async()=>p.evaluate(async()=>{
  const {repository,pack,unpack}=await import('/projects.js');
  const doc=(await repository.list())[0];const payload=await unpack(await pack(doc));
  return {code:payload.code,model:payload.controller,manifest:payload.original.project.programControllers,robot:payload.scene.robots[0].controller,visual:payload.visual?.controller}
 });
 for(const k of ['python','cpp','c']){
  await p.click('[data-family="0"]');await p.selectOption('#controller','E6');await p.selectOption('#kind',k);await p.click('#create .primary');
  await p.waitForSelector('#code .cm-content');
  if(k==='python'){
   assert.deepEqual((await text()).join('\n').trim(),'import rcu\n\ndef task1():\n    pass\n\ntask1()');
   await p.click('#ports');await p.selectOption('#cfgsonar','8');await p.click('#acceptConfig');
   await p.click('#memory');await p.fill('#cfgcells','{"3":123}');await p.click('#acceptConfig')
  }
  await p.locator('#code .cm-content').click();await p.keyboard.press('Control+End');await p.keyboard.insertText(k==='python'?'\n# Sensor 8\nprint(654321)':'\n// Motor 6');
  const orig=await text();
  for(const model of ['M6','E7','E6','M6']){
   await choose(model);
   assert.deepEqual(await text(),orig);
   await p.waitForFunction(b=>document.querySelector('#cmdTitle').textContent.endsWith(b),model);
   if(k==='python'&&model==='E6')assert.equal(await p.inputValue('#sonar'),'8');
   if(k==='python')assert.equal(await p.inputValue('#cells'),'{"3":123}');
   await save();const r=await read();
   assert.equal(r.model,model);assert.equal(r.robot,model);assert.deepEqual(Object.values(r.manifest),[model]);
   assert.equal(r.code.trim(),orig.join('\n').trim())
  }
  await home();await p.locator('#recent .line button').first().click();await p.waitForSelector('#code .cm-content');assert.deepEqual(await text(),orig);assert.equal(await p.inputValue('#target'),'M6');await home();
  console.log(k,'E6 → M6 → E7 → E6 → M6, saved and restored')
 }
 for(const name of ['E6-M1-M3.zmblocks','E6-Drive.rmdiagram']){
  await p.setInputFiles('#file','Examples/'+name);
  await p.waitForSelector('#target');
  const visual=async()=>p.evaluate(()=>{const e=document.getElementById('visual').contentWindow.RoboMostEditor;const r=e.compile();return [e.project().controller,r.source||r.code]});
  await p.waitForFunction(()=>!document.querySelector('#target').disabled);const before=await visual();
  for(const b of ['M6','E7','E6']){
   await choose(b);await sleep(180);const result=await visual();
   console.log(name,b,result[0],result[1]?.length);assert.equal(result[0],b);
   assert.ok(result[1]?.includes('SetMotor')||result[1]?.includes('SetMove')||result[1]?.includes('SetWait'));
   if(b==='E6')assert.equal(result[1],before[1]);await save();assert.equal((await read()).visual,b)
  }
  await home()
 }
 await p.setInputFiles('#file','Examples/E6-Grid.robomost');await p.waitForSelector('#target');
 const source=await text();await choose('M6');await save();assert.deepEqual(await text(),source);assert.equal((await read()).model,'M6');
 await home();
}
