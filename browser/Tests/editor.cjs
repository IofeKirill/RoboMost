module.exports=async(p,sleep,url)=>{
const assert=require('node:assert/strict');
await p.goto(url);await sleep(250);await p.click('[data-family="0"]');await p.click('#create .primary');
await p.waitForSelector('#tree summary');

await p.click('#tree details[data-name="Моторы"] summary');
await p.locator('#tree details[data-name="Моторы"] button').first().click();await p.click('#helpBody button:nth-of-type(1)');
await p.click('#hideHelp');await p.locator('#code .cm-content').click();await p.keyboard.press('Control+End');
await p.locator('#tree details[data-name="Моторы"] button').first().dblclick();
console.log(await p.innerText('#code'));assert.ok((await p.innerText('#code')).includes('import motor'));await p.keyboard.press('Control+z');
await p.click('#hideHelp');await p.click('#map');await p.click('#map');
await p.locator('#menuline summary').nth(2).click();await p.click('#theme');await sleep(150);

await p.locator('#code .cm-content').click();await p.keyboard.press('Control+a');await p.keyboard.insertText('import rcu\nprint(45)\n');
await p.selectOption('#target','M6');await p.waitForFunction(()=>document.querySelector('#cmdTitle').textContent.endsWith('M6'));
await p.click('#run');await p.waitForFunction(()=>document.querySelector('#console').textContent.includes('45'),null,{timeout:35000});
await p.waitForFunction(()=>document.querySelector('#stop').disabled);await p.click('#codeTab');
console.log('command insertion, undo, theme and M6 run',await p.innerText('#status'));
await p.click('#home');await p.setViewportSize({width:390,height:844});await p.reload();await sleep(250);
await p.click('[data-family="0"]');await p.selectOption('#controller','E7');await p.click('#create .primary');await p.waitForSelector('#code .cm-content');
await p.selectOption('#target','E6');await p.waitForFunction(()=>document.querySelector('#cmdTitle').textContent.endsWith('E6'));
await p.click('#connect');await p.selectOption('#method','ble');await p.click('#sendClose');await p.click('#home');
await p.setViewportSize({width:1270,height:850});await p.click('[data-family="6"]');await p.waitForFunction(()=>document.querySelector('#into3d').disabled===false,null,{timeout:40000});console.log('RoboForma ready');await p.click('#home');
await p.setInputFiles('#file','Examples/E7-RoboForma.robomost');await p.waitForFunction(()=>document.querySelector('#three').src.includes('simulator3d'),null,{timeout:20000});await p.waitForFunction(()=>document.querySelector('#three').contentWindow.RMWebScene&&document.querySelector('#run').disabled===false,null,{timeout:40000});await p.click('#codeTab');await p.selectOption('#target','M6');await p.waitForFunction(()=>document.querySelector('#cmdTitle').textContent.endsWith('M6'));
await p.keyboard.press('Control+s');await p.waitForFunction(()=>document.querySelector('#save').textContent==='Сохранено');
assert.deepEqual(await p.evaluate(async()=>{const {repository,pack,unpack}=await import('/projects.js');const d=(await repository.list())[0];const x=await unpack(await pack(d));return [x.controller,!!x.boardScenes?.E7?.scene3D,x.scene.robots[0].controller]}),['M6',true,'M6']);
console.log('PASS extra')

};
