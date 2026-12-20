module.exports=async (p,sleep,url)=>{
await p.addInitScript(()=>{
 const hid=new EventTarget();
 window.mode='ok';window.files={};window.closes=0;
 const device=new EventTarget();
 const utf=new TextDecoder();
 let ptr,total;
 Object.assign(device,{vendorId:0x0694,productId:5,open:async()=>{},close:async()=>{closes++},sendReport:async(id,raw)=>{
  if(id!==0||raw.length!==1024)throw Error('wrong report size');
  const op=raw[5],b=raw.slice(0,raw[0]+256*raw[1]+2);let code=0;
  if(op===0x92){ptr=utf.decode(b.slice(10,-1));total=new DataView(b.buffer).getUint32(6,true);files[ptr]=[]}
  else if(op===0x93){files[ptr].push(...b.slice(7));if(mode==='error')code=9;else if(files[ptr].length===total)code=8}
  const out=new Uint8Array(1028);
  out.set([6,0,b[2],b[3],code===9?5:3,op,code,4],4);
  const event=new Event('inputreport');event.data=new DataView(out.buffer,4,1024);device.dispatchEvent(event)
 }});
 hid.requestDevice=async options=>{
   if(!navigator.userActivation.isActive||options.filters[0].productId!==5)throw Error('gesture or PID');
   return [device]
 };
 Object.defineProperty(navigator,'hid',{value:hid})
});
await p.goto(url);
for(const [lang,code,mode] of [['python','','ok'],['cpp','#include "ev3.h"\n#include <vector>\nint main(){std::vector<int> v{2,3};Wait(v[0]);return 0;}','ok'],['basic','Program.Delay(1)','error']]){
 await p.click('[data-family="1"]');await p.selectOption('#controller','EV3');await p.selectOption('#kind',lang);
 await p.fill('#name','Test '+lang);await p.click('#create .primary');
 await p.waitForSelector('#uploadRobot');await p.locator('#code .cm-content').click();
 await p.waitForFunction(()=>!document.getElementById('uploadRobot').disabled);
 if(code){await p.locator('#code .cm-content').click();await p.keyboard.press('Control+a');await p.keyboard.insertText(code)}
 await p.evaluate(m=>window.mode=m,mode);
 await p.keyboard.press('F6');
 await p.waitForFunction(()=>!document.querySelector('#prepareSend').disabled,null,{timeout:45000});
 if(!await p.isVisible('#sendRobot'))throw Error(await p.innerText('#sendStatus'));
 await p.click('#sendRobot');await p.waitForFunction(()=>!document.querySelector('#sendRobot').disabled);
 const txt=await p.innerText('#sendStatus');console.log(lang,txt);
 if(txt.includes('подтвердил')!==(mode==='ok'))throw Error('status');
 await p.click('#sendClose');await p.click('#home');await sleep(100)
}
const out=await p.evaluate(()=>[closes,Object.entries(files).map(([k,v])=>[k,v.length,v.slice(0,4)])]);
console.log(JSON.stringify(out));if(out[0]!==3||!out[1].some(v=>v[1]>500000&&v[2][0]===127))throw Error('files');
await p.click('[data-family="3"]');await p.selectOption('#controller','NANO');await p.click('#create .primary');
await p.evaluate(()=>{
 const mem=new Uint8Array(32000);let address=0,controller;window.left=false;
 const port={open:async o=>{if(o.baudRate!==57600)throw Error('Nano speed')},close:async()=>{left=true},setSignals:async()=>{},
 readable:new ReadableStream({start(c){controller=c}}),
 writable:new WritableStream({write(b){
 const op=b[0];let out=[];
 if(op===117)out=[30,149,15];
 if(op===85)address=(b[1]+b[2]*256)*2;
 if(op===100)mem.set(b.slice(4,-1),address);
 if(op===116)out=mem.slice(address,address+b[2]);
 controller.enqueue(new Uint8Array([20,...out,16]))
 }})};
 Object.defineProperty(navigator,'serial',{value:{requestPort:async()=>port}})
});
await p.click('#uploadRobot');await p.waitForSelector('#sendRobot');await p.selectOption('#method','old');await p.click('#sendRobot');await p.waitForFunction(()=>!document.querySelector('#sendRobot').disabled);
const txt=await p.innerText('#sendStatus');console.log(txt);
if(!txt.includes('проверена')||!await p.evaluate(()=>left))throw Error('serial');


};
