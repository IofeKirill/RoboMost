import {cat,le,long,word,int,serial,ble,listen,limit,bytes,check,wait} from './ports.js';
const primeService='0000fd02-0000-1000-8000-00805f9b34fb',pbService='c5f50001-8280-46da-89f4-6d8051e4aeef';
export function frame(msg){
 const out=[];let start=0;
 for(let i=0;i<msg.length;i++){
  const n=i-start;
  if(msg[i]<3){out.push(3+84*msg[i]+n,...msg.subarray(start,i));start=i+1}
  else if(n===83){out.push(255,...msg.subarray(start,i+1));start=i+1}
 }
 out.push(msg.length-start+3,...msg.subarray(start));return cat(Uint8Array.from(out,v=>v^3),2)
}
export function unpack(raw){
 const data=Uint8Array.from(raw,v=>v^3),out=[];
 for(let i=0;i<data.length;){
  const c=data[i++];check(c>=3,'Неверный кадр SPIKE.');
  const end=i+(c===255?84:(c-3)%84);check(end<=data.length,'Неполный кадр SPIKE.');
  out.push(...data.subarray(i,end));if(c!==255&&end<data.length)out.push(Math.floor((c-3)/84));i=end
 }
 return Uint8Array.from(out)
}
export function crc32(b,seed=0){
 let c=~seed;
 for(let i=0;i<Math.ceil(b.length/4)*4;i++){
  c^=b[i]||0;
  for(let j=0;j<8;j++)c=c>>>1^(c&1?0xedb88320:0)
 }
 return ~c>>>0
}
function frames(q){
 const normal=[],urgent=[];let priority=false;
 return async checkFrame=>{
  const until=performance.now()+8000;
  while(performance.now()<until){
   const [x]=await q.take(1,until-performance.now());
   if(x===1){priority=true;urgent.length=0;continue}
   const part=priority?urgent:normal;
   if(x!==2){check(part.length<66400);part.push(x);continue}
   priority=false;const msg=unpack(part);part.length=0;
   if(msg.length&&checkFrame(msg))return msg
  }
  throw Error('Нет подтверждения от SPIKE.')
 }
}
export async function prime({send,q,bluetooth},a,progress){
 const {slot,body}=a;
 check(a.kind==='py'&&Number.isInteger(slot)&&slot>=0&&slot<20);
 const receive=frames(q);let packet=20,running=false;
 async function exchange(b){
  const wire=frame(b);
  for(let i=0;i<wire.length;i+=packet){
   await limit(send(wire.slice(i,i+packet)));if(!bluetooth)await wait(25)
  }
  const msg=await receive(data=>{
   if(data[0]===0x20&&data.length===2)running=data[1]===0;
   return data[0]===b[0]+1
  });
  if(b[0])check(msg.length===2&&(msg[1]===0||b[0]===0x46&&msg[1]===1),'SPIKE отклонил команду '+b[0]+' (код '+msg[1]+').');
  return msg
 }
 const info=await exchange(cat(0));
 check(info.length===17&&word(info,15)===0,'Для SPIKE App 3 выбери SPIKE Prime.');
 packet=Math.min(word(info,9),bluetooth?20:65535);
 const chunk=Math.floor(Math.min(word(info,13),word(info,11)-7)/4)*4;
 check(packet>0&&word(info,11)>=20&&chunk>=4);
 check(!running,'Останови программу на хабе.');
 if(!confirm('Стереть содержимое ячейки '+slot+' SPIKE Prime и записать новую программу?'))throw new DOMException('Отменено','AbortError');
 await exchange(cat(0x46,slot));
 await exchange(cat(12,'program.py',0,slot,long(crc32(body))));
 let crc=0;
 for(let i=0;i<body.length;i+=chunk){
  const b=body.slice(i,i+chunk);crc=crc32(b,crc);
  await exchange(cat(16,long(crc),le(b.length),b));progress(i+b.length,body.length,'Передача на SPIKE Prime')
 }
 return 'SPIKE Prime подтвердил запись в ячейку '+slot+'.'
}
async function pbUpload(identity,caps,status,write,a,progress){
 const size=Math.min(word(caps)-5,507),slots=caps[10]||0,slot=slots?status[6]:0;
 check(identity.length===7&&identity[0]===1&&word(identity,1)===0x397&&[[129,0],[129,1],[129,2],[131,0]].some(([m,r])=>m===word(identity,3)&&r===word(identity,5)),'Выбери хаб LEGO с Pybricks.');
 check(caps.length>=10&&size>0&&(int(caps,2)&0x26)&&a.kind==='mpy'&&a.body.length<=int(caps,6),'Проверь версию Pybricks и размер программы.');
 check(status.length>=5&&!(int(status,1)&64),'Останови текущую программу на хабе.');
 check(!slots||slot<slots,'Выбери ячейку на хабе.');
 if(!confirm('Заменить программу Pybricks'+(slots?' в ячейке '+slot:'')+'?'))throw new DOMException('Отменено','AbortError');
 await write(cat(3,long(0)));
 for(let i=0;i<a.body.length;i+=size){
  const b=a.body.slice(i,i+size);await write(cat(4,long(i),b));progress(i+b.length,a.body.length,'Передача на Pybricks')
 }
 await write(cat(3,long(a.body.length)));return 'Pybricks подтвердил запись программы.'
}
export async function pbSerial({send,q},a,progress){
 const recv=frames(q);
 async function read(selector,i){
  const header=cat(3,selector,le(i));await send(frame(header));
  return (await recv(d=>header.every((v,n)=>v===d[n]))).slice(4)
 }
 const id=await read(1,0x2a50),caps=await read(2,3);
 await send(frame(cat(1,1)));
 const status=(await recv(d=>d[0]===2&&d[1]===0)).slice(1);
 let tag=0;
 const write=async b=>{
  tag=(tag+1)&255;await send(frame(cat(2,tag,b)));
  const d=await recv(d=>d[0]===1&&d[1]===tag);
  check(d.length===6&&int(d,2)===0,'Хаб Pybricks отклонил запись.')
 };
 return pbUpload(id,caps,status,write,a,progress)
}
export function spike(method,a,progress,selected){
 const pb=a.kind==='mpy';
 if(method==='usb')return serial(115200,(pb?[9,13,16]:[9]).map(usbProductId=>({usbVendorId:0x0694,usbProductId})),io=>(pb?pbSerial:prime)(io,a,progress),null,selected);
 if(!pb)return ble(primeService,async service=>{
  const tx=await service.getCharacteristic(primeService.replace('-0000-','-0001-'));
  const rx=await service.getCharacteristic(primeService.replace('-0000-','-0002-'));
  return listen(rx,q=>prime({q,bluetooth:true,send:b=>tx.writeValueWithoutResponse(b)},a,progress))
 },selected);
 return ble(pbService,async(service,gatt)=>{
  const info=await gatt.getPrimaryService('device_information');
  const id=bytes(await (await info.getCharacteristic('00002a50-0000-1000-8000-00805f9b34fb')).readValue());
  const caps=bytes(await (await service.getCharacteristic(pbService.replace('0001-','0003-'))).readValue());
  const cmd=await service.getCharacteristic(pbService.replace('0001-','0002-'));
  return listen(cmd,async q=>{
   for(let i=0;i<20;i++){const d=await q.packet();if(d[0]===0)return pbUpload(id,caps,d,b=>limit(cmd.writeValueWithResponse(b)),a,progress)}
   throw Error('Pybricks не сообщил состояние хаба.')
  })
 },selected)
}
