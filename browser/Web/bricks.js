import {cat,le,long,word,int,check,serial,nxtUsb,hid} from './ports.js';
const utf=new TextDecoder();
function requireAck(label,code){
 const ev=['','Не найден файл или путь','Файл ещё не готов','Файл повреждён','Слишком много открытых файлов','Нет доступа к файлу','Неверный путь','Имя занято','Неожиданный конец файла','EV3 отклонил размер файла. Проверь свободное место','Неизвестная ошибка EV3','Недопустимое имя файла','Недопустимое соединение'];
 const nxt={129:'Нет места для файла',130:'Файл не найден',131:'Файл закончился',132:'Недостаточно места',135:'Файл уже закрыт',139:'Файл занят',143:'Имя файла занято'};
 if(code!==0)throw Error(label+' · '+((label.includes('EV3')?ev:nxt)[code]||'Ошибка ответа')+(code==null?'':' (0x'+code.toString(16)+')'))
}
function launcher(menu){
 check(/^RMW_[a-zA-Z0-9_]{1,22}$/.test(menu));
 const cd="cd '/home/root/lms2012/prjs/"+menu+"' || exit 1; ";
 const system=s=>cat(0x60,0x84,s,0,0x40);
 const start=system(cd+'chmod +x ./program.elf || exit 1; nohup ./program.elf </dev/null >./output.log 2>&1 & echo $! >./program.pid');
 const status=system(cd+'p=$(cat ./program.pid 2>/dev/null); e=$(pwd -P)/program.elf; test -n "$p" && test "$(readlink "/proc/$p/exe")" = "$e"');
 const poll=cat(0x85,0x82,100,0,0x44,0x86,0x44,status,0x6e,0x40,0,0x83);
 const code=cat(start,0x72,0x40,0,0x83,long(poll.length+4),poll,long(-poll.length-4),10);
 return cat('LEGO',long(28+code.length),le(104),le(1),long(0),long(28),long(0),long(8),code)
}
async function serialPacket(q,max=1024){
 const n=word(await q.take(2));check(n>=3&&n<=max,'Неверный формат ответа. Проверь выбранный порт.');
 return q.take(n)
}
export async function ev3(io,a,progress){
 const {q,send,hid}=io;
 let seq=0;
 const ask=async(op,...body)=>{
  const id=++seq&65535,packet=cat(le(id),1,op,...body);
  await send(cat(le(packet.length),packet));
  for(let tries=0;tries<8;tries++){
   let x;
   if(hid){
    const raw=await q.packet();const n=word(raw);
    check(n>=5&&n+2<=raw.length,'EV3 вернул неполный пакет USB.');x=raw.slice(2,n+2)
   }else x=await serialPacket(q);
   if(word(x)!==id)continue;
   check(x.length>=5&&[3,5].includes(x[2])&&x[3]===op&&(x[2]===3||x[4]!==0),'Неожиданный ответ EV3.');
   return x.slice(4)
  }
  throw Error('EV3 не подтвердил команду.')
 };
 check(a.kind==='elf'?a.body[0]===127&&utf.decode(a.body.slice(1,4))==='ELF'&&word(a.body,18)===40:
  a.kind==='rbf'&&utf.decode(a.body.slice(0,4))==='LEGO'&&int(a.body,4)===a.body.length,'Неверная программа EV3.');
 let menu,dir;
 for(let i=0;i<32;i++){
  menu='RMW_'+a.stem.slice(0,16)+(i?'_'+(i+1):'');dir='../prjs/'+menu;
  const [code]=await ask(0x9b,dir,0);
  if(!code)break;
  if(code!==5&&code!==7)requireAck('Создание папки EV3',code);
  if(i===31)throw Error('EV3 не дал создать папку. Проверь память или измени имя программы.')
 }
 const files=a.kind==='elf'?[['program.elf',a.body],[menu+'.rbf',launcher(menu)]]:[[menu+'.rbf',a.body]];
 let done=0;const total=files.reduce((s,f)=>s+f[1].length,0);
 for(const [name,bytes] of files){
  const [status,h]=await ask(0x92,long(bytes.length),dir+'/'+name,0);
  requireAck('Открытие файла EV3',status);check(h!=null&&h!==255);
  let open=true;
  try{
   for(let p=0;p<bytes.length;){
    const b=bytes.slice(p,p+(hid?900:480)),[reply,handle]=await ask(0x93,h,b);
    if(reply===8)open=false;else requireAck('Запись на EV3',reply);
    check(handle==null||handle===h||(!open&&handle===255),'EV3 подтвердил другой файл.');
    p+=b.length;check(open||p===bytes.length,'EV3 закрыл файл раньше времени.');
    progress(done+=b.length,total,'Запись на EV3')
   }
   if(open){const [code]=await ask(0x98,h);open=false;requireAck('Закрытие файла EV3',code)}
  }finally{if(open)await ask(0x98,h).catch(()=>{})}
 }
 return 'EV3 подтвердил запись. Открой на блоке папку '+menu+'.'
}
export async function nxt(transfer,a,progress){
 check(a.kind==='rxe'&&utf.decode(a.body.slice(0,13))==='MindstormsNXT','Неверная программа NXT.');
 async function cmd(op,...args){
  const r=await transfer(cat(1,op,...args));
  check(r.length>=3&&r[0]===2&&r[1]===op,'Проверь, выбран ли NXT.');return r.slice(2)
 }
 const fw=await cmd(0x88);requireAck('Проверка NXT',fw[0]);check(fw.length>=5);
 let name,h;
 for(let n=0;n<32;n++){
  name=a.stem.slice(0,12)+(n?'_'+(n+1):'')+'.rxe';
  const file=new Uint8Array(20);file.set(cat(name));
  const result=await cmd(0x81,file,long(a.body.length));
  if(result[0]===0x8f)continue;
  requireAck('Открытие файла NXT',result[0]);h=result[1];break
 }
 check(h!=null&&h!==255,'Невозможно создать файл NXT. Проверь имя и свободную память.');
 try{
  for(let p=0;p<a.body.length;){
   const b=a.body.slice(p,p+58),r=await cmd(0x83,h,b);
   requireAck('Запись NXT',r[0]);check(r[1]===h&&word(r,2)===b.length,'NXT не подтвердил запись всех данных.');
   p+=b.length;progress(p,a.body.length,'Запись на NXT')
  }
 }finally{
  const ack=await cmd(0x84,h);requireAck('Закрытие файла NXT',ack[0]);check(ack[1]===h)
 }
 return 'NXT подтвердил запись '+name+'.'
}
export function brain(board,method,a,progress,selected){
 check(['EV3','NXT'].includes(board));
 if(board==='EV3')return method==='hid'?hid(io=>ev3(io,a,progress),selected):serial(115200,null,io=>ev3(io,a,progress),null,selected);
 const put=tx=>nxt(tx,a,progress);
 return method==='usb'?nxtUsb(put,selected):serial(115200,null,({q,send})=>put(async data=>{await send(cat(le(data.length),data));return serialPacket(q,64)}),null,selected)
}
