import {cat,wait,serial,check} from './ports.js';
import {connectZm,commands,encode} from './zm-ble.js';
import {phone,chooseDevice,remember} from './devices.js';
import {modal,pick,tag,button} from './controls.js';
export async function play(ch,model,source,usb,signal,out){
 const {write,q,request,exchange}=ch,content=encode(source);
 check(content.length&&content.length<=12288,'Для запуска используй программу Python до 12 КиБ.');
 check(!content.some(n=>n<9||n>13&&n<32),'В программе есть недопустимые управляющие символы.');
 let active=false,started=false;
 const cancel=()=>{if(signal.aborted)throw new DOMException('Остановлено','AbortError')};
 async function prompt(data,end,echo='',ms=5000,stopping=false){
  if(!stopping)cancel();q.flush();await write(data);const until=performance.now()+ms;let s='';
  while(performance.now()<until){
   if(!stopping)cancel();
   s+=new TextDecoder('latin1').decode(await q.packet(Math.max(1,until-performance.now())));
   if(s.endsWith(end)&&s.includes(echo))return s;
   check(s.length<65536,'Контроллер не перешёл в режим Python.')
  }
  throw Error('Нет приглашения Python от контроллера.')
 }
 const stop=async()=>{
  await write(cat(3));await wait(50);await write(cat(3));await wait(100);
  await prompt(cat(2),'>>> ','',2500,true);
  await prompt(cat('import rcu; rcu.SetRcuStop()\r\n'),'>>> ','rcu.SetRcuStop()',2500,true)
 };
 try{
  cancel();
  if(usb){
   const f=cat(0x86,0xab,20,0xe8,0x80,0x10,new Uint8Array(13),0xcf);
   const id=new TextDecoder().decode((await exchange(f,f.slice(0,5),5000)).slice(6,18));
   check(id.includes('USB')&&id.includes(model),'Выбранный порт не подтвердил режим USB COM для '+model+'. Проверь модель и порт.')
  }else{
   await request(0x90,3000).catch(e=>{if(q.error)throw e});await wait(50);cancel();await request(0x87);await wait(50)
  }
  active=true;await write(cat(3));await wait(200);
  await prompt(cat('import rcu\r\n'),'>>> ','import rcu');
  await write(cat(0x86,0xab,20,0xee,0xef,new Uint8Array(14),0xcf));await wait(50);
  await prompt(cat(1),'\r\n>','raw REPL');
  let code=content;
  if(model==='E6'&&code.length>2048){
   async function raw(s,match){await write(cat(s+'\n'));const r=await prompt(cat(4),'>','OK');check(r.replace(/\r|\n|\x04/g,'')==='OK'+match+'>','Ошибка проверки части программы на E6.')}
   await raw('_rm_buf=bytearray();print(0)','0');let sum=0;
   for(let i=0;i<content.length;i+=192){
    cancel();const part=content.slice(i,i+192);
    const bytes=Array.from(part,n=>{sum+=n;return '\\x'+n.toString(16).padStart(2,'0')}).join('');
    await raw("_rm_buf.extend(b'"+bytes+"');print(len(_rm_buf),sum(_rm_buf))",(i+part.length)+' '+sum)
   }
   code=cat("exec(bytes(globals().pop('_rm_buf')))\n")
  }
  for(let i=0;i<code.length;i+=512){cancel();await write(code.slice(i,i+512));await wait(20)}
  cancel();q.flush();await write(cat(4));
  let dec=new TextDecoder('gbk'),head='',parts=0,t=performance.now();
  while(!signal.aborted){
   if(!started&&performance.now()-t>7500)throw Error('Блок не подтвердил запуск.');
   if(q.error)throw q.error;
   if(!q.size){await wait(35);continue}
   let text=dec.decode(await q.take(Math.min(q.size,4096)),{stream:true});
   if(!started){head+=text;let i=head.indexOf('OK');if(i<0)continue;text=head.slice(i+2);started=true;out('Выполняется · '+model+'\n')}
   for(let part of text.split(/(\x04)/)){
    if(part==='\x04'){if(++parts===2){out('\nЗавершено\n');return}}
    else if(part){if(parts&&part.trim()==='>'){out('\nЗавершено\n');return}out(part)}
   }
  }
 }finally{
  if(active){try{await stop();out('Блок подтвердил остановку.\n')}catch{out('Нет подтверждения остановки. Проверь блок и при необходимости останови его вручную.\n')}}
 }
}
let session;
export function debugRobot(data,log){
 if(session)return;
 const {dlg,box}=modal('Отладка на роботе · '+data.controller);
 const method=pick(phone()?[['ble','Bluetooth']]:[['ble','Bluetooth'],['com','USB COM']],'ble');
 const status=tag('p','Программа запустится на реальном блоке. Освободи место для движения робота. Во время запуска держи вкладку открытой.');
 const output=tag('pre',null,'debugOut'),start=button('Запустить на блоке',go),cancel=button('Стоп',()=>session?.abort());
 cancel.disabled=true;const row=tag('section',null,'row');row.append(method,start,cancel);box.append(row,status,output);
 const interrupt=()=>session?.abort();window.addEventListener('pagehide',interrupt);
 dlg.oncancel=e=>{if(session){e.preventDefault();interrupt()}};dlg.querySelector('nav button').onclick=()=>session?interrupt():dlg.close();
 dlg.addEventListener('close',()=>window.removeEventListener('pagehide',interrupt));
 function print(s){output.textContent=(output.textContent+s).slice(-18000);log(s);output.scrollTop=output.scrollHeight}
 async function go(){
  if(session)return;
  const ctrl=session=new AbortController(),mode=method.value;
  method.disabled=start.disabled=true;cancel.disabled=false;output.textContent='';status.textContent='Подключение…';
  let device;const lost=()=>ctrl.abort();
  try{
   if(mode==='ble'){
    device=await chooseDevice(data.controller,'ble',false);
    device.addEventListener('gattserverdisconnected',lost);
    await connectZm(device,s=>status.textContent=s,async(model,ch)=>{
     check(model===data.controller,'Подключён '+model+'. Выбери его в программе перед запуском.');remember(model,'ble',device,model);
     status.textContent='Bluetooth · '+model;await play(ch,model,data.source,false,ctrl.signal,print)
    })
   }else{
    check(!phone(),'На телефоне доступен Bluetooth.');
    await serial(115200,null,({q,send})=>{status.textContent='USB COM · '+data.controller;return play(commands(q,send),data.controller,data.source,true,ctrl.signal,print)})
   }
   status.textContent=ctrl.signal.aborted?'Сеанс прерван':'Сеанс завершён'
  }catch(e){status.textContent=e.name==='AbortError'?'Остановлено':e.message;print(status.textContent+'\n')}
  finally{device?.removeEventListener('gattserverdisconnected',lost);session=null;start.disabled=method.disabled=false;cancel.disabled=true}
 }
}
