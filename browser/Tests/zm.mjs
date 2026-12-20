// Compare streamed packet fields and replies with the desktop ZMROBO protocol.
import assert from 'node:assert/strict';
import {cat,Queue,le,long} from '../Web/ports.js';
import {encode,commands,binary,connectZm,sendZm} from '../Web/zm-ble.js';
assert.deepEqual([...encode('АБ')],[167,161,167,162]);
assert.throws(()=>encode('🤖'));
binary(cat(long(0x20020000),long(0x080e0001)),'M6');
binary(cat(long(0x24080000),long(0x081a0001)),'E7');
assert.throws(()=>binary(cat(long(0x20020000),long(0x080e0001)),'E7'));
globalThis.confirm=()=>true;
for(const model of ['E6','M6','E7']){
 let disconnected=0,uploaded=0,auth=0,reply,carry=cat(),n=0;
 const rx=Object.assign(new EventTarget(),{startNotifications:async()=>{},stopNotifications:async()=>{},properties:{notify:true,write:true}});
 const packet=x=>{
  for(const z of [cat(251,241,x.slice(0,3)),x.slice(3)]){
   const ev=new Event('characteristicvaluechanged');rx.value=new DataView(z.buffer);rx.dispatchEvent(ev)
  }
 };
 const tx={properties:{writeWithoutResponse:true},async writeValueWithoutResponse(buf){
  assert.ok(buf.length<=20);carry=cat(carry,buf);
  if(n){
   if(carry.length<n)return;
   assert.equal(carry.length,n);assert.equal(carry.reduce((a,b)=>a+b)&255,reply[8]);
   uploaded+=n;n=0;
   packet(cat(86,171,10,225,0,28,0,0,1,207))
  }else if(carry[0]===134){
   assert.equal(carry.length,20);assert.equal(carry[19],207);
   if(carry[4]===161)auth++;
   const r=carry.slice();r[5]=13;
   if(carry[4]===129)r.set(cat(model+'V123'),6);packet(r)
  }else if(carry[0]===86){
   if(carry.length<carry[2])return;
   assert.equal(carry.at(-1),207);const op=carry[5];
   if(op===26){
    assert.equal(new TextDecoder().decode(carry.slice(16,-1)),'test.py');
    assert.equal(carry[8],37)
   }else{reply=carry.slice();n=37}
   packet(cat(86,171,10,225,0,op,0,0,1,207))
  }else assert.deepEqual([...carry],[3]);
  carry=cat()
 }};
 Object.assign(rx,{writeValueWithResponse:tx.writeValueWithoutResponse});
 const device={name:model+'-RCU',gatt:{connect:async()=>({getPrimaryService:async()=>({getCharacteristic:async uuid=>{if(uuid.startsWith('0000ffe1'))return rx;if(model==='E6')throw Error('FFE1 only');return tx}})}),disconnect(){disconnected++}}};
 Object.defineProperty(globalThis,'navigator',{configurable:true,value:{bluetooth:{}}});
 await connectZm(device,()=>{},async(b,c)=>{
  assert.equal(model,b);
  await sendZm(c,{kind:'py',body:new Uint8Array(37).fill(90),filename:'test.py'},b,()=>{})
 });
 assert.equal(disconnected,1);assert.equal(uploaded,37);assert.equal(auth,model==='E7'?1:0);
 console.log('PASS',model,'GATT, version, approval, upload, disconnect')
}
for(const fail of [false,true]){
 let k=0,exit=0,chunk=false;
 const q=new Queue();
 const ch=commands(q,async buf=>{
  if(chunk){
   chunk=false;assert.equal(buf.length,k===0?4096:5);
   q.put(cat(86,171,10,225,0,28,0,k++,fail?0:1,207));return
  }
  if(buf[0]===134){if(buf[4]===135)exit++;buf[5]=13;q.put(buf)}
  else if(buf[0]===86){chunk=buf[5]===27;q.put(cat(86,171,10,225,0,buf[5],0,k,1,207))}
 });
 const run=ch.put('long.py',new Uint8Array(4101),()=>{});
 if(fail)await assert.rejects(run,/страниц/);else await run;
 assert.equal(k,fail?1:2);assert.equal(exit,1)
}
console.log('PASS page boundaries, negative ACK and mode restore')
