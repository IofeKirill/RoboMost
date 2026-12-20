// Hardware stays in the browser. Each transfer opens only the selected device and releases it on completion.
export function check(value,message='Неожиданный ответ устройства. Проверь модель и подключение.'){if(!value)throw Error(message)}
export function cat(...args){
 const a=args.map(x=>typeof x==='number'?[x]:typeof x==='string'?new TextEncoder().encode(x):x);
 const result=new Uint8Array(a.reduce((n,x)=>n+x.length,0));let i=0;
 for(const x of a){result.set(x,i);i+=x.length}return result
}
export const le=n=>cat(n,n>>>8),long=n=>cat(le(n),le(n>>>16)),word=(x,i=0)=>x[i]+256*x[i+1],int=(x,i=0)=>word(x,i)+65536*word(x,i+2);
export const wait=ms=>new Promise(r=>setTimeout(r,ms));
export const bytes=d=>new Uint8Array(d.buffer,d.byteOffset,d.byteLength).slice();
export function limit(p,ms=8000){
 let timer;
 return Promise.race([p,new Promise((_,no)=>timer=setTimeout(()=>no(Error('Устройство не отвечает. Проверь порт и кабель.')),ms))]).finally(()=>clearTimeout(timer))
}
export class Queue{
 constructor(){this.buffer=[];this.size=0}
 put(data){
  if(!data.length||this.error)return;
  if((this.size+=data.length)>200000)return this.fail();
  this.buffer.push(data);this.wake?.()
 }
 fail(e){this.error=e||Error('Связь с устройством потеряна.');this.wake?.()}
 flush(){this.buffer=[];this.size=0}
 async take(n,ms=8000){
  const until=performance.now()+ms;
  while(this.size<n){
   if(this.error)throw this.error;
   try{await limit(new Promise(resolve=>this.wake=resolve),until-performance.now())}finally{this.wake=null}
  }
  let out=new Uint8Array(n),i=0;
  while(i<n){
   const b=this.buffer[0],m=Math.min(n-i,b.length);
   out.set(b.subarray(0,m),i);this.size-=m;i+=m;
   if(m===b.length)this.buffer.shift();else this.buffer[0]=b.subarray(m)
  }
  return out
 }
 async packet(ms){
  if(!this.size){
   if(this.error)throw this.error;
   try{await limit(new Promise(resolve=>this.wake=resolve),ms)}finally{this.wake=null}
  }
  if(!this.size)throw this.error||Error('Не получен пакет.');
  return this.take(this.buffer[0].length)
 }
}
export async function serial(speed,filters,fn,beforeOpen,selected){
 check(navigator.serial,'Для этого способа нужен Web Serial. Открой сайт в Chrome или Edge на компьютере.');
 const port=selected||await navigator.serial.requestPort(filters?{filters}:{}),q=new Queue();
 let reader,writer,pump;
 if(!filters){
  const vendor=port.getInfo?.().usbVendorId;
  check(![0x0694,0x2888].includes(vendor),'Этот USB-порт принадлежит другому контроллеру. Проверь подключение.')
 }
 if(beforeOpen&&!beforeOpen())throw new DOMException('Отменено','AbortError');
 await port.open({baudRate:speed,bufferSize:8192});
 try{
  reader=port.readable.getReader();writer=port.writable.getWriter();
  pump=(async()=>{try{for(;;){const {value,done}=await reader.read();if(done)break;q.put(value)}}catch(e){q.fail(e)}finally{q.fail()}})();
  return await fn({port,q,send:b=>limit(writer.write(b))})
 }finally{
  await reader?.cancel().catch(()=>{});await pump;reader?.releaseLock();writer?.releaseLock();
  await limit(port.close(),2000).catch(()=>{})
 }
}
export async function hid(fn,selected){
 check(navigator.hid,'Нет WebHID. Используй Chrome или Edge на компьютере либо Bluetooth.');
 const [d]=selected?[selected]:await navigator.hid.requestDevice({filters:[{vendorId:0x0694,productId:0x0005}]});
 check(d&&d.vendorId===0x0694&&d.productId===5,'Выбери EV3 со штатной прошивкой.');
 const q=new Queue(),input=e=>q.put(bytes(e.data)),lost=e=>{if(e.device===d)q.fail()};
 await d.open();d.addEventListener('inputreport',input);navigator.hid.addEventListener('disconnect',lost);
 try{
  return await fn({q,hid:true,send:b=>{check(b.length<=1024);const packet=new Uint8Array(1024);packet.set(b);return limit(d.sendReport(0,packet))}})
 }finally{d.removeEventListener('inputreport',input);navigator.hid.removeEventListener('disconnect',lost);await d.close().catch(()=>{})}
}
export async function nxtUsb(fn,selected){
 check(navigator.usb,'Нет WebUSB. Выбери Bluetooth.');
 const d=selected||await navigator.usb.requestDevice({filters:[{vendorId:0x0694,productId:2}]});
 await d.open();
 try{
  if(!d.configuration)await d.selectConfiguration(d.configurations[0].configurationValue);
  for(const i of d.configuration.interfaces){
   const endpoint=direction=>i.alternate.endpoints.find(e=>e.direction===direction&&e.type==='bulk');
   const input=endpoint('in'),out=endpoint('out');if(!input||!out)continue;
   await d.claimInterface(i.interfaceNumber);
   return await fn(async data=>{
    const write=await limit(d.transferOut(out.endpointNumber,data));check(write.status==='ok'&&write.bytesWritten===data.length);
    const read=await limit(d.transferIn(input.endpointNumber,64));check(read.status==='ok'&&read.data);return bytes(read.data)
   })
  }
  throw Error('Нет интерфейса NXT. Выбери Bluetooth.')
 }finally{await d.close().catch(()=>{})}
}
export async function ble(uuid,fn,selected){
 check(navigator.bluetooth,'Требуется Web Bluetooth. Можно выбрать USB.');
 const device=selected||await navigator.bluetooth.requestDevice({filters:[{services:[uuid]}],optionalServices:['device_information']});
 try{
  const server=await limit(device.gatt.connect(),15000);
  return await fn(await limit(server.getPrimaryService(uuid)),server)
 }finally{device.gatt?.disconnect()}
}
export async function listen(c,fn){
 const q=new Queue(),input=e=>q.put(bytes(e.target.value));
 c.addEventListener('characteristicvaluechanged',input);
 try{await limit(c.startNotifications());return await fn(q)}
 finally{c.removeEventListener('characteristicvaluechanged',input);await limit(c.stopNotifications(),1000).catch(()=>{})}
}
