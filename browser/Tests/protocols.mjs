// Run node Tests/protocols.mjs from test root.
import {cat,le,long,word,int,Queue} from '../Web/ports.js';
import {ev3,nxt} from '../Web/bricks.js';
import {prime,pbSerial,frame,unpack,crc32} from '../Web/spike.js';
import {flash} from '../Web/arduino.js';
import {iq2,crc16,vexCRC} from '../Web/vex.js';
import assert from 'node:assert/strict';
globalThis.confirm=()=>true;
let bytes=0;
const progress=(n,t)=>{assert(n<=t);bytes=n};
const data=n=>Uint8Array.from({length:n},(_,i)=>(i*31+73)%256);
const text=b=>new TextDecoder().decode(b);
async function testEV(hid,kind,fail=false){
 const q=new Queue(),files=new Map();let file,expect,close=0,dirs=0;
 const io={q,hid,send:async b=>{
  assert.equal(word(b),b.length-2);const op=b[5];let ack=0;
  if(op===0x9b){ack=dirs++?0:5}
  else if(op===0x92){expect=int(b,6);file=text(b.slice(10,-1));files.set(file,cat());ack=cat(0,7)}
  else if(op===0x93){assert.equal(b[6],7);const content=cat(files.get(file),b.slice(7));files.set(file,content);ack=cat(fail||content.length===expect?8:0,7)}
  else if(op===0x98)close++;
  else throw Error('bad EV3 opcode');
  const msg=cat(b.slice(2,4),3,op,ack),wire=cat(le(msg.length),msg);
  if(hid){const report=new Uint8Array(1024);report.set(wire);q.put(report)}
  else{q.put(wire.slice(0,1));q.put(wire.slice(1))}
 }};
 const body=kind==='rbf'?cat('LEGO',long(3012),data(3004)):cat(127,'ELF',data(14),40,0,data(7414));
 const tx=ev3(io,{kind,body,stem:'Test'},progress);
 if(fail)return assert.rejects(tx,/раньше/);
 assert((await tx).includes('RMW_Test_2'));
 const rbf=files.get('../prjs/RMW_Test_2/RMW_Test_2.rbf');
 assert.equal(int(rbf,4),rbf.length);assert.equal(close,0);
 if(kind==='elf'){assert.deepEqual(files.get('../prjs/RMW_Test_2/program.elf'),body);assert(text(rbf).includes('/prjs/RMW_Test_2'))}
 else assert.deepEqual(rbf,body)
}
await testEV(true,'rbf');await testEV(false,'elf');await testEV(true,'rbf',true);
console.log('PASS EV3 HID + BT, collision, native launcher, early EOF');
async function testNXT(fail){
 const body=cat('MindstormsNXT',data(600));let buf=cat(),closed=false,dup=true;
 const tx=nxt(async b=>{
  assert.equal(b[0],1);const op=b[1];
  if(op===0x88)return cat(2,op,0,1,1,1,1);
  if(op===0x81){if(dup){dup=false;return cat(2,op,143)}assert.equal(int(b,22),body.length);assert(text(b).includes('Test_2.rxe'));return cat(2,op,0,9)}
  assert.equal(b[2],9);if(op===0x83){buf=cat(buf,b.slice(3));return cat(2,op,0,9,le(fail?0:b.length-3))}
  assert.equal(op,0x84);closed=true;return cat(2,op,0,9)
 },{kind:'rxe',body,stem:'Test'},progress);
 if(fail)await assert.rejects(tx);else{await tx;assert.deepEqual(buf,body)}assert(closed)
}
await testNXT(false);await testNXT(true);console.log('PASS NXT raw packet upload + short write');
async function testAVR(board,fail){
 const mega=board==='MEGA',q=new Queue(),body=data(mega?131237:1087),mem=new Uint8Array(body.length+256);let addr=0,writes=0,leave=false;
 const tx=flash({q,port:{setSignals:async()=>{}},send:async b=>{
  let reply=cat(),pkt=mega?b.slice(5,-1):b.slice(0,-1);
  const c=pkt[0];
  if(mega)assert.equal(b.reduce((a,x)=>a^x),0);else assert.equal(b.at(-1),32);
  if([0x75,0x1b].includes(c)){
   let sig=mega?[30,152,1]:[30,149,15];if(fail==='sig')sig[1]=0;
   reply=mega?cat(sig[pkt[4]],0):cat(sig)
  }else if(c===(mega?6:0x55))addr=(mega?(int(pkt.slice(1).reverse())&0x7fffffff):word(pkt,1))*2;
  else if(c===(mega?0x13:0x64)){writes++;mem.set(pkt.slice(mega?10:4),addr)}
  else if(c===(mega?0x14:0x74)){reply=cat(mem.slice(addr,addr+pkt[1]*256+pkt[2]),mega?[0]:[]);if(fail==='read')reply[2]^=1}
  else if(c===(mega?0x11:0x51))leave=true;
  else assert((mega?[1,16]:[48,80]).includes(c));
  if(mega){const n=reply.length+2,r=cat(27,b[1],n>>8,n,14,c,0,reply);q.put(cat(r,r.reduce((a,x)=>a^x)))}
  else q.put(cat(20,reply,16))
 }},board,{kind:'avr',body},progress);
 if(fail){await assert.rejects(tx);if(fail==='sig')assert(!writes);assert(!leave)}
 else{await tx;assert(leave);assert.deepEqual(mem.slice(0,body.length),body)}
}
for(const b of ['UNO','NANO','MEGA'])await testAVR(b);
await testAVR('NANO','sig');await testAVR('MEGA','read');
console.log('PASS STK500v1/v2, all AVR boards, high address, signature + readback failures');
for(let n=0;n<600;n++)assert.deepEqual(unpack(frame(data(n)).slice(0,-1)),data(n));
assert.equal(crc32(cat('12345678')),0x9ae0daaf);
const q=new Queue(),py=data(411);let rx=cat(),wire=cat(),crc=0;
await prime({q,bluetooth:true,send:async b=>{
 wire=cat(wire,b);if(wire.at(-1)!==2)return;
 const m=unpack(wire.slice(0,-1));wire=cat();
 if(m[0]===0){q.put(frame(cat(1,1,0,le(1),3,2,le(100),le(128),le(128),le(87),le(0))));return}
 if(m[0]===70)assert.equal(m[1],7);
 else if(m[0]===12)assert.equal(int(m,m.length-4),crc32(py));
 else{assert.equal(m[0],16);const block=m.slice(7);rx=cat(rx,block);crc=crc32(block,crc);assert.equal(int(m,1),crc);assert.equal(word(m,5),block.length)}
 q.put(frame(cat(m[0]+1,0)))
}},{body:py,kind:'py',slot:7},progress);
assert.deepEqual(rx,py);
let mpy=cat(),commit=false;
await pbSerial({q,send:async b=>{
 const m=unpack(b.slice(0,-1));
 if(m[0]===3)q.put(frame(cat(m,m[1]===1?cat(1,le(919),le(129),le(0)):cat(le(20),long(2),long(65535),3))));
 if(m[0]===1)q.put(frame(cat(2,0,long(0),0,1)));
 if(m[0]===2){
  if(m[2]===4){assert.equal(int(m,3),mpy.length);mpy=cat(mpy,m.slice(7))}
  if(m[2]===3&&int(m,3)===py.length)commit=true;
  q.put(frame(cat(1,m[1],long(0))))
 }
}},{kind:'mpy',body:py},progress);
assert.deepEqual(mpy,py);assert(commit);console.log('PASS SPIKE Prime COBS, CRC and Pybricks serial');
assert.equal(crc16(cat([201,54,184,71,86,18,1,3])),0x5651);assert.equal(vexCRC(cat('from vex import *\n')),0x3066a6a4);
for(const python of [true,false]){
 let file,addr,init,linked=false,files=0;
 const body=cat(python?'from vex import *\n':'XVQ2',data(1441));
 await iq2({q,send:async b=>{
  if(b[4]!==86){q.put(cat(170,85,b[4],8,1,2,3,4,0,32,0,0));return}
  assert.equal(crc16(b),0);let ret=cat();
  const cmd=b[5],msg=b.slice(b[6]&128?8:7,-2);
  if(cmd===17){init=msg;file=cat();addr=int(msg,8);ret=cat(le(512),long(0),long(0))}
  else if(cmd===19){assert.equal(int(msg),addr+file.length);file=cat(file,msg.slice(4))}
  else if(cmd===21){linked=true;assert(text(msg).includes('python_vm.bin'))}
  else{assert.equal(cmd,18);file=file.slice(0,int(init,4));assert.equal(vexCRC(file),int(init,12));
    if(files++)assert.deepEqual(file,body);else assert(text(file).includes('slot = "2"'))}
  const msg2=cat(170,85,86,ret.length+4,cmd,118,ret),c=crc16(msg2);q.put(cat(msg2,c>>8,c))
 }},{kind:python?'py':'vex',stem:'test',slot:3,body},progress);
 assert.equal(files,2);assert.equal(linked,python)
}
console.log('PASS VEX IQ2 binary / Python program, slot name, CRC, VM link');

