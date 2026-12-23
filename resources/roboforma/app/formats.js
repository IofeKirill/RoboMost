'use strict';
// Local readers. Filenames in archives are keys only. No external files or links are resolved.
const utf=s=>new TextEncoder().encode(s),str=u=>new TextDecoder().decode(u),asBytes=u=>typeof u==='string'?utf(u):u;
function joinBytes(arr){let p=0,r=new Uint8Array(arr.reduce((n,a)=>n+a.length,0));for(let a of arr){r.set(a,p);p+=a.length}return r}
function fileStem(){return fieldText(project,'title').replace(/[\\/:*?"<>|\x00-\x1f]+/g,'_').replace(/[. ]+$/g,'').slice(0,100)||'RoboForma'}
function saveBytes(name,data,mime='application/octet-stream'){
 if(window.formaExport)return window.formaExport(name,data instanceof Blob?data:new Blob([data],{type:mime}));
 let a=document.createElement('a'),url=URL.createObjectURL(data instanceof Blob?data:new Blob([data],{type:mime}));
 a.href=url;a.download=name;document.body.appendChild(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(url),90000)
}
function csvExport(m){
 const quote=t=>'"'+String(t).replace(/^([=+@-])/,"'$1").replaceAll('"','""')+'"',bag=stock(m);
 const rows=[[rfT("formats.3ac98f278"),rfT("formats.049d1a26c"),rfT("formats.31b23143b"),rfT("engine.84b22ed2a"),rfT("formats.3b5143902"),rfT("formats.8efbe6130"),rfT("formats.3506ea789"),rfT("formats.e2d16a37b")]];
 for(let r of counts(m)){
  let d=meta(r.id),z=bag.get(r.id+'|'+r.c),ss=new Set([...m.items,...cableRows(m)].filter(a=>a.id===r.id&&a.c===r.c).map(a=>a.s+1));
  rows.push([brandName[d.b],d.orig||d.id,d.name,paintLabel(d,r.c),r.n,z?.count??'',z?Math.max(-z.rest,0):'',[...ss].sort((a,b)=>a-b).join(', ')])
 }
 saveBytes(fileStem()+'.csv','\uFEFF'+rows.map(a=>a.map(quote).join(';')).join('\r\n'),'text/csv;charset=utf-8')
}
const crcTable=Uint32Array.from({length:256},(_,c)=>{for(let k=0;k<8;k++)c=(c>>>1)^((c&1)?0xedb88320:0);return c});
function crc32(u){let v=0xffffffff;for(let b of u)v=(v>>>8)^crcTable[(v^b)&255];return (~v)>>>0}
async function compress(data,format='gzip'){return new Uint8Array(await new Response(new Blob([data]).stream().pipeThrough(new CompressionStream(format))).arrayBuffer())}
function makeZip(dict){
 let files=[],index=[],off=0,n=0;
 for(let [name,v] of Object.entries(dict)){
  let u=asBytes(v),b=utf(name),l=new Uint8Array(30+b.length),d=new DataView(l.buffer);
  d.setUint32(0,0x04034b50,true);d.setUint16(4,20,true);d.setUint16(6,0x800,true);d.setUint16(12,0x5d90,true);d.setUint32(14,crc32(u),true);
  d.setUint32(18,u.length,true);d.setUint32(22,u.length,true);d.setUint16(26,b.length,true);l.set(b,30);
  let c=new Uint8Array(46+b.length),h=new DataView(c.buffer);h.setUint32(0,0x02014b50,true);h.setUint16(4,20,true);
  c.set(l.subarray(4,30),6);h.setUint32(42,off,true);c.set(b,46);files.push(l,u);index.push(c);off+=l.length+u.length;n++
 }
 let end=new Uint8Array(22),h=new DataView(end.buffer);h.setUint32(0,0x06054b50,true);h.setUint16(8,n,true);h.setUint16(10,n,true);
 h.setUint32(12,index.reduce((p,x)=>p+x.length,0),true);h.setUint32(16,off,true);
 return new Blob([...files,...index,end],{type:'application/zip'})
}
const pathKey=s=>s.trim().replaceAll('\\','/').replace(/^\.\//,'').toLowerCase();
function ioZip(u){
 let h=new DataView(u.buffer,u.byteOffset,u.byteLength),get=i=>h.getUint32(i,true),short=i=>h.getUint16(i,true),p=u.length-22;
 while(p>=0&&p>u.length-66000&&get(p)!==0x06054b50)p--;
 if(p<0||get(p)!==0x06054b50)throw Error(rfT("formats.ddadd560b"));
 let n=short(p+10),t=get(p+16),size=0,map=new Map();
 if(n>10000)throw Error(rfT("formats.6a1128ab7"));
 for(let i=0;i<n;i++){
  if(get(t)!==0x02014b50)throw Error(rfT("formats.e5ac9fb24"));
  const l=short(t+28),name=pathKey(str(u.subarray(t+46,t+46+l))),raw=get(t+24),a=get(t+42),len=get(t+20),mode=short(t+10),crc=get(t+16),flags=short(t+8);
  size+=raw;if(raw>1e8||size>25e7)throw Error(rfT("formats.fcf2eafe1"));
  if(get(a)!==0x04034b50)throw Error(rfT("formats.937b45719"));
  let at=a+30+short(a+26)+short(a+28);
  map.set(name,async()=>{
   if(flags&1)throw Error(rfT("formats.b19e865eb"));
   if(mode!==0&&mode!==8)throw Error(rfT("formats.b4135e3d4"));
   let b=u.subarray(at,at+len);if(mode)b=await inflate(b,'deflate-raw',raw);
   if(b.length!==raw||crc32(b)!==crc)throw Error((rfT("formats.999177ced")+" ")+name);
   return str(b)
  });t+=46+l+short(t+30)+short(t+32)
 }return map
}
// Embedded Studio geometry is kept in its original local coordinate frame.
const customLibrary=new Map();
function projectFile(m){
 const custom={};for(let a of [...m.items,...(m.deferredCables||[])])if(customLibrary.has(a.id))custom[a.id]=customLibrary.get(a.id);
 return JSON.stringify({...m,custom},null,2)
}
function registerCustom(data){
 for(let [id,d] of Object.entries(data||{})){
  if(!/^IO-[A-Z0-9._()-]{1,72}-[a-f0-9]{8}$/.test(id)||!v3(d.lo)||!v3(d.hi)||!Array.isArray(d.batches)||d.batches.length>1024||typeof d.bytes!=='string'||d.bytes.length>5e7)throw Error(rfT("formats.2e3b3935e"));
  let count=0;for(let [c,n] of d.batches){
   if(!/^(?:\d{1,6}|#[0-9a-f]{6})$/i.test(c)||!Number.isInteger(n)||n<=0||n%9)throw Error(rfT("formats.e67dcfe4d"));count+=n
  }
  if(count>9e6||!count)throw Error(rfT("formats.e1b882401"));
  let orig=id.slice(3,-9),title=meta(orig)?.name||orig;
  if(customLibrary.has(id)&&customLibrary.get(id).bytes===d.bytes)continue;
  if(customLibrary.has(id))throw Error(rfT("formats.c733994ed"));
  customLibrary.set(id,{lo:d.lo,hi:d.hi,batches:d.batches,bytes:d.bytes});
  byId.set(id,{id,orig,b:'l',io:true,lo:d.lo,hi:d.hi,cat:'Studio',name:title,alt:orig,pts:[],ports:[],n:0,default:'16'})
 }
}
async function ioGeometry(id){
 const g=new T.Group(),d=customLibrary.get(id),n=d.batches.reduce((s,t)=>s+t[1],0),raw=await inflate(un64(d.bytes),'gzip',4*n);
 if(raw.length!==4*n)throw Error(rfT("formats.506fc022e"));
 let vec=new Float32Array(raw.buffer),p=0;
 for(let [color,num] of d.batches){
  let geo=new T.BufferGeometry(),v=[],f=[],index=new Map();
  for(let end=p+num;p<end;p+=3){
   let a=[vec[p],vec[p+1],vec[p+2]];if(!v3(a))throw Error(rfT("formats.0a1b30370"));
   let k=a.join();if(!index.has(k)){index.set(k,v.length/3);v.push(...a)}f.push(index.get(k))
  }
  geo.setAttribute('position',new T.Float32BufferAttribute(v,3));geo.setIndex(f);geo.computeVertexNormals();
  let mat=new T.MeshStandardMaterial({color:'#'+(paint(meta(id),color)||'acb4bc'),side:T.DoubleSide,roughness:.65});
  mat.userData.tint=color==='16';g.add(new T.Mesh(geo,mat))
 }assets.set(id,g);return g
}
function ldrawColor(c){return /^0x2[0-9a-f]{6}$/i.test(c)?'#'+c.slice(-6):/^\d{1,6}$/.test(c)?c:'16'}
function ldrawRef(t){
 let x=t.slice(2,14).map(Number);if(x.length!==12||!v3(x,12))throw Error(rfT("formats.deb2a6de4"));
 let [u,v,w,a,b,c,d,e,f,g,h,i]=x;
 return {matrix:new T.Matrix4().set(a,b,c,u,d,e,f,v,g,h,i,w,0,0,0,1),ref:pathKey(t.slice(14).join(' ')),color:ldrawColor(t[1])}
}
async function fromStudio(u,isZip=true){
 let zip=isZip?ioZip(u):new Map();if(isZip&&!zip.has('model.ldr'))throw Error(rfT("formats.ca845b54a"));
 let source=isZip?await zip.get('model.ldr')():str(u),sections=new Map(),rootName='',zm=/\b(?:bp|be)-\d+/i.test(source),scale=zm?.5:.4;
 const split=(s,key,main=false)=>{
  let rows=[],first=true;for(let l of s.split(/\r?\n/)){
   if(l.length>16384)throw Error(rfT("formats.96cc371a4"));
   let t=l.trim().split(/\s+/);if(t[0]==='0'&&t[1]?.toUpperCase()==='FILE'){
    if(!first||rows.some(t=>t[0]==='1')){if(!sections.has(key))sections.set(key,rows)}
    key=pathKey(t.slice(2).join(' '));if(main&&first)rootName=key;first=false;rows=[]
   }else if(['1','3','4'].includes(t[0])||t[0]==='0'&&['STEP','ROTSTEP','BFC'].includes(t[1]))rows.push(t)
  }if(!sections.has(key))sections.set(key,rows)
 };
 split(source,'model.ldr',true);if(!rootName)rootName='model.ldr';
 if(zip.has('model2.ldr'))split(await zip.get('model2.ldr')(),'model2.ldr');
 const m=fresh('','Studio',zm?'z':'l'),missing=new Set(),memo=new Map(),D=new T.Matrix4().makeScale(1,-1,-1);
 let triangles=0,visits=0;
 async function flatten(ref,mat,inherit,colors,depth=0){
  if(depth>32||++visits>60000)throw Error(rfT("formats.112b8fff2"));
  let rows=sections.get(ref),loader=zip.get('customparts/'+ref);
  if(!rows&&loader){rows=(await loader()).split(/\r?\n/).map(s=>s.trim().split(/\s+/))}
  if(!rows){missing.add(ref);return}
  let cw=false;for(let t of rows){
   if(t[0]==='0'&&t[1]==='BFC'){if(t.includes('CW'))cw=true;if(t.includes('CCW'))cw=false;continue}
   let c=ldrawColor(t[1]);if(c==='16')c=inherit;
   if(t[0]==='1'){let x=ldrawRef(t);await flatten(x.ref,mat.clone().multiply(x.matrix),c,colors,depth+1);continue}
   if(t[0]!=='3'&&t[0]!=='4')continue;
   if(++triangles>1000000)throw Error(rfT("formats.fe06747ed"));
   let p=t.slice(2,2+Number(t[0])*3).map(Number);if(!v3(p,Number(t[0])*3))throw Error(rfT("formats.1ebd7b26e"));
   if(!colors.has(c))colors.set(c,[]);let points=colors.get(c);
   for(let ids of (t[0]==='4'?[[0,1,2],[0,2,3]]:[[0,1,2]])){
    if(cw!==(mat.determinant()<0))ids.reverse();
    for(let i of ids){let pt=V(p.slice(i*3,i*3+3)).applyMatrix4(mat);points.push(pt.x*scale,-pt.y*scale,-pt.z*scale)}
   }
  }
 }
 async function embedded(ref,code){
  if(memo.has(ref))return memo.get(ref);
  let groups=new Map();await flatten(ref,new T.Matrix4(),'16',groups);
  if(!groups.size){memo.set(ref,null);return null}
  let box=new T.Box3(),batches=[],chunks=[];
  for(let [c,arr] of groups){
   batches.push([c,arr.length]);for(let i=0;i<arr.length;i+=3)box.expandByPoint(new T.Vector3(arr[i],arr[i+1],arr[i+2]));
   chunks.push(new Uint8Array(new Float32Array(arr).buffer))
  }
  let raw=joinBytes(chunks),id='IO-'+(code.replace(/[^A-Z0-9._()-]/g,'').slice(0,72)||'CUSTOM')+'-'+crc32(joinBytes([utf(JSON.stringify(batches)),raw])).toString(16).padStart(8,'0');
  registerCustom({[id]:{lo:box.min.toArray(),hi:box.max.toArray(),batches,bytes:b64(await compress(raw))}});memo.set(ref,id);return id
 }
 async function walk(key,parent,color,step=0,group='',level=0){
  if(level>32||++visits>60000)throw Error(rfT("formats.566b0263c"));
  for(let t of sections.get(key)||[]){
   if(t[0]==='0'&&!level&&['STEP','ROTSTEP'].includes(t[1])){step=m.steps.push(makeStep())-1;continue}
   if(t[0]!=='1')continue;
   let r=ldrawRef(t),matrix=parent.clone().multiply(r.matrix),c=r.color==='16'?color:r.color;
   let ref=r.ref,code=ref.split('/').pop().replace(/\.dat$/,'').toUpperCase(),id=code;
   if(sections.has(ref)&&!ref.endsWith('.dat')&&!sections.get(ref).some(t=>t[0]==='3'||t[0]==='4')){
    await walk(ref,matrix,c,step,group||uid(),level+1);continue
   }
   if(isCable(code))continue;
   if(zip.has('customparts/'+ref)||!meta(id)&&sections.has(ref))id=await embedded(ref,code);
   if(!meta(id)){missing.add(code);continue}
   if(m.items.length>=2000)throw Error(rfT("formats.b5d9832ba"));
   let pos=V(),q=Q(),size=V();D.clone().multiply(matrix).multiply(D).decompose(pos,q,size);
   if(size.x<0||Math.max(...size.toArray().map(n=>Math.abs(n-1)))>.002)missing.add(code+(" "+rfT("formats.dfabaca3b")));
   let a=instance(id,c,pos.multiplyScalar(scale).toArray(),q.toArray(),step);a.g=group;a.role=guess(code);m.items.push(a);
   if(ctrlById[code])m.robot.controller=ctrlById[code]
  }
 }
 await walk(rootName,new T.Matrix4(),'16');
 if(!m.items.length)throw Error((rfT("formats.491d9edf4")+" ")+[...missing].slice(0,12).join(', '));
 while(m.steps.length>1&&!m.items.some(a=>a.s===m.steps.length-1))m.steps.pop();
 rebuildLinks(m);return {m:validate(m),missing:[...missing]}
}
async function openFile(file){
 if(file.size>100000000)throw Error(rfT("formats.2c1dd8ec9"));
 notify((rfT("formats.d588c7d46")+" ")+file.name+'…',20000);
 let ext=file.name.split('.').pop().toLowerCase(),u=new Uint8Array(await file.arrayBuffer()),m,missing=[];
 if(ext==='rbb')({m,missing}=fromRBB(u));
 else if(['io','ldr','mpd'].includes(ext))({m,missing}=await fromStudio(u,ext==='io'));
 else{let data=JSON.parse(str(u));registerCustom(data.custom);m=validate(data)}
 const imported=['io','rbb','ldr','mpd'].includes(ext);if(imported)delete m.titleKey;if(imported)m.title=file.name.replace(/\.[^.]*$/,'').slice(0,100);
 await openModel(m,imported);
 if(missing.length)modal(rfT("formats.02edc859f"),(rfT("formats.18033a862")+"<p>")+missing.map(esc).join('<br>')+'</p>');
 else if(m.items.some(a=>meta(a.id).io))notify(rfT("formats.7f93e8086"),7000)
}

// glTF 2.0. Geometry buffers are shared by instances. Robot axes use metres, +X forward, +Y up.
function robotFrame(m){
 if(m.wires?.length){
  m={...m,items:m.items.map(a=>({...a}))};
  const all=new Map(m.items.map(a=>[a.u,a]));
  for(const w of m.wires){
   for(const [start,end] of [[w.from,w.to],[w.to,w.from]]){
    const hub=all.get(start?.u),a=all.get(end?.u),match=/^([MP])([1-8])$/.exec(start?.slot);
    if(!match||!hub||!a||!wireHub(hub)||wireFamily(hub)!=='z'||wireHub(a))continue;
    if(!a.role||a.role==='part')a.role=guess(a.id);
    if((match[1]==='M')===(a.role==='motor'))a.port=match[2];
   }
  }
 }
 let r=m.robot,wheels=['left','right'].map(k=>m.items.find(a=>a.role===k)),real=wheels.every(Boolean);
 let rot=Q().setFromAxisAngle(V([0,1,0]),({'+X':0,'-X':180,'+Z':90,'-Z':-90}[r.front])*RAD);
 let box=bounds(m.items),origin=box.getCenter(V()),warnings=[];
 let center=a=>bound(a).getCenter(V());
 const track=clamp(r.track,50,600),diameter=clamp(r.diameter,30,200);
 if(real)origin=center(wheels[0]).lerp(center(wheels[1]),.5);
 else{origin.y=box.min.y+diameter/2;warnings.push(rfT("formats.8c233d2c4"))}
 const controller=m.items.find(a=>a.role==='controller'),supportMap=new Map(),supports=[];
 // Use the controller's longitudinal centre over the axle as an estimate of the centre of mass.
 if(real&&controller){
  const axis=V([1,0,0]).applyQuaternion(rot.clone().invert());
  const shift=center(controller).sub(origin).dot(axis);
  origin.addScaledVector(axis,shift)
 }
 const loc=p=>p.clone().sub(origin).applyQuaternion(rot).multiplyScalar(.001);
 let wheelPositions=real?wheels.map(a=>loc(center(a)).toArray()):[[0,0,-track/2000],[0,0,track/2000]];
 if(real&&wheelPositions[0][2]>wheelPositions[1][2])warnings.push(rfT("formats.1df22bf9a"));
 if(real&&Math.abs(wheelPositions[1][2]*2000-track)>2)warnings.push(rfT("formats.2812bc9e6"));
 if(real&&Math.hypot(wheelPositions[0][0]-wheelPositions[1][0],wheelPositions[0][1]-wheelPositions[1][1])>.003)warnings.push(rfT("formats.050689ec6"));
 if(r.track!==track||r.diameter!==diameter)warnings.push(rfT("formats.1c6aa85ab"));
 let motors=m.items.filter(a=>a.role==='motor').sort((a,b)=>loc(center(a)).z-loc(center(b)).z);
 let portNumber=s=>/^[A-F]$/.test(s)?s.charCodeAt(0)-64:Number(s);
 let ports=motors.slice(0,2).map(a=>portNumber(a.port));
 let limit=({EV3:4,NXT:3,SPIKE:6,E6:4,M6:4,E7:8,IQ1:12,IQ2:12,UNO:4})[r.controller];
 if(ports.length!==2||ports[0]===ports[1]||ports.some(x=>!Number.isInteger(x)||x<1||x>limit)){
  ports=r.controller==='EV3'?[2,3]:[1,3];warnings.push(rfT("formats.547171fb4"))
 }
 if(!m.items.some(a=>a.role==='controller'))warnings.push(rfT("formats.552f04d82"));
 if(motors.length>2)warnings.push(rfT("formats.80da372db"));
 const width=a=>{let b=bound(a).getSize(V());return clamp((r.front.endsWith('X')?b.z:b.x)/1000,.001,.1)};
 let wheelMap=new Map();if(real)wheels.forEach((a,i)=>{
  wheelMap.set(a.u,i);for(let edge of m.links){
   let other=edge.a===a.u?edge.b:edge.b===a.u?edge.a:null;if(!other)continue;
   let b=m.items.find(x=>x.u===other),t=meta(a.id).ports[edge.a===a.u?edge.i:edge.j]?.t;
   if(b&&/^(Wheel|Tire)/.test(t))wheelMap.set(other,i)
  }
 });
 for(let a of m.items.filter(a=>a.role==='support').slice(0,16)){
  let radius=clamp(Math.min(...bound(a).getSize(V()).toArray())/2000,.003,.05),i=supports.length;
  supports.push({node:'support-'+i,center:loc(center(a)).toArray(),radius,mass:clamp(4*Math.PI*radius**3/3*7800,.001,.5),friction:.01,virtual:false});supportMap.set(a.u,i)
 }
 let boxes=[],global=new T.Box3(),devices={},inventory=[];
 for(let [i,a] of m.items.entries()){
  let d=meta(a.id),b=new T.Box3(V(d.lo),V(d.hi)).applyMatrix4(new T.Matrix4().compose(loc(V(a.p)),rot.clone().multiply(Q(a.q)),V([.001,.001,.001])));
  global.union(b);
  if(!wheelMap.has(a.u)&&!supportMap.has(a.u))boxes.push({center:b.getCenter(V()).toArray(),half:b.getSize(V()).multiplyScalar(.5).toArray().map(n=>Math.max(n,.00005))});
  if(['camera','light','color','touch','sonar','gyro'].includes(a.role)){
   const sensorLimit=({EV3:4,NXT:4,SPIKE:6,E6:8,E7:8,M6:5,IQ1:12,IQ2:12,UNO:6})[r.controller];
   const port=portNumber(String(a.port).replace(/^[PS](?=\d)/,'')),kind=a.role;
   function warn(s){if(warnings.length<18)warnings.push(a.id+' №'+(i+1)+' · '+s)}
   const cam=kind==='camera',lens=a.id==='BE-1756'?[0,40,-11.1]:[.5,22,-22];
   if(!Number.isInteger(port)||port<1||port>sensorLimit)warn(rfT("formats.578a5fc5e"));
   else if(devices[port]||(['SPIKE','IQ1','IQ2'].includes(r.controller)&&ports.includes(port)))warn(rfT("formats.37b63ae40"));
   else if(cam&&!aiPorts(r.controller,a.id).includes(port))warn(rfT("formats.fba74227f"));
   else{
    const q=rot.clone().multiply(Q(a.q)),auto=!a.aim||a.aim==='auto',down=['light','color'].includes(kind);
    const axis=auto&&cam?V([0,0,-1]).applyQuaternion(q):V(({down:[0,-1,0],up:[0,1,0],left:[0,0,-1],right:[0,0,1],back:[-1,0,0],forward:[1,0,0]})[a.aim]||(down?[0,-1,0]:[1,0,0]));
    let pt=cam?loc(pos(a,lens)):b.getCenter(V());
    if(!cam&&Math.abs(axis.y)>.99)pt.y=axis.y<0?b.min.y:b.max.y;
    let height=pt.y+diameter/2000;
    if(Math.abs(pt.x)>.5||Math.abs(pt.z)>.5||height<.001||height>.5)warn(rfT("formats.1015e676e"));
    else{
     let device={id:i,title:d.name,kind,direction:'model',axis:axis.toArray(),x:pt.x,z:pt.z,height,angle:Math.atan2(axis.z,axis.x)/RAD,poseEstimated:true,pickBounds:[0,1,2].map(k=>[b.min.getComponent(k),b.max.getComponent(k)])};
     if(cam){device.cameraModel=a.id.toLowerCase();device.up=auto?V([0,1,0]).applyQuaternion(q).toArray():Math.abs(axis.y)>.99?[1,0,0]:[0,1,0]}
     devices[port]=device
    }
   }
  }
  inventory.push({id:i,part:(d.orig||d.id).toLowerCase()+'.dat',title:d.name.slice(0,256),role:a.role,port:a.port,step:a.s+1,sourceId:a.u})
 }
 let caster=[0,0,0],casterRadius=0;
 if(!boxes.length)boxes.push({center:[0,0,0],half:[.001,.001,.001]});
 let d={version:1,title:fieldText(m,'title'),controller:r.controller,kind:'differential',front:r.front,wheelNames:['wheel-left','wheel-right'],wheelPositions,
 wheelWidths:real?wheels.map(width):[.02,.02],wheelDiameter:diameter,track,axleX:wheelPositions[0][0],supports,ports,reversed:ports.map((p,i)=>!!motors[i]?.rev),
 driveMotorIds:motors.slice(0,2).map(a=>m.items.indexOf(a)),wheelSources:['motor:0','motor:1'],movingParts:[],caster,casterRadius,
 rpm:r.rpm/r.gear,torque:.16,mass:r.mass/1000,devices,boxes,inventory,warnings,footprintMm:global.getSize(V()).multiplyScalar(1000).toArray(),
 source:{format:'RoboForma',version:1,partCount:m.items.length,approximate:true,configuration:r}};
 return {d,rot,loc,wheelMap,supportMap}
}
function modelGLB(m,frame=null,compact=false){
 const doc={asset:{version:'2.0',generator:'RoboForma 0.1.4'},scene:0,scenes:[{nodes:[0]}],nodes:[{name:'body',children:[]}],meshes:[],materials:[],buffers:[],bufferViews:[],accessors:[]};
 let chunks=[],off=0,used=new Map(),geomap=new Map(),texMap=new Map();
 function block(v){let bytes=new Uint8Array(v.buffer,v.byteOffset,v.byteLength),n=(4-bytes.length%4)%4;
  let idx=doc.bufferViews.push({buffer:0,byteOffset:off,byteLength:bytes.length})-1;chunks.push(bytes,new Uint8Array(n));off+=bytes.length+n;return idx}
 function add(v,type,n,extra={}){return doc.accessors.push({bufferView:block(v),componentType:v instanceof Uint32Array?5125:v instanceof Uint16Array?5123:5126,type,count:v.length/n,...extra})-1}
 if(frame)for(let [i,name] of frame.d.wheelNames.entries()){doc.scenes[0].nodes.push(i+1);doc.nodes.push({name,translation:frame.d.wheelPositions[i],children:[]})}
 if(frame)for(let s of frame.d.supports){doc.scenes[0].nodes.push(doc.nodes.length);doc.nodes.push({name:s.node,translation:s.center,children:[]})}
 const allRows=wireMap(m.items),cables=(m.wires||[]).map((w,j)=>({u:w.u,id:'wire-'+(j+1),c:w.color,s:w.s,role:'wire',p:[0,0,0],q:[0,0,0,1],w}));
 for(let [i,a] of [...m.items,...cables].entries()){
  let key=a.w?a.id:a.belt?'band:'+a.u:a.id+'|'+a.c+openings(a,m.items)+'|'+(a.spin||0)+'|'+(a.spinB||0);
  if(!used.has(key)){
   let model=a.w?wireBody(a.w,allRows):partObject(a,false,false,m.items),mesh={name:a.id,primitives:[]};
   for(let c of model.children){
    let g=c.geometry,mat=c.material;
    if(a[c.userData.driveKey||"spin"]&&c.userData.rotor)g=g.clone().applyMatrix4(c.matrix);
    if(!geomap.has(g)){
     let v=Float32Array.from(g.attributes.position.array,n=>n*.001),box=new T.Box3().setFromArray(v);
     let attr={POSITION:add(v,'VEC3',3,{min:box.min.toArray(),max:box.max.toArray()})};
     if(g.attributes.normal&&!compact)attr.NORMAL=add(g.attributes.normal.array,'VEC3',3);
     if(g.attributes.uv)attr.TEXCOORD_0=add(g.attributes.uv.array,'VEC2',2);
     let idx=g.index.array;
     if(idx instanceof Uint32Array&&v.length/3<65536)idx=Uint16Array.from(idx);
     geomap.set(g,{attributes:attr,indices:add(idx,'SCALAR',1)})
    }
    const pbr={baseColorFactor:[...mat.color.toArray().map(n=>clamp(n,0,1)),mat.opacity],metallicFactor:mat.metalness||0,roughnessFactor:.66};
    const img=mat.userData.img;if(img&&g.attributes.uv){
     if(!texMap.has(img)){doc.images??=[];doc.textures??=[];
      let source=doc.images.push({bufferView:block(un64(img)),mimeType:'image/png'})-1;texMap.set(img,doc.textures.push({source})-1)}
     pbr.baseColorTexture={index:texMap.get(img)}
    }
    let material=doc.materials.push({pbrMetallicRoughness:pbr,doubleSided:true,alphaMode:mat.opacity<.995?'BLEND':'OPAQUE'})-1;
    mesh.primitives.push({...geomap.get(g),material})
   }
   freeParts(model);used.set(key,doc.meshes.push(mesh)-1)
  }
  let p=frame?frame.loc(V(a.p)):V(a.p).multiplyScalar(.001),q=frame?frame.rot.clone().multiply(Q(a.q)):Q(a.q),wheel=frame?.wheelMap.get(a.u),parent=wheel===undefined?0:wheel+1;
  if(parent)p.sub(V(frame.d.wheelPositions[wheel]));
  if(frame?.supportMap.has(a.u)){let n=frame.supportMap.get(a.u);parent=3+n;p.sub(V(frame.d.supports[n].center))}
  doc.nodes[parent].children.push(doc.nodes.push({name:a.id+' #'+i,mesh:used.get(key),translation:p.toArray(),rotation:q.normalize().toArray(),extras:{uid:a.u,step:a.s+1,role:a.role,port:a.port}})-1)
 }
 for(let node of doc.nodes)if(node.children&&!node.children.length)delete node.children;
 doc.buffers.push({byteLength:off});
 let json=utf(JSON.stringify(doc)),n=(4-json.length%4)%4,L=json.length+n;
 const header=new Uint32Array([0x46546c67,2,28+L+off,L,0x4e4f534a]),bin=new Uint32Array([off,0x004e4942]);
 return joinBytes([new Uint8Array(header.buffer),json,new Uint8Array(n).fill(32),new Uint8Array(bin.buffer),...chunks])
}
function simState(frame,bytes){
 const d=frame.d,id='robot-1',asset='robot-asset-1';
 if(bytes.length>15000000)throw Error(rfT("formats.d86db8c6c"));
 if([...d.wheelPositions,d.caster,...d.boxes.flatMap(b=>[b.center,b.half])].some(p=>p.some(x=>Math.abs(x)>=2)))throw Error(rfT("formats.51715fdd3"));
 const {controller,ports,reversed,rpm,mass,torque,wheelDiameter,track}=d;
 let o={controller,profile:'studio',studio:{descriptor:d,glbRef:asset},ports,reversed,rpm,mass,torque,wheelDiameter,track,drive:'differential',modelScale:1,devices:d.devices,friction:.8,sensorGap:40,sensorForward:80,sensorHeight:8};
 return {options:{...o,activeRobotId:id,participants:[{id,name:d.title,options:o,cells:{},program:{assigned:false}}]},robotAssets:{[asset]:b64(bytes)},cells:'{}',programs:{},startOffset:0,startAngle:0}
}
async function projectBundle(state){
 const sha=async u=>new Uint8Array(await crypto.subtle.digest('SHA-256',u)),hex=u=>Array.from(u,v=>v.toString(16).padStart(2,'0')).join('');
 let path='field-2d.ev3field',field=utf(JSON.stringify(RF.examples.field)),controller=state.options.controller;
 let project={format:'robomost-folder-project',version:1,controller,mode:0,variant:0,language:'cpp',preset:'empty',entry:'',files:[],programs:[],scene:{robots:[]},field2D:path,scene3D:state};
 let raw=utf(JSON.stringify({format:'robomost-project-bundle',version:1,project,entries:[{path,size:field.length,sha256:hex(await sha(field)),data:b64(field)}]}));
 let out=new Uint8Array(56),h=new DataView(out.buffer);out.set(utf('ROBOMST\n'));h.setUint32(8,1);h.setBigUint64(12,BigInt(raw.length));out.set(await sha(raw),20);h.setUint32(52,raw.length);
 return joinBytes([out,await compress(raw,'deflate')])
}
function needParts(m){if(!m.items.length)throw Error(rfT("formats.1211fec1c"))}
function rmDialog(kind='robomost'){
 needParts(project);let {d}=robotFrame(project);
 modal(rfT("formats.be25ee8a7"),'<p><b>'+esc(fieldText(project,'title'))+'</b> · '+d.controller+' · '+d.inventory.length+(" "+rfT("engine.b9e489f29")+"</p><p>"+rfT("formats.676b5a4ed")+" ")+d.ports.join((" "+rfT("ui.a59e2c242")+" "))+(rfT("formats.10e394ab3")+" ")+d.wheelDiameter+(" "+rfT("formats.149d31b32")+" ")+d.track+(" "+rfT("formats.8cb695813")+" ")+d.front+(rfT("formats.fa3b00273")+" ")+Object.keys(d.devices).length+'.</p>'+
 d.warnings.map(t=>'<p>• '+esc(t)+'</p>').join('')+("<small>"+rfT("formats.daa8be7b0")+"</small><p>")+btn('ports',rfT("formats.4715486bd"),'flat')+'</p>',rfT("formats.bf6e29304")+kind,()=>exportFile(kind,true))
}
async function exportFile(kind,confirm=false){
 needParts(project);if(!confirm&&kind==='zm3d')return rmDialog(kind);
 const m=clone(project),name=fileStem();notify(rfT("formats.ddc86baf3"),20000);await prepare(m.items);
 let frame=kind==='glb'?null:robotFrame(m),glb=modelGLB(m,frame);
 if(kind==='kit'){
  saveBytes(name+'_3D.zip',makeZip({'robot.glb':glb,'robot.json':JSON.stringify(frame.d,null,2),'assembly.rforma':projectFile(m),'instruction.txt':instruction(m)}))
 }else if(kind==='glb')saveBytes(name+'.glb',glb,'model/gltf-binary');
 else{
  if(glb.length>15000000)glb=modelGLB(m,frame,true);
  let state=simState(frame,glb);
  if(kind==='zm3d')saveBytes(name+'.zm3d',JSON.stringify({format:'zmrobo-3d-project',version:1,...state}),'application/json');
  else saveBytes(name+'.robomost',await projectBundle(state))
 }notify((rfT("formats.8b9bf92ef")+" ")+name)
}

// STEP AP214. Component definitions are shared, placements are per occurrence.
// VEX uses the original STEP's B-Rep surfaces. Other parts use welded triangular facets.
RF.cad={};
async function nativeCad(n){
 if(!RF.cad[n])await loadScript('cad/'+String(n).padStart(3,'0')+'.js');
 let cell=RF.cad[n];if(!cell)throw Error((rfT("formats.f1d80ade2")+" ")+n);
 return {...cell,body:str(await inflate(un64(cell.body)))}
}
// The VEX motor STEP in cad/005.js stores its output as a separate final shell.
function driveCAD(body,spin){
 const r=rotorPose('VX-228-2560',spin);
 return body.replace(/#(\d+)=(CARTESIAN_POINT|DIRECTION)\('',\(([^()]+)\)\s*\);/g,(line,num,kind,coords)=>{
  if(+num<RF.cad[5].rotorStart)return line;
  const xyz=coords.split(',').map(Number);if(!v3(xyz))return line;
  const pt=V(xyz).applyQuaternion(r.q);if(kind==='CARTESIAN_POINT')pt.add(r.p);
  return '#'+num+'='+kind+"('',("+pt.toArray().map(n=>n.toFixed(12)).join(',')+"));"
 })
}
function facetData(id,bare=false,spin=0,spinB=0,shape=null){
 let v=[],f=[],weld=new Map(),edges=new Map(),closed=true,moving=[];
 for(let o of (shape||assets.get(id)).children){
  if(bare&&o.userData.lid)continue;
  const key=o.userData.driveKey||'spin',turning=o.userData.rotor&&(key==='spinB'?spinB:spin);
  const g=o.geometry,xyz=g.attributes.position.array,ix=g.index.array,map=[];
  for(let i=0;i<xyz.length;i+=3){
   let p=[round(xyz[i],5),round(xyz[i+1],5),round(xyz[i+2],5)],k=(turning?key:'')+p.join();
   if(!weld.has(k)){if(turning)moving.push([v.length,key]);weld.set(k,v.length);v.push(p)}map.push(weld.get(k))
  }
  for(let j=0;j<ix.length;j+=3){
   let tri=[map[ix[j]],map[ix[j+1]],map[ix[j+2]]];
   if(new Set(tri).size<3)continue;
   let [a,b,c]=tri.map(i=>V(v[i]));if(b.sub(a).cross(c.sub(a)).lengthSq()<1e-16)continue;
   f.push(tri);
   for(let k=0;k<3;k++){
    let u=tri[k],t=tri[(k+1)%3],key;
    // String keys stay unique even when the next material adds more vertices.
    key=Math.min(u,t)+'/'+Math.max(u,t);
    let z=edges.get(key);if(!z)edges.set(key,{n:1,dir:u<t});else{z.n++;if(z.dir===(u<t)||z.n!==2)closed=false}
   }
  }
 }
 if(!f.length)throw Error((rfT("formats.e7846cd33")+" ")+id);
 for(let e of edges.values())if(e.n!==2)closed=false;
 // Weld and reject zero-area faces in local coordinates before rotating.
 if(moving.length){
  const transforms={spin:rotorPose(id,spin),spinB:rotorPose(id,spinB,'spinB')};
  for(const [idx,key] of moving){
   const rotor=transforms[key];v[idx]=V(v[idx]).applyQuaternion(rotor.q).add(rotor.p).toArray()
  }
 }
 return {v,f,closed}
}
function stepCoord(x){let z=round(x,9);return String(z).includes('e')?z.toExponential(10).replace('e','E'):Number.isInteger(z)?z+'.':String(z)}
async function stepFile(m,notifyProgress=()=>{}){
 needParts(m);await prepare(m.items);
 let chunks=[],rows=[],num=0,productMap=new Map(),summary={solid:0,surface:0,faceted:0,closed:0,open:0,details:[]};
 function flush(){if(rows.length){chunks.push(rows.join('\n')+'\n');rows=[]}}
 const add=body=>{let i=++num;rows.push('#'+i+'='+body+';');if(rows.length>12000)flush();return '#'+i};
 const nums=a=>a.map(stepCoord).join(','),point=p=>add("CARTESIAN_POINT('',("+nums(p)+"))"),direction=p=>add("DIRECTION('',("+nums(p)+"))");
 const place=(p,q)=>add("AXIS2_PLACEMENT_3D('',"+point(p)+','+direction(V([0,0,1]).applyQuaternion(q).toArray())+','+direction(V([1,0,0]).applyQuaternion(q).toArray())+')');
 const name=s=>String(s).replace(/[^a-zA-Z0-9._ ()-]/g,'_').slice(0,100);
 rows.push("ISO-10303-21;","HEADER;","FILE_DESCRIPTION(('RoboForma assembly in millimetres'),'2;1');","FILE_NAME('RoboForma.step','"+new Date().toISOString().slice(0,19)+"',('RoboForma'),(''),'RoboForma 0.1.4','RoboForma','');","FILE_SCHEMA(('AUTOMOTIVE_DESIGN'));","ENDSEC;","DATA;");
 let app=add("APPLICATION_CONTEXT('core data for automotive mechanical design processes')");
 add("APPLICATION_PROTOCOL_DEFINITION('international standard','automotive_design',2000,"+app+")");
 let pc=add("PRODUCT_CONTEXT('',"+app+",'mechanical')"),dc=add("PRODUCT_DEFINITION_CONTEXT('part definition',"+app+",'design')");
 let length=add('(LENGTH_UNIT() NAMED_UNIT(*) SI_UNIT(.MILLI.,.METRE.))'),angle=add('(NAMED_UNIT(*) PLANE_ANGLE_UNIT() SI_UNIT($,.RADIAN.))'),solid=add('(NAMED_UNIT(*) SI_UNIT($,.STERADIAN.) SOLID_ANGLE_UNIT())');
 let precision=add("UNCERTAINTY_MEASURE_WITH_UNIT(LENGTH_MEASURE(1.E-5),"+length+",'distance_accuracy_value','')");
 let ctx=add("(GEOMETRIC_REPRESENTATION_CONTEXT(3) GLOBAL_UNCERTAINTY_ASSIGNED_CONTEXT(("+precision+")) GLOBAL_UNIT_ASSIGNED_CONTEXT(("+[length,angle,solid].join(',')+")) REPRESENTATION_CONTEXT('','3D'))");
 let zero=place([0,0,0],Q());
 function product(label,kind,items){
  let n=name(label),prod=add("PRODUCT('"+n+"','"+n+"','',("+pc+"))"),form=add("PRODUCT_DEFINITION_FORMATION('','',"+prod+")"),def=add("PRODUCT_DEFINITION('design','',"+form+','+dc+')');
  let ds=add("PRODUCT_DEFINITION_SHAPE('','',"+def+')'),rep=add(kind+"('',("+[zero,...items].join(',')+'),'+ctx+')');
  add('SHAPE_DEFINITION_REPRESENTATION('+ds+','+rep+')');add("PRODUCT_RELATED_PRODUCT_CATEGORY('part',$,("+prod+"))");return {def,rep}
 }
 const belts=new Map(m.items.filter(a=>a.belt).map(a=>[a.id+'@band'+a.u,a]));
 const geoId=a=>a.belt?a.id+'@band'+a.u:a.id+(a.spin?'@rotor'+a.spin:'')+(a.spinB?'@second'+a.spinB:'')+(openings(a,m.items)?'@'+openings(a,m.items):'');let ids=[...new Set(m.items.map(geoId))],n=0;
 for(let partKey of ids){
  let id=partKey.split('@')[0],spin=Number(partKey.split('@rotor')[1]?.split('@')[0])||0,spinB=Number(partKey.split('@second')[1])||0;notifyProgress(++n,ids.length,id);await new Promise(r=>setTimeout(r,0));
  let d=meta(id),list=[],type='MANIFOLD_SURFACE_SHAPE_REPRESENTATION';
  if(d.b==='v'&&!belts.has(partKey)){
   let s=await nativeCad(d.src),offset=num;flush();chunks.push((spin&&id==='VX-228-2560'?driveCAD(s.body,spin):s.body).replace(/#(\d+)/g,(_,i)=>'#'+(+i+offset))+'\n');num+=s.max;
   list=s.ids.filter(i=>id!=='VX-228-2540'||!iqSlots.some(r=>r.body===i&&(r.name==='radio'||partKey.includes('@')&&partKey.includes(r.name)))).map(i=>'#'+(i+offset));
   if(!s.surface){type='ADVANCED_BREP_SHAPE_REPRESENTATION';summary.solid+=list.length}else summary.surface+=list.length;
   summary.details.push(id+' · CAD · '+list.length+(s.surface?(" "+rfT("formats.d3087d064")):(" "+rfT("formats.f2bf9ef0d"))))
  }else{
   const band=belts.get(partKey),obj=band?partObject(band,false,false,m.items):null;
   let {v,f,closed}=facetData(id,partKey.includes('@lid'),spin,spinB,obj),vs=v.map(point),faces=[];
   if(obj)freeParts(obj);
   for(let t of f){
    let [a,b,c]=t.map(i=>V(v[i])),axis=b.sub(a).normalize(),normal=axis.clone().cross(c.sub(a)).normalize();
    let placement=add("AXIS2_PLACEMENT_3D('',"+vs[t[0]]+','+direction(normal.toArray())+','+direction(axis.toArray())+')');
    let plane=add("PLANE('',"+placement+')'),loop=add("POLY_LOOP('',("+t.map(i=>vs[i]).join(',')+"))");
    let edge=add("FACE_OUTER_BOUND('',"+loop+',.T.)');faces.push(add("FACE_SURFACE('',("+edge+"),"+plane+",.T.)"))
   }
   let shell=add((closed?'CLOSED_SHELL':'OPEN_SHELL')+"('',("+faces.join(',')+"))");
   if(closed){summary.closed++;type='FACETED_BREP_SHAPE_REPRESENTATION';list.push(add("FACETED_BREP('"+name(id)+"',"+shell+')'))}
   else{summary.open++;list.push(add("SHELL_BASED_SURFACE_MODEL('"+name(id)+"',("+shell+"))"))}
   summary.faceted++;summary.details.push(id+' · '+f.length+(" "+rfT("formats.bf22651ae")+" ")+(closed?rfT("formats.badcef1f9"):rfT("formats.9922ca97e")))
  }
  productMap.set(partKey,product(id,type,list))
 }
 let placements=m.items.map(a=>place(a.p,Q(a.q))),top=product('RoboForma','SHAPE_REPRESENTATION',placements);
 m.items.forEach((a,i)=>{
  let child=productMap.get(geoId(a)),occ=add("NEXT_ASSEMBLY_USAGE_OCCURRENCE('"+(i+1)+"','"+name(a.id)+"','',"+top.def+','+child.def+',$)');
  let ds=add("PRODUCT_DEFINITION_SHAPE('Placement','',"+occ+')'),xf=add("ITEM_DEFINED_TRANSFORMATION('','',"+zero+','+placements[i]+')');
  let rel=add("(REPRESENTATION_RELATIONSHIP('','',"+child.rep+','+top.rep+') REPRESENTATION_RELATIONSHIP_WITH_TRANSFORMATION('+xf+') SHAPE_REPRESENTATION_RELATIONSHIP())');
  add('CONTEXT_DEPENDENT_SHAPE_REPRESENTATION('+rel+','+ds+')')
 });
 rows.push('ENDSEC;','END-ISO-10303-21;');flush();return {blob:new Blob(chunks,{type:'model/step'}),summary}
}
function stepDialog(){
 needParts(project);
 let scope=selection.size?("<label class=\"row\"><input type=\"checkbox\" id=\"stepSelection\"> "+rfT("formats.377558a8d"))+selection.size+')</label>':'';
 modal(rfT("formats.a366f7ab0"),("<p>"+rfT("formats.48110e669")+"</p>")+scope+(project.wires?.length?("<p>"+rfT("formats.6c92a44cb")+"</p>"):'')+
 ("<p>"+rfT("formats.68a22acfe")+"</p><small>"+rfT("formats.aa525c7d9")+"</small>"),rfT("formats.94c680496"),async()=>{
  let m=clone(project);if($('stepSelection')?.checked)m.items=m.items.filter(a=>selection.has(a.u));let name=fileStem();
  $('modal').innerHTML=("<h2>"+rfT("formats.bdc1fae3c")+"</h2><p id=\"cadState\">"+rfT("formats.a3699be69")+"</p>");
  let {blob,summary}=await stepFile(m,(i,n,id)=>{if($('cadState'))$('cadState').textContent=i+' / '+n+' · '+id});
  saveBytes(name+'.step',blob);
  modal(rfT("formats.7c5abea9a"),'<b>'+m.items.length+(" "+rfT("formats.bb44f9f63")+" ")+round(blob.size/1e6,1)+(" "+rfT("formats.6eaae42a3")+"</b><p>"+rfT("formats.c798704e9")+"</p>")+summary.details.map(esc).join('<br>'))
 })
}
