const assert=require('node:assert/strict');
module.exports=async(p,sleep,url)=>{
 await p.addInitScript(()=>{
  window.picks=0;window.writes=[];window.saved={};
  window.showDirectoryPicker=async()=>{
   if(!navigator.userActivation.isActive)throw Error('no gesture');
   picks++;
   return {name:'E7-RCU',getFileHandle:async(name,options)=>{
    if(!options?.create&&!(name in saved))throw new DOMException('missing','NotFoundError');
    return {name,getFile:async()=>new Blob([saved[name]]),createWritable:async()=>({write:async data=>{saved[name]=data;writes.push(new DataView(data.buffer).getUint32(0,true))},close:async()=>{}})}
   }}
  };
  Object.defineProperty(navigator,'hid',{configurable:true,value:{getDevices:async()=>[{vendorId:0x694,productId:5,productName:'EV3 1'},{vendorId:0x694,productId:5,productName:'EV3 2'},{vendorId:1,productId:1,productName:'not ours'}]}});
  Object.defineProperty(navigator,'serial',{configurable:true,value:{getPorts:async()=>[{getInfo:()=>({bluetoothServiceClassId:'SPP'})},{getInfo:()=>({usbVendorId:0x2888,usbProductId:0x0200})}]}});
 });
 await p.goto(url);await sleep(250);
 await p.click('[data-family="0"]');await p.selectOption('#controller','E6');await p.selectOption('#kind','cpp');await p.click('#create .primary');
 await p.click('#uploadTop');await p.waitForSelector('#toFolder');
 await p.click('#toFolder');await p.waitForFunction(()=>document.querySelector('#sendName').textContent.startsWith('E7'));
 await p.waitForSelector('#toFolder');
 assert.equal(await p.inputValue('#target'),'E7');assert.deepEqual(await p.evaluate(()=>writes),[]);
 await p.click('#toFolder');await p.waitForFunction(()=>!document.querySelector('#sendClose').disabled);
 console.log('USB',await p.innerText('#sendStatus'));
 assert.deepEqual(await p.evaluate(()=>writes),[0x24080000]);assert.equal(await p.evaluate(()=>picks),1);
 await p.click('#sendClose');await p.click('#connect');await p.waitForSelector('#found option[value="0"]',{state:'attached'});await p.click('#toFolder');
 assert.equal(await p.evaluate(()=>picks),1);
 await p.click('#home');await p.click('[data-family="1"]');await p.selectOption('#controller','EV3');await p.click('#create .primary');
 await p.click('#connect');await p.waitForSelector('#found option[value="1"]',{state:'attached'});
 assert.equal(await p.inputValue('#found'),'-1');assert.equal(await p.locator('#found option').count(),3);
 await p.selectOption('#method','bt');await p.waitForFunction(()=>document.querySelector('#found').textContent.includes('Bluetooth'));
 assert.equal(await p.locator('#found option').count(),2);await p.click('#sendClose');
 console.log('PASS multiple HID grants, paired serial filter, disk selection and cross-target rebuild')
}
