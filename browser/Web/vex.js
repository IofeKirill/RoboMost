import {cat,long,word,check,serial} from './ports.js';
const header=cat(201,54,184,71);
export function crc16(bytes){
 let c=0;
 for(const v of bytes){c^=v<<8;for(let i=0;i<8;i++)c=(c<<1^(c&32768?0x1021:0))&65535}
 return c
}
export function vexCRC(bytes){
 let c=0;
 for(const v of bytes){c^=v<<24;for(let i=0;i<8;i++)c=c<<1^(c<0?0x04c11db7:0)}
 return c>>>0
}
function fixed(s,n){
 const out=new Uint8Array(n),data=cat(s);check(data.length<n);out.set(data);return out
}
export function iqProject(src,slot){
 return cat(JSON.stringify({mode:'Text',textLanguage:'cpp',textContent:'#define Brain robomostBrain\n'+src+'\n#undef Brain\n',
 rconfig:[],slot:slot-1,platform:'IQ',targetBrainGen:'First',target:'Physical',sdkVersion:'20220726.10.00.00',appVersion:'2.4.5',minVersion:'2.4.0',fileFormat:'1.2.0',icon:''}))
}
export async function iq2({q,send},a,progress){
 const {slot,body,kind,stem}=a,python=kind==='py';
 check(slot>=1&&slot<=8&&Number.isInteger(slot)&&body.length>0&&/^[A-Za-z0-9_]+$/.test(stem));
 check(python||kind==='vex'&&new TextDecoder().decode(body.slice(0,4))==='XVQ2','Проверь формат программы IQ2.');
 async function read(id){
  const h=await q.take(4,4000);check(h[0]===170&&h[1]===85&&h[2]===id,'Выбери порт Communications блока IQ2.');
  const len=h[3]&128?cat(h[3],await q.take(1)):h.slice(3);
  const n=len.length===2?(len[0]&127)*256+len[1]:len[0];check(n>0&&n<=2056);
  const data=await q.take(n);
  if(id===0x56)check(crc16(cat(h.slice(0,3),len,data))===0,'Ошибка контрольной суммы VEX.');
  return data
 }
 async function request(cmd,payload){
  const n=payload.length,p=cat(header,0x56,cmd,n>127?cat(128|n>>8,n):n,payload),crc=crc16(p);
  await send(cat(p,crc>>8,crc));
  const reply=await read(0x56);
  check(reply.length>=4&&reply[0]===cmd&&reply[1]===0x76,'IQ2 отклонил команду '+cmd+' (код '+reply[1]+').'+(python?' Проверь среду Python на блоке.':''));
  return reply.slice(2,-2)
 }
 await send(cat(header,0x21));await read(0x21);
 await send(cat(header,0xa4));const ver=await read(0xa4);
 check(ver.length>=6&&ver[5]===0x20,'Ожидался блок VEX IQ второго поколения.');
 if(!confirm('Перезаписать программу в ячейке '+slot+' блока VEX IQ2?'))throw new DOMException('Отменено','AbortError');
 const now=new Date(),date=now.toISOString().slice(0,19).replace('T',' ');
 const ini=cat('[project]\nversion = "1"\nide = "make"\nfile = "none"\n[program]\nversion = "1"\nname = "'+stem.slice(0,22)+'"\nslot = "'+(slot-1)+'"\nicon = "USER930x.bmp"\ndescription = "RoboMost"\ndate = "'+date+'"\ntimezone = "+00:00"\n');
 let done=0;
 for(const [ext,data] of [['ini',ini],['bin',body]]){
  const link=ext==='bin'&&python,address=link?0x7000000:0x3800000;
  const init=await request(0x11,cat(1,1,1,1,long(data.length),long(address),long(vexCRC(data)),fixed(ext,4),long(Math.floor(+now/1000)-946684800),long(1),fixed('slot_'+slot+'.'+ext,24)));
  check(init.length>=2&&word(init)>=8,'IQ2 не подтвердил открытие файла.');
  const block=Math.min(512,Math.floor((word(init)-4)/4)*4);
  if(link)await request(0x15,cat(0x40,0,fixed('python_vm.bin',24)));
  for(let offset=0;offset<data.length;offset+=block){
   const b=data.slice(offset,offset+block);
   await request(0x13,cat(long(address+offset),b,new Uint8Array(-b.length&3)));
   progress(done+=b.length,ini.length+body.length,'Запись на IQ2')
  }
  await request(0x12,cat(ext==='ini'?0:3))
 }
 return 'VEX IQ2 подтвердил запись в ячейку '+slot+'.'
}
export function vex(a,progress,selected){
 return serial(115200,[{usbVendorId:0x2888,usbProductId:0x0200}],io=>iq2(io,a,progress),null,selected)
}
