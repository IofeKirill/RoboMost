import {cat,long,check,wait,serial} from './ports.js';
const be=n=>cat(n>>>8,n),xor=b=>b.reduce((a,x)=>a^x,0);
function stk1({send,q}){
 async function command(data,size=0,ms=2000){
  await send(cat(data,0x20));
  const reply=await q.take(size+2,ms);
  check(reply[0]===0x14&&reply[size+1]===0x10,'Загрузчик ATmega328P отклонил команду.');
  return reply.slice(1,-1)
 }
 return {
  sync:()=>command(0x30,0,180),
  enter:()=>command(0x50),
  signature:()=>command(0x75,3),
  address:addr=>command(cat(0x55,addr,addr>>8)),
  write:b=>command(cat(0x64,be(b.length),0x46,b)),
  read:n=>command(cat(0x74,be(n),0x46),n),
  leave:()=>command(0x51)
 }
}
function stk2({send,q}){
 let seq=0;
 async function command(body,ms=2200){
  seq=(seq+1)&255;
  const header=cat(0x1b,seq,be(body.length),14,body);
  await send(cat(header,xor(header)));
  const h=await q.take(5,ms),n=h[2]*256+h[3];
  check(h[0]===0x1b&&h[1]===seq&&h[4]===14&&n>=2&&n<=512,'Не получен заголовок STK500v2.');
  const packet=await q.take(n+1,ms);
  check(xor(h)===xor(packet)&&packet[0]===body[0]&&packet[1]===0,'Ошибка ответа загрузчика MEGA.');
  return packet.slice(2,-1)
 }
 return {
  sync:()=>command([1],230),
  enter:()=>command([0x10,200,100,25,32,0,0x53,3,0xac,0x53,0,0]),
  async signature(){
   const out=[];
   for(let i=0;i<3;i++){const r=await command([0x1b,4,0x30,0,i,0]);check(r.length===2&&!r[1]);out.push(r[0])}
   return out
  },
  address:addr=>command(cat(6,long(addr|0x80000000).reverse())),
  write:b=>command(cat(0x13,be(b.length),0xc1,10,0x40,0x4c,0x20,0,0,b)),
  async read(n){const data=await command(cat(0x14,be(n),0x20));check(data.length===n+1&&!data[n]);return data.slice(0,n)},
  leave:()=>command([0x11,1,1])
 }
}
export async function flash(io,board,a,progress){
 const mega=board==='MEGA',size=mega?256:128,expect=mega?[0x1e,0x98,1]:[0x1e,0x95,0xf],max={UNO:32256,NANO:30720,MEGA:253952}[board];
 check(a.kind==='avr'&&a.body.length>=16&&a.body.length<=max,'Программа не подходит для памяти платы.');
 const chip=mega?stk2(io):stk1(io);
 progress(0,1,'Синхронизация с загрузчиком');
 await io.port.setSignals({dataTerminalReady:false,requestToSend:false});await wait(55);
 await io.port.setSignals({dataTerminalReady:true,requestToSend:true});await wait(140);
 let synced=false;
 for(let i=0;i<10;i++){
  io.q.flush();
  try{await chip.sync();synced=true;break}catch(e){if(io.q.error)throw e;await wait(45)}
 }
 check(synced,'Загрузчик не ответил. Проверь плату и порт.'+(board==='NANO'?' Попробуй второй вариант загрузчика Nano.':''));
 await chip.enter();const sig=await chip.signature();
 check(expect.every((v,i)=>sig[i]===v),'Сигнатура микроконтроллера не совпала. Запись отменена.');
 const mem=new Uint8Array(Math.ceil(a.body.length/size)*size).fill(255);mem.set(a.body);
 for(let i=0;i<mem.length;i+=size){
  await chip.address(i/2);await chip.write(mem.slice(i,i+size));
  progress(i+size,mem.length*2,'Запись на '+board)
 }
 for(let i=0;i<mem.length;i+=size){
  await chip.address(i/2);const data=await chip.read(size);
  check(data.length===size&&data.every((v,k)=>v===mem[i+k]),'Ошибка проверки памяти с адреса '+i+'. Повтори загрузку.');
  progress(mem.length+i+size,mem.length*2,'Проверка памяти')
 }
 await chip.leave();return board+' · программа записана и проверена. Плата запускает скетч.'
}
export function arduino(board,method,a,progress,selected){
 return serial(board==='NANO'&&method==='old'?57600:115200,null,io=>flash(io,board,a,progress),
  ()=>confirm('Плата '+board+' будет сброшена. Скетч будет заменён и запущен. Приводы отключены?'),selected)
}
