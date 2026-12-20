// Same transport as runtime/zmrobo/transport/bluetooth_protocol.py.
import {cat,check,wait,limit,ble,listen} from './ports.js';
const service='0000ffe0-0000-1000-8000-00805f9b34fb';
const command=op=>cat(0x86,0xab,20,0xe8,op,new Uint8Array(14),0xcf);
let gbk;
export function encode(text){
 if(/^[\x00-\x7f]*$/.test(text))return cat(text);
 if(!gbk){
  gbk=new Map();const dec=new TextDecoder('gbk');
  for(let hi=129;hi<=254;hi++)for(let lo=64;lo<=254;lo++){
   if(lo===127)continue;
   const ch=dec.decode(new Uint8Array([hi,lo]));
   if(ch.length===1&&ch!=='\ufffd'&&!gbk.has(ch))gbk.set(ch,[hi,lo])
  }
 }
 const out=[];
 for(const ch of text){
  if(ch.charCodeAt(0)<128)out.push(ch.charCodeAt(0));
  else{check(gbk.has(ch),'Bluetooth не поддерживает символ «'+ch+'» в GBK. Используй USB.');out.push(...gbk.get(ch))}
 }
 return new Uint8Array(out)
}
export function binary(bytes,board){
 const data=new DataView(bytes.buffer,bytes.byteOffset,bytes.byteLength);
 const e7=board==='E7',base=e7?0x081a0000:0x080e0000;
 check(['E6','M6','E7'].includes(board)&&bytes.length>=8&&bytes.length<=(e7?256:128)*1024,'Проверь размер файла программы C/C++.');
 const reset=data.getUint32(4,true);
 check(data.getUint32(0,true)===(e7?0x24080000:0x20020000)&&(reset&1)&&reset>=base&&reset<base+bytes.length,'Бинарный файл не подходит для '+board+'. Повтори сборку.')
}
export function commands(q,write){
 async function exchange(data,prefix,ms=8000,match=()=>true){
  q.flush();await write(data);const deadline=performance.now()+ms;let buf=cat();
  while(performance.now()<deadline){
   buf=cat(buf,await q.packet(deadline-performance.now()));
   for(let i=0;i+prefix[2]<=buf.length;i++){
    if(!prefix.every((b,j)=>buf[i+j]===b)||buf[i+prefix[2]-1]!==0xcf)continue;
    const frame=buf.slice(i,i+prefix[2]);
    if(match(frame))return frame
   }
   buf=buf.slice(1-prefix[2])
  }
  throw Error('Нет подтверждения от блока.')
 }
 const request=(op,ms)=>exchange(command(op),command(op).slice(0,5),ms);
 const ack=(data,op,n)=>exchange(data,[0x56,0xab,10,0xe1],8000,f=>f[5]===op&&(n==null||f[6]*256+f[7]===n));
 async function put(name,content,progress){
  const filename=encode(name);
  check(filename.length<=64&&/^[a-zA-Z_]\w*\.(py|bin)$/.test(name),'Проверь имя программы.');
  check(content.length>0&&(!name.endsWith('.py')||content.length<=12288),'Bluetooth поддерживает Python до 12 КиБ. Используй USB.');
  await write(cat(3));await wait(20);await write(cat(3));await wait(50);
  check([13,1].includes((await request(0x80))[5]),'Контроллер не подтвердил режим загрузки.');
  try{
   const t=new Date(),y=t.getFullYear(),n=content.length;
   const head=cat(0x56,0xab,17+filename.length,0xe1,0,0x1a,n>>16,n>>8,n,y>>8,y,t.getMonth()+1,t.getDate(),t.getHours(),t.getMinutes(),t.getSeconds(),filename,0xcf);
   check((await ack(head,0x1a))[8]===1,'Блок не принял имя файла.');
   for(let i=0;i*4096<n;i++){
    const chunk=content.subarray(i*4096,i*4096+4096);
    const header=cat(0x56,0xab,10,0xe1,0,0x1b,i>>8,i,chunk.reduce((a,b)=>a+b,0)&255,0xcf);
    check((await ack(header,0x1b,i))[8]===1&&(await ack(chunk,0x1c,i))[8]===1,'Блок отклонил страницу '+(i+1));
    progress(Math.min((i+1)*4096,n),n,'Передача '+name)
   }
   check((await request(0x87))[5]===13,'Блок не подтвердил выход из режима загрузки.')
  }catch(e){await request(0x87,2500).catch(()=>{});throw e}
 }
 return {request,put}
}
export async function connectZm(device,status,fn){
 return ble(service,async svc=>{
  const rx=await limit(svc.getCharacteristic(service.replace('ffe0','ffe1')));
  const writer=await limit(svc.getCharacteristic(service.replace('ffe0','ffe3'))).catch(()=>null);
  let tx=writer||rx;
  const writable=c=>c.properties.write||c.properties.writeWithoutResponse;
  check((rx.properties.notify||rx.properties.indicate)&&writable(tx),'Устройство не поддерживает нужные команды ZMROBO.');
  return listen(rx,async q=>{
   const channel=commands(q,async buf=>{
    for(let i=0;i<buf.length;i+=20){
     const chunk=buf.slice(i,i+20);
     await limit(tx.properties.writeWithoutResponse?tx.writeValueWithoutResponse(chunk):tx.writeValueWithResponse(chunk));
     await wait(5)
    }
   });
   const version=async()=>{
    const f=await channel.request(0x81,6000);
    const id=/(E6|M6|E7)V\d{3}/.exec(new TextDecoder().decode(f))?.[1];
    check(id,'Не удалось определить контроллер по версии прошивки.');return id
   };
   status('Определяем модель ZMROBO…');
   let model;
   if(!/E7/i.test(device.name)&&(/E6/i.test(device.name)||writable(rx))){
    try{model=await version()}catch(e){
     if(tx===rx||!writable(rx)||!e.message.includes('не отвечает'))throw e;
     tx=rx;model=await version()
    }
   }
   if(writer&&(model==='E7'||!model)){
    status('Подтверди подключение на экране контроллера.');
    check((await channel.request(0xa1,20000))[5]===13,'Контроллер отклонил подключение.')
   }
   return fn(model||await version(),channel)
  })
 },device)
}
export async function sendZm(channel,a,model,progress){
 const files=[];
 if(a.kind==='bin')binary(a.body,model);
 if(a.gyro){
  const r=await fetch('python/gyro_lib.py');check(r.ok,'Не найдена библиотека гироскопа.');
  files.push(['gyro_lib.py',encode(await r.text())])
 }
 files.push([a.filename,a.kind==='bin'?a.body:encode(new TextDecoder().decode(a.body))]);
 check(files.every(([n,b])=>!n.endsWith('.py')||b.length<=12288),'Для программы больше 12 КиБ используй USB.');
 if(!confirm('Остановить программу на '+model+' и записать '+files.map(x=>x[0]).join(', ')+'?\nФайлы с такими именами будут заменены.'))throw new DOMException('Отменено','AbortError');
 for(const [name,bytes] of files)await channel.put(name,bytes,progress);
 return model+' подтвердил запись по Bluetooth. Запусти '+a.filename+' на блоке.'
}
