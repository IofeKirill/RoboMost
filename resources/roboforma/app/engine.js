'use strict';
// Millimetres, right-handed, Y up. Part coordinates stay local until placement.
const V=(a=[0,0,0])=>new T.Vector3(...a),Q=(a=[0,0,0,1])=>new T.Quaternion(...a).normalize(),RAD=Math.PI/180;
const byId=new Map(RF.list.map(m=>[m.id,m])),meta=id=>byId.get(id),uid=()=>globalThis.crypto?.randomUUID?.()||Math.random().toString(36).slice(2)+Date.now();
const clone=x=>JSON.parse(JSON.stringify(x)),clamp=(n,a,b)=>Math.max(a,Math.min(b,n)),round=(v,d=4)=>+v.toFixed(d),pretty=a=>Array.from(a,v=>round(v,5));
const brandName={l:'LEGO',z:'ZMROBO',v:'VEX IQ',get '*'(){return rfT("engine.9b362ca85")}},spacing={l:8,z:10,v:12.7,'*':1};
const ctrlById={'95646':'EV3','53788':'NXT','BB1142C01':'SPIKE','BE-5166':'E7','BE-5148':'E6','BE-5147':'M6','VX-228-2540':'IQ1','VX-228-6480':'IQ2'};
const motors=['95658','99455','53787','54675','54696','BE-3582','BE-3570','BE-3571','BE-3579','BE-3581','VX-228-2560'];
const roleTitle={get part(){return rfT("engine.0254e12ef")},get controller(){return rfT("engine.96e09ee51")},get motor(){return rfT("engine.bbd55f630")},get left(){return rfT("engine.85a6381d9")},get right(){return rfT("engine.53ffb2873")},get support(){return rfT("engine.2fe681919")},get light(){return rfT("engine.726f3e017")},get color(){return rfT("engine.84b22ed2a")},get sonar(){return rfT("engine.e0b011e70")},get gyro(){return rfT("engine.29eeb2990")},get touch(){return rfT("engine.e8fff47b2")},get camera(){return rfT("engine.a71a775fd")}};
function guess(id){return wireHub({id})?'controller':motors.includes(id)||zmType(meta(id))===zmGroups[1]?'motor':({'95648':'touch','95650':'color','95652':'sonar','99380':'gyro','BE-1756':'camera','BE-1743':'camera','BE-1158':'light','BE-1245':'sonar','BE-1624':'touch','BE-2626':'gyro','37316C01':'sonar','37308C01':'color','37312C01':'touch','55969':'light','53792':'sonar','53793':'touch','BP-9126':'support'})[id]||'part'}
// Some ZM archives mark pin bores, screw bores and cross sections alike as AxleHole.
// ID-specific exceptions below were checked against the local mesh sections in mm.
const thinRound=new Set(['BP-8975','BP-8976','BP-8977','BP-8978','BP-8979','BP-8980','BP-8981','BP-8982','BP-8993','BP-8994','BP-8995','BP-9312','BP-9313']);
const shortBores=new Set(['BE-9529','BE-1008','BE-3588','BP-8891','BP-8888','BP-8893','BP-8890','BP-8894','BP-8892','BM-3071']);
const screwBores=new Set(['BE-1165','BE-5171','BP-8983','BP-8984','BM-3058','BM-3059']);
const roundIndex={'BP-7080':[3],'BP-7626':[8,9,10,11],'BP-8813':[2,5,8],'BP-3960':[6,7]};
function calibrateZM(d){
 const old=d.ports,remap=[];
 d.ports=[];
 old.forEach((x,i)=>{
  remap[i]=-1;let t=x.t;
  if(t==='PinHole'){
   // An additional point on each outer face of a thin part is still the same bore.
   if(old.some(y=>{
    if(y.t!=='AxleHole'||Math.abs(V(x.n).dot(V(y.n)))<.999)return false;
    const v=V(x.p).sub(V(y.p));
    return v.length()<5.02&&v.cross(V(y.n)).length()<.025
   }))return;
   if(d.id==='BE-9529')t='ScrewHole'
  }else if(t==='AxleHole'){
   if(thinRound.has(d.id)||roundIndex[d.id]?.includes(i)||(d.id==='BP-8890'&&x.len>20))t='PinHole';
   else if((shortBores.has(d.id)&&x.len<4.6)||d.id==='BP-8891'&&i>0)return; // small bores without a matching shaft
   else if(x.len<4.6||screwBores.has(d.id)||d.id.startsWith('BM-30')||d.id==='BE-9529'&&x.len>20)t='ScrewHole'
  }else if(t==='Axle'&&/^BM-(30|72)/.test(d.id))t='Screw';
  else if(t==='Pin'&&(d.id==='BM-3058'||d.id==='BM-3059'))return;
  remap[i]=d.ports.length;d.ports.push({...x,t})
 });
 d.legacy=d.legacy.map(i=>remap[i]??-1)
}
for(const d of RF.list){
 const pts=[];for(let [type,p,n,len] of d.pts){
  const pitch=spacing[d.b];let count=d.b!=='v'&&['Pin','PinHole','Axle','AxleHole'].includes(type)?clamp(Math.round(len/pitch),1,30):1;
  for(let i=0;i<count;i++){const pos=V(p).addScaledVector(V(n),pitch*(i-(count-1)/2));pts.push({t:type,p:pretty(pos),n,len})}
 }
 // A coaxial PinHole/AxleHole pair in the ZM library represents a single round bore.
 // Store a map so that older projects still reference the correct physical openings.
 d.ports=[];d.legacy=[];
 for(let x of pts){
  const roundBore=d.b==='z'&&x.t==='AxleHole'&&pts.some(t=>t.t==='PinHole'&&V(x.p).distanceToSquared(V(t.p))<.0004&&Math.abs(V(x.n).dot(V(t.n)))>.999);
  d.legacy.push(roundBore?-1:d.ports.length);if(!roundBore)d.ports.push(x)
 }
 if(d.b==='z')calibrateZM(d)
}
// Keep legacy cable positions for round trips while wiring is disabled.
const cableIds=new Set(['55804','55805','55806','VX-228-2780']);
const isCable=id=>cableIds.has(meta(id)?.orig||id);


function makeStep(name=''){return {name,note:'',arrow:'',ax:50,ay:44,photo:'',view:null,manual:false,review:false}}
for(const d of RF.stockParts) if(!byId.has(d.id))byId.set(d.id,{...d,ports:[],legacy:[]});
function stockModel(i){
 const t=RF.stock[i], m=fresh('',t.title),groups=new Map(),seen=new Set();
 Object.assign(m.robot,{front:'+X',controller:t.controller,diameter:t.diameter,track:t.track});
 m.items=t.items.map(([id,p,q,role,port,group])=>{
  const a=instance(id,'',p,q);
  if(group>=0){
    if(!groups.has(group))groups.set(group,uid());
    a.g=groups.get(group);
    if(seen.has(a.g)&&!['left','right'].includes(role)){role='part';port=''}
    seen.add(a.g);
  }
  if(Object.hasOwn(roleTitle,role))a.role=role;
  a.port=port;return a
 });
 const counts=new Map();
 for(const a of m.items)counts.set(a.g,1+(counts.get(a.g)||0));
 for(const a of m.items)if(counts.get(a.g)===1)a.g='';
 rebuildLinks(m);return validate(m)
}
function fresh(kit='',title=rfT("engine.32abfc576"),b='l'){
 return {format:'RoboForma',version:1,portSchema:2,title,...(arguments[1]===undefined?{titleKey:'ui.newTitle'}:{}),brand:RF.kits[kit]?.b||(kit?b:'*'),kit,counts:{},strict:false,items:[],links:[],wires:[],steps:[makeStep()],robot:{controller:'EV3',front:'+Z',diameter:56,track:120,mass:550,rpm:160,gear:1},page:{layout:1,land:false,frame:true,parts:true,highlight:true,guide:false,bom:true}}}
function instance(id,c='',p=[0,0,0],q=[0,0,0,1],s=0){return {u:uid(),id,c:String(c),p:pretty(p),q:Q(q).toArray(),s,g:'',hide:false,role:guess(id),port:'',aim:'auto',rev:false}}
const v3=(p,n=3)=>Array.isArray(p)&&p.length===n&&p.every(x=>Number.isFinite(x)&&Math.abs(x)<100000);
function validate(m){
 if(!m||m.format!=='RoboForma'||m.version!==1||!Array.isArray(m.items)||!Array.isArray(m.steps)||m.steps.length<1||m.steps.length>1000||m.items.length>2000)throw Error(rfT("engine.20649d7d5"));
 let ids=new Map(),res=fresh(Object.hasOwn(RF.kits,m.kit)?m.kit:'',String(m.title||rfT("engine.48b486d9c")).slice(0,100),Object.hasOwn(brandName,m.brand)?m.brand:'l');
 res.strict=!!m.strict;for(let k of Object.keys(RF.kits))if(m.counts?.[k])res.counts[k]=clamp(Math.floor(Number(m.counts[k]))||1,1,100);
 const active=kitSelection(m);
 applyKits(res,active);
 res.strict=!!m.strict&&!!res.kit;
 res.steps=m.steps.map(t=>({...makeStep(),name:String(t.name||'').slice(0,120),note:String(t.note||'').slice(0,5000),manual:!!t.manual,review:!!t.review,ax:clamp(Number(t.ax)||50,2,98),ay:clamp(Number(t.ay)||44,2,98),photo:typeof t.photo==='string'&&t.photo.length<2500000&&/^data:image\/(?:png|jpeg|webp);base64,[A-Za-z0-9+/=]+$/.test(t.photo)?t.photo:'',arrow:['↑','↓','←','→','↖','↗','↘','↙'].includes(t.arrow)?t.arrow:'',view:v3(t.view?.p)&&v3(t.view?.t)?{p:t.view.p,t:t.view.t}:null}));
 res.items=m.items.map(r=>{
  if(!meta(r.id)||!v3(r.p)||!v3(r.q,4)||!Number.isInteger(r.s)||!res.steps[r.s]||typeof r.u!=='string'||!/^[\w-]{1,90}$/.test(r.u)||ids.has(r.u))throw Error((rfT("engine.3ed567728")+" ")+String(r.id).slice(0,50));
  let a={...instance(r.id,String(r.c||(meta(r.id).b==='v'?meta(r.id).default:'')).slice(0,24),r.p,r.q,r.s),u:r.u,g:String(r.g||'').slice(0,90),hide:!!r.hide,role:Object.hasOwn(roleTitle,r.role)?r.role:guess(r.id),port:String(r.port||'').slice(0,7),aim:['auto','forward','down','right','left','back','up'].includes(r.aim)?r.aim:'auto',rev:!!r.rev};if(motorDrive.has(a.id)&&Number.isFinite(r.spin)&&r.spin%360)a.spin=r.spin%360;if(a.id===twinHub&&Number.isFinite(r.spinB)&&r.spinB%360)a.spinB=r.spinB%360;if(a.id==='VX-228-2540'&&a.c.toLowerCase()==='#54585a')a.c=meta(a.id).default;ids.set(a.u,a);return a});
 const deferred=res.items.filter(a=>isCable(a.id));
 for(let a of deferred)ids.delete(a.u);
 if(deferred.length)res.items=res.items.filter(a=>!isCable(a.id));
 if(Array.isArray(m.deferredCables))for(let a of m.deferredCables.slice(0,2000)){
  if(a&&isCable(a.id)&&v3(a.p)&&v3(a.q,4)){
   const cable=instance(a.id,String(a.c||'').slice(0,24),a.p,a.q,Number.isInteger(a.s)&&res.steps[a.s]?a.s:0);
   if(typeof a.u==='string'&&/^[\w-]{1,90}$/.test(a.u))cable.u=a.u;
   deferred.push(cable)
  }
 }
 if(deferred.length)res.deferredCables=deferred.slice(0,2000);
 const used=new Set();
 const restoreIndex=(a,i)=>a&&Number.isInteger(i)?(m.portSchema===2?i:meta(a.id).legacy?.[i]??-1):-1;
 for(let l of (Array.isArray(m.links)?m.links:[]).slice(0,30000)){
  if(!l)continue;
  const a=ids.get(l.a),b=ids.get(l.b),i=restoreIndex(a,l.i),j=restoreIndex(b,l.j);
  if(!a||!b||a===b||!meta(a.id).ports[i]||!meta(b.id).ports[j])continue;
  if(meta(a.id).ports[i].t==='IQPack'||meta(b.id).ports[j].t==='IQPack'){
   if(used.has(a.u+':'+i)||used.has(b.u+':'+j))continue;
   restorePack(a,i,b,j)
  }
  if(!fits(a,i,b,j))continue;
  let left=a.u+':'+i,right=b.u+':'+j;if(used.has(left)||used.has(right))continue;
  used.add(left);used.add(right);res.links.push({a:a.u,i,b:b.u,j})
 }
 let cfg=m.robot||{};for(const k of ['diameter','track','mass','rpm','gear'])if(Number.isFinite(cfg[k])&&cfg[k]>0)res.robot[k]=cfg[k];
 if(['+X','-X','+Z','-Z'].includes(cfg.front))res.robot.front=cfg.front;
 if(['E6','E7','EV3','M6','IQ1','IQ2','SPIKE','NXT','UNO'].includes(cfg.controller))res.robot.controller=cfg.controller;
 for(let k in res.page)if(typeof m.page?.[k]==='boolean')res.page[k]=m.page[k];
 res.page.layout=[1,2,3,4,6].includes(+m.page?.layout)?+m.page.layout:1;
 const brains=res.items.filter(a=>['IQ1','IQ2'].includes(ctrlById[a.id]));
 if(brains.length===1&&res.items.every(a=>!ctrlById[a.id]||a===brains[0]))res.robot.controller=ctrlById[brains[0].id];
 syncBelts(res,m);cleanNodeSteps(res,m);restoreTextKeys(m,res);cleanRoutes(res,m);normalizePaper(res,m);return res
}
const pos=(a,p)=>V(p).applyQuaternion(Q(a.q)).add(V(a.p)),direction=(a,n)=>V(n).applyQuaternion(Q(a.q)).normalize();
// An output is independent of the case. Each record maps a central bearing,
// the holes on the output disc and the coloured mesh groups in our assets.
const twinHub='BE-5168';
// Independent keyed outputs may be coaxial. Follow the actual port touched,
// never infer the other output by collinearity.
const motorDrive=new Map([
 [twinHub,[42,[38,39,40,41,42],[]]],
 ['95658',[24,[13,14,15,16,17,18,19,20,23,24,25],[0]]],
 ['99455',[13,[13],[0]]],['53787',[21,[12,13,14,15,16,17,18,19,20,21,22],[2]]],
 ['54675',[37,[32,33,34,35,36,37],[]]],['54696',[22,[18,19,20,21,22,23],[]]],
 ['BE-3570',[2,[0,1,2,3,4,5,6,7,8,9,10],[0]]],['BE-3571',[10,[10],[3]]],
 ['BE-3579',[4,[0,1,2,3,4,23],[1,2]]],['BE-3581',[4,[0,1,2,3,4,23],[1,3]]],
 ['BE-3582',[29,[15,23,26,27,28,29],[2,3]]],['VX-228-2560',[11,[11],[2]]]
]);
const twinSecond=[47,[43,44,45,46,47],[]];
function rotorKey(a,i){
 if(a.id===twinHub&&twinSecond[1].includes(i))return 'spinB';
 return motorDrive.get(a.id)?.[1].includes(i)?'spin':null
}
function rotorDefinition(id,key){return key==='spinB'&&id===twinHub?twinSecond:motorDrive.get(id)}
function markRims(g,id){
 const drive=motorDrive.get(id);if(!drive)return;
 for(const index of drive[2])g.children[index].userData.rotor=true;
 if(id!==twinHub&&id!=='54675'&&id!=='54696')return;
 // SPIKE shares teal between the rear case and output. The stationary
 // index mark is on the white case. Only the upper mark moves.
 for(const k of id===twinHub?[2]:[1,2]){
  const o=g.children[k],src=o.geometry,ix=src.index.array,xyz=src.attributes.position;
  const slide=[],body=[];
  for(let f=0;f<ix.length;f+=3){
   const moving=id===twinHub?xyz.getX(ix[f])<0:k===1?xyz.getZ(ix[f])>-15:f>=32*3;
   (moving?slide:body).push(ix[f],ix[f+1],ix[f+2])
  }
  function subset(v){
   const keys=[...new Set(v)],ids=new Map(keys.map((j,i)=>[j,i])),geom=new T.BufferGeometry();
   for(const [name,attr] of Object.entries(src.attributes)){
    const n=attr.itemSize,buf=new Float32Array(keys.length*n);
    keys.forEach((j,i)=>buf.set(attr.array.subarray(j*n,(j+1)*n),i*n));
    geom.setAttribute(name,new T.BufferAttribute(buf,n))
   }
   geom.setIndex(v.map(j=>ids.get(j)));return geom
  }
  o.geometry=subset(body);
  const rotor=new T.Mesh(subset(slide),o.material);rotor.userData.rotor=true;
  if(id===twinHub){
   o.userData.rotor=true;
   rotor.userData.driveKey='spinB'
  }
  g.add(rotor);src.dispose()
 }
}
function rotorSocket(a,i){return !!rotorKey(a,i)}
function rotorPose(id,deg,key='spin'){
 const def=meta(id).ports[rotorDefinition(id,key)[0]],axis=V(def.n).normalize(),p=V(def.p);
 const q=Q().setFromAxisAngle(axis,deg*RAD);
 return {p:p.clone().sub(p.applyQuaternion(q)),q}
}
function moveRotor(model,a){
 if(!motorDrive.has(a.id))return;
 for(const child of model.children)if(child.userData.rotor){
  const key=child.userData.driveKey||'spin',{p,q}=rotorPose(a.id,a[key]||0,key);
  child.position.copy(p);child.quaternion.copy(q);child.updateMatrix()
 }
}
function port(a,i){
 const s=meta(a.id).ports[i];
 let p=V(s.p),n=V(s.n);
 const key=(a.spin||a.spinB)&&rotorKey(a,i);
 if(key&&a[key]){
  const r=rotorPose(a.id,a[key],key);p.applyQuaternion(r.q).add(r.p);n.applyQuaternion(r.q)
 }
 const q=Q(a.q);
 return {t:s.t,p:p.applyQuaternion(q).add(V(a.p)),n:n.applyQuaternion(q).normalize(),i}
}
const spindlePort=t=>/^(Axle|AxleHole|Square|SquareHole)$/.test(t);
const sameAxis=(a,b,tol=.32)=>Math.abs(a.n.dot(b.n))>.9999&&a.p.clone().sub(b.p).cross(b.n).length()<tol;
function driveAxes(m,a){
 const motor=motorDrive.get(a.id);
 if(a.id===twinHub)return [motor,twinSecond].map(([i,indices],j)=>({
  ...port(a,i),name:j?rfT("engine.3022e7a65"):rfT("engine.ec2bed322"),
  used:m.links.some(l=>l.a===a.u&&indices.includes(l.i)||l.b===a.u&&indices.includes(l.j))
 }));
 if(motor)return [port(a,motor[0])];
 const d=meta(a.id),out=[],occupied=new Set();
 for(const l of m.links){if(l.a===a.u)occupied.add(l.i);if(l.b===a.u)occupied.add(l.j)}
 const centre=bound(a).getCenter(V());
 for(let i=0;i<d.ports.length;i++){
  const t=d.ports[i].t;
  if(!spindlePort(t)&&!(/^Wheel|^Tire/.test(t)||t==='PinHole'&&(d.cat==='Передачи'||d.cat==='Колёса'||occupied.has(i)&&!d.ports.some(p=>spindlePort(p.t)))))continue;
  const p=port(a,i),found=out.find(q=>sameAxis(q,p,.02));
  if(found){if(occupied.has(i))found.used=true;continue}
  p.used=occupied.has(i);p.dist=centre.clone().sub(p.p).cross(p.n).length();out.push(p)
 }
 return out.sort((x,y)=>Number(y.used)-Number(x.used)||Number(spindlePort(y.t))-Number(spindlePort(x.t))||x.dist-y.dist||x.i-y.i)
}
function drivePlan(m,seed,index){
 const centers=driveAxes(m,seed),axis=centers.find(p=>p.i===index)||centers[0];if(!axis)return null;
 const links=new Map(),items=wireMap(m.items);
 const connect=(a,i,b,j)=>{if(!links.has(a))links.set(a,[]);links.get(a).push({i,b:items.get(b),j})};
 for(const l of m.links){connect(l.a,l.i,l.b,l.j);connect(l.b,l.j,l.a,l.i)}
 const moving=new Map([[seed.u,rotorKey(seed,axis.i)]]),rows=[],blocked=b=>({error:rfT('engine.blocked',meta(b.id).name,b.s+1)});
 for(const [u,key] of moving){
  const a=items.get(u),motor=rotorDefinition(a.id,key);
  if(motor&&!sameAxis(axis,port(a,motor[0])))return blocked(a);
  rows.push({a,key,sign:motor?Math.sign(port(a,motor[0]).n.dot(axis.n)):0});
  for(const {i,b,j} of links.get(u)||[]){
   if(!b||motor&&rotorKey(a,i)!==key)continue;
   const x=port(a,i),y=port(b,j),aligned=sameAxis(axis,x),roundBearing=[x.t,y.t].some(t=>t==='PinHole'||t==='ShaftWasher'||/^(Turn|VTurn|VRing)/.test(t));
   // Round holes on this axis locate the shaft without transmitting torque.
   if(roundBearing&&aligned)continue;
   if(motorDrive.has(b.id)&&!rotorSocket(b,j))return blocked(b);
   if(moving.has(b.u)){
    if(b.id===twinHub&&moving.get(b.u)!==rotorKey(b,j))return blocked(b);
    continue
   }
   if(roundBearing&&!aligned&&y.t!=='Pin'&&y.t!=='Axle'&&y.t!=='Square'&&(links.get(b.u)?.length||0)>1)return blocked(b);
   if(!motorDrive.has(b.id)&&['controller','light','camera','gyro','touch','sonar','color'].includes(b.role))return blocked(b);
   moving.set(b.u,rotorKey(b,j))
  }
 }
 return {rows,axis}
}
// Calculate every preview relative to the original pose to avoid drift.
// Preview transforms stay outside the document until the gesture ends.
function drivePoses(plan,degrees){
 const {axis,rows}=plan,r=Q().setFromAxisAngle(axis.n,degrees*RAD);
 return rows.map(({a,sign,key})=>{
  const next={...a};
  if(sign)next[key]=round(((a[key]||0)+sign*degrees)%360,7);
  else rigid([next],axis.p,r);
  return next
 })
}
function applyDrive(plan,degrees){
 if(!plan||plan.error||!Number.isFinite(degrees)||!degrees)return false;
 const poses=drivePoses(plan,degrees);
 plan.rows.forEach(({a,sign,key},i)=>{
  const next=poses[i];
  if(sign){if(next[key])a[key]=next[key];else delete a[key]}
  else {a.p=next.p;a.q=next.q}
 });
 return true
}


const allowed=new Set(['Pin/PinHole','Axle/PinHole','Axle/AxleHole','Screw/ScrewHole','Ball/Race','Tire/Wheel','TurnB/TurnT','TrackShoe1/TrackShoe2']);
function can(a,b){return allowed.has(a+'/'+b)||allowed.has(b+'/'+a)}
function sameSystem(a,b){return !!a&&!!b&&a.u!==b.u&&meta(a.id).b===meta(b.id).b}
function bound(a){const path=beltCache.get(a);if(a.belt&&path?.box)return path.box.clone();const d=meta(a.id);return new T.Box3(V(d.lo),V(d.hi)).applyMatrix4(new T.Matrix4().compose(V(a.p),Q(a.q),new T.Vector3(1,1,1)))}
function bounds(items){let b=new T.Box3();for(const a of items)b.union(bound(a));return b}
// IQ packs are keyed. Matching the two centre points and the normal does not
// distinguish between the two ends of the rails. Check the entire relative pose.
function packOrientation(a,x,b,y){
 if(x.t!=='IQPack'&&y.t!=='IQPack')return true;
 const pack=x.t==='IQPack'?a:b,hub=pack===a?b:a;
 return Q(hub.q).multiply(Q().setFromAxisAngle(V([0,1,0]),-Math.PI/2)).angleTo(Q(pack.q))<.003
}
function restorePack(a,i,b,j){
 const x=port(a,i),y=port(b,j);
 if(!can(x.t,y.t)||x.p.distanceTo(y.p)>=.32||packOrientation(a,x,b,y))return;
 const pack=x.t==='IQPack'?a:b,hub=pack===a?b:a;
 const bay=x.t==='IQBay'?x:y;
 if(pack.id!=='VX-228-7045'||bay.t!=='IQBay'||x.n.dot(y.n)<.999)return;
 pack.q=Q(hub.q).multiply(Q().setFromAxisAngle(V([0,1,0]),-Math.PI/2)).toArray();
 pack.p=pretty(bay.p.toArray())
}
function fits(a,i,b,j,tol=.32){
 if(!sameSystem(a,b)||!meta(a.id).ports[i]||!meta(b.id).ports[j])return false;
 const x=port(a,i),y=port(b,j);return can(x.t,y.t)&&x.p.distanceTo(y.p)<tol&&acceptableDirection(x,y)&&packOrientation(a,x,b,y)
}
function rebuildLinks(m,only=null){
 let links=[],space=new Map(),used=new Set();
 const key=p=>[p.x,p.y,p.z].map(x=>Math.floor(x)).join(',');
 const items=only?m.items.slice().sort((x,y)=>Number(only.has(x.u))-Number(only.has(y.u))):m.items;
 
 for(let a of items){
  let ports=meta(a.id).ports.map((_,i)=>port(a,i));
  for(let x of ports){

   if(used.has(a.u+':'+x.i))continue;
   let closest=null,best=.29;
   for(let dx=-1;dx<=1;dx++)for(let dy=-1;dy<=1;dy++)for(let dz=-1;dz<=1;dz++){
    const bin=space.get([Math.floor(x.p.x)+dx,Math.floor(x.p.y)+dy,Math.floor(x.p.z)+dz].join(','));
    if(!bin)continue;
    for(let [b,y] of bin){
     if(!sameSystem(a,b)||!can(x.t,y.t)||used.has(b.u+':'+y.i))continue;
     let d=x.p.distanceTo(y.p);
     if(d<best&&acceptableDirection(x,y)&&packOrientation(a,x,b,y)){best=d;closest={a:a.u,i:x.i,b:b.u,j:y.i}}
    }
   }
   if(closest){links.push(closest);used.add(a.u+':'+x.i);used.add(closest.b+':'+closest.j)}
  }
  for(const x of ports){let k=key(x.p);if(!space.has(k))space.set(k,[]);space.get(k).push([a,x])}
 }
 m.links=links;return links
}
function rigid(items,pivot,rotation,shift=V()){
 for(const a of items){a.p=pretty(V(a.p).sub(pivot).applyQuaternion(rotation).add(pivot).add(shift));a.q=rotation.clone().multiply(Q(a.q)).normalize().toArray()}
}
// Compute a rigid alignment without mutating either the scene or the undo stack.
function alignment(a,i,b,j,flip=false,twist=0){
 if(!sameSystem(a,b))throw Error(rfT("engine.209e879d2"));
 const x=port(a,i),y=port(b,j);
 if(!can(x.t,y.t))throw Error(rfT("engine.368ed5274"));
 const fixed=oriented(x.t),dest=y.n.clone().multiplyScalar(fixed?1:(x.n.dot(y.n)<0?-1:1)*(flip?-1:1));
 // The C7 has two blind bearings. Point the free end away from the housing
 // regardless of the initial angle of the axle or which part is being moved.
 const out=b.id===twinHub&&rotorSocket(b,j)?a:a.id===twinHub&&rotorSocket(a,i)?b:null;
 if(out&&['Axle','Pin'].includes(out===a?x.t:y.t)){
  const d=meta(out.id),p=d.ports[out===a?i:j];
  const away=V(d.lo).lerp(V(d.hi),.5).sub(V(p.p)).dot(V(p.n));
  if(Math.abs(away)>.2)dest.copy(y.n).multiplyScalar(Math.sign(away)*(flip?1:-1))
 }
 const q=new T.Quaternion().setFromUnitVectors(x.n,dest);
 let roll=twist*RAD;
 // A round bearing locates the axle but does not constrain its angular phase.
 if(x.t==='AxleHole'||y.t==='AxleHole'||x.t==='Square'||y.t==='Square'||fixed&& !/^(Head|Neck|Hair|Wrist|Cuff|Arm|Shoulder|VTurn|VRing|Turn24|Tread|Chain)/.test(x.t)){
  // Align a pair of cross sections up to the nearest 90-degree symmetry.
  const arm=(node,idx)=>{
   let axis=V(meta(node.id).ports[idx].n).normalize();
   let ref=Math.abs(axis.x)<.8?V([1,0,0]):V([0,1,0]);
   ref.addScaledVector(axis,-ref.dot(axis)).normalize().applyAxisAngle(axis,(meta(node.id).ports[idx].phase||0)*RAD);
   const key=rotorKey(node,idx);if(key&&node[key])ref.applyQuaternion(rotorPose(node.id,node[key],key).q);
   return ref.applyQuaternion(Q(node.q))
  };
  let u=arm(a,i).applyQuaternion(q),v=arm(b,j);
  let phase=Math.atan2(dest.dot(u.clone().cross(v)),u.dot(v)),quarter=/^(EV3|Spike|Hips|Waist)/.test(x.t)?Math.PI*2:Math.PI/2;
  roll=phase+Math.round((roll-phase)/quarter)*quarter
 }
 if(/^(EV3|Spike|Hips|Waist)/.test(x.t))q.copy(Q(b.q).multiply(Q(a.q).invert())),roll=0;
 if(x.t.startsWith('IQ')){
  const sign=(x.t==='IQPort'||x.t==='IQPack')?-1:1;
  q.copy(Q(b.q).multiply(Q().setFromAxisAngle(V([0,1,0]),sign*Math.PI/2)).multiply(Q(a.q).invert()));roll=0
 }
 if(looseBall(x.t)||looseBall(y.t))q.identity();
 q.premultiply(new T.Quaternion().setFromAxisAngle(dest,roll));
 return {pivot:x.p,rotation:q,shift:y.p.clone().sub(x.p)}
}
// Optional second bearing: solve for roll about the first pin, never translate
// a second time. Reject incompatible spacing, axes and occupied ports.
function pairAlignment(m,a,i,b,j,moving,flip=false,twist=0){
 const op=alignment(a,i,b,j,flip,twist);
 if(twist||flip||port(a,i).t!=='PinHole'||port(b,j).t!=='Pin')return op;
 const pivot=port(b,j),axis=pivot.n,used=occupiedPorts(m,moving);
 let best=46*RAD,delta=0;
 const holes=meta(a.id).ports.map((p,k)=>p.t==='PinHole'&&k!==i&&!used.has(slotKey(a,k))?port(a,k):null).filter(Boolean);
 if(!holes.length)return op;
 for(const other of m.items){
  if(moving.has(other.u)||!sameSystem(a,other))continue;
  meta(other.id).ports.forEach((s,k)=>{
   if(s.t!=='Pin'||other===b&&k===j||used.has(slotKey(other,k)))return;
   const dest=port(other,k);if(Math.abs(axis.dot(dest.n))<.99999)return;
   const w=dest.p.clone().sub(pivot.p);if(w.length()>150||w.length()<1)return;
   for(const h of holes){
    const v=h.p.clone().sub(op.pivot).applyQuaternion(op.rotation);
    if(Math.abs(h.n.clone().applyQuaternion(op.rotation).dot(axis))<.99999||Math.abs(v.dot(axis)-w.dot(axis))>.2)continue;
    const u=v.clone().projectOnPlane(axis),z=w.clone().projectOnPlane(axis);
    if(u.length()<1||Math.abs(u.length()-z.length())>.2)continue;
    const theta=Math.atan2(axis.dot(u.clone().cross(z)),u.dot(z));
    if(Math.abs(theta)<best&&v.applyAxisAngle(axis,theta).distanceTo(w)<.25){best=Math.abs(theta);delta=theta}
   }
  })
 }
 if(delta)op.rotation.premultiply(Q().setFromAxisAngle(axis,delta));
 return op
}
function slotKey(a,i){return a.u+':'+i}
function occupiedPorts(m,moving){
 const used=new Set();
 for(let l of m.links){
  // Moving away releases external connections. Internal connections of a group remain occupied.
  if(moving.has(l.a)!==moving.has(l.b))continue;
  used.add(l.a+':'+l.i);used.add(l.b+':'+l.j)
 }
 return used
}
function mate(m,items,a,i,b,j,flip=false,twist=0){
 const moving=new Set(items.map(n=>n.u));
 if(!moving.has(a.u)||moving.has(b.u))throw Error(rfT("engine.35ef6ad91"));
 const occupied=occupiedPorts(m,moving);
 if(occupied.has(slotKey(a,i))||occupied.has(slotKey(b,j)))throw Error(rfT("engine.e5874cadd"));
 if(items.length===1&&attachToFixedRod(m,a,i,b,j))return;
 const op=pairAlignment(m,a,i,b,j,moving,flip,twist);
 rigid(items,op.pivot,op.rotation,op.shift);rebuildLinks(m,moving)
}
function pointName(p){return portNames[p]||({Pin:rfT("engine.6574ce041"),PinHole:rfT("engine.941065c93"),Axle:rfT("engine.1d7840467"),AxleHole:rfT("engine.45526213f"),Screw:rfT("engine.cdc86d09f"),ScrewHole:rfT("engine.6f47cf3a8"),Wheel:rfT("engine.094e84350"),Tire:rfT("engine.6a9efa09e"),Race:rfT("engine.9360713a5"),Ball:rfT("engine.a1b17c26d"),TurnB:rfT("engine.2f4315e59"),TurnT:rfT("engine.25a44d28c"),TrackShoe1:rfT("engine.4bc05f774"),TrackShoe2:rfT("engine.4bc05f774")})[p.replace(/^(Wheel|Tire|Race|Ball)\d+$/,'$1')]||p}
function counts(m,step=-1){
 const inv=new Map();
 for(const a of [...m.items,...cableRows(m,step)]){if(step>=0&&a.s!==step)continue;
 const k=a.id+'|'+a.c;if(!inv.has(k))inv.set(k,{id:a.id,c:a.c,n:0});inv.get(k).n++}
 return [...inv.values()]
}
const flatHoses=new Set(['21766-F1','63540-F1','26438-F1','BL_5102C12']);
const legacyCombos={'9580+9585':['9580-1','9585-1'],'9686+9688':['9686-1','9688-1'],'9686+9641':['9686-1','9641-1'],'9686+9688+9641':['9686-1','9688-1','9641-1']};
const groupKits=new Map([['lego-all','l'],['zmrobo-all','z'],['vex-all','v']]);
function unlimitedBrands(picked){return new Set([...picked.keys()].map(k=>groupKits.get(k)).filter(Boolean))}
function kitSelection(m){
 const items=Array.isArray(m.kitIds)?m.kitIds:[m.kit],selection=new Map();
 for(const k of items){
  if(typeof k!=='string')continue;
  const ids=Object.hasOwn(legacyCombos,k)?legacyCombos[k]:[k];
  for(const id of ids)if(Object.hasOwn(RF.kits,id)||groupKits.has(id))
   selection.set(id,groupKits.has(id)?1:clamp(Math.trunc(Number(m.counts?.[k]))||1,1,100))
 }
 const free=unlimitedBrands(selection);
 for(const id of selection.keys())if(free.has(RF.kits[id]?.b))selection.delete(id);
 return selection
}
function applyKits(m,items){
 m.kitIds=Array.from(items.keys());m.kit=m.kitIds[0]||'';
 const brands=new Set(m.kitIds.map(id=>groupKits.get(id)||RF.kits[id]?.b));
 m.brand=brands.size===1?[...brands][0]:'*';
 m.counts=Object.fromEntries(items);if(!m.kit)m.strict=false
}
function kitRows(m){
 const totals=new Map();
 for(const [id,n] of kitSelection(m)){
  if(groupKits.has(id))continue;
  for(const [part,color,num] of RF.kits[id].rows){
   const key=part+'|'+color;
   if(!totals.has(key))totals.set(key,[part,color,0]);
   totals.get(key)[2]+=num*n
  }
 }
 return [...totals.values()]
}
function stock(m,kit=m.kit){
 let bag=new Map(),n=1;if(!kit)return bag;
 const free=unlimitedBrands(kitSelection(m));
 for(const [id,c,count] of kitRows(m)){
  if(isCable(id)&&(!m.wires?.length||id==='VX-228-2780'))continue;
  let k=id+'|'+c;if(!bag.has(k))bag.set(k,{id,c,count:0,rest:0});let r=bag.get(k);r.count+=n*count;r.rest+=n*count
 }
 for(const a of [...m.items,...cableRows(m)]){
  if(free.has(meta(a.id).b))continue;
  let k=a.id+'|'+a.c;
  if(!bag.has(k)&&a.c===meta(a.id).default&&bag.has(a.id+'|'))k=a.id+'|';
  if(!bag.has(k))bag.set(k,{id:a.id,c:a.c,count:0,rest:0});
  bag.get(k).rest--
 }
 return bag
}
function paint(d,c){if(!c&&d.b==='v')c=d.default;return (Object.hasOwn(RF.colors[d.b],c)?RF.colors[d.b][c]:null)||(/^#[0-9a-f]{6}$/i.test(c)?c.slice(1):'')}
function paintLabel(d,c){
 const hex=paint(d,c);if(!hex)return '';
 const known={'1c2026':rfT("engine.08eff6cf7"),'0a0a0a':rfT("engine.08eff6cf7"),'0055b7':rfT("engine.398bc3d0f"),'002dc0':rfT("engine.398bc3d0f"),'c91a09':rfT("engine.8717c2ffa"),'c00000':rfT("engine.8717c2ffa"),'f8f8f8':rfT("engine.2818a16c6"),'dcdcd7':rfT("engine.2818a16c6"),'a0a5a9':rfT("engine.bf508add8"),'9fa4a8':rfT("engine.366969341"),'6c6e68':rfT("engine.b5f09b443"),'f2cd37':rfT("engine.9377245a5"),'36aebf':rfT("engine.a39ee8788")};
 return vexNames[hex.toLowerCase()]||known[hex.toLowerCase()]||('#'+hex.toUpperCase())
}
function descRow(r){const d=meta(r.id),c=paintLabel(d,r.c);return d.name+' ('+(d.orig||r.id)+')'+(c?', '+c:'')+' × '+r.n}
function stepName(m,i,plan=nodePlan(m)){
 const step=m.steps[i],name=fieldText(step,'name');
 if(step?.nodeId)return nodeLabel(m,i,plan)+(name?' · '+name:'');
 return name||installLabel(plan.mounts[i])||rfT('engine.step',i+1)
}
function autoText(m,i){
 const step=m.steps[i];if(step.manual&&!step.review&&step.note)return fieldText(step,'note');
 const rows=m.items.filter(a=>a.s===i);if(!rows.length)return rfT("engine.bdd28ba09");
 const t=[],prior=m.items.some(b=>b.s<i),seq=new Map(m.items.map((a,i)=>[a.u,i])),edges=new Map();
 for(let l of m.links){for(let u of [l.a,l.b]){if(!edges.has(u))edges.set(u,[]);edges.get(u).push(l)}}
 for(const a of rows){let conn=[];
  for(const l of edges.get(a.u)||[]){
   let target=l.a===a.u?[l.b,l.j]:l.b===a.u?[l.a,l.i]:null;if(!target)continue;
   let b=m.items[seq.get(target[0])];if(!b||b.s>i||b.s===i&&seq.get(b.u)>seq.get(a.u))continue;
   conn.push(b.id+' · '+pointName(meta(b.id).ports[target[1]].t)+' №'+(target[1]+1))
  }
  t.push((!prior&&!t.length?(rfT("engine.22c87090e")+" "):conn.length?(rfT("engine.62bc2d167")+" "):(rfT("engine.8010a96d8")+" "))+meta(a.id).name+' ('+(meta(a.id).orig||a.id)+')'+(conn.length?' → '+conn.join(', '):'')+'.')
 }return t.join('\n')
}
function instruction(m){
 const row=r=>{const d=meta(r.id),col=paintLabel(d,r.c);return d.name+(col?' · '+col:'')+' × '+r.n};
 const plan=nodePlan(m);
 return [fieldText(m,'title'),'RoboForma • '+RFText.count('count.parts',m.items.length),...(m.page.bom?['',rfT("engine.3551a28a7"),...counts(m).map(row)]:[]),...m.steps.flatMap((s,i)=>['',(i+1)+'. '+stepName(m,i,plan),...(s.name&&plan.mounts[i]?[installLabel(plan.mounts[i])]:[]),...counts(m,i).map(row),...extraInstructions(m,i),...(s.freeText?[s.freeText]:[])])].join('\r\n')
}
function fromRBB(bytes){
 let data=new Uint8Array(bytes),text=new TextDecoder().decode(data);
 if(!text.trim().startsWith('{')){
  if(data[0]===239&&data[1]===187&&data[2]===191)data=data.slice(3);
  const a=[43,45,63,40,113,26,121,126,127,119,8,21,24,21,24,15,19,22,30,31,8,5,31,20,25,8,3,10,14].map(n=>n^90);
  text=new TextDecoder().decode(data.map((x,i)=>(x+a[i%a.length])^a[i%a.length]))
 }
 let doc=JSON.parse(text);if(![1,2].includes(doc.version)||!doc.mainGroup)throw Error(rfT("engine.8166fbcef"));
 let m=fresh(RF.kits[doc.set]?doc.set:'','RoboBuilder','z'),missing=new Set();m.steps=[];
 function group(g,t=V(),rotation=Q(),top=true,s=0,depth=0,assembly=''){
  if(depth>24||!Array.isArray(g.steps))throw Error(rfT("engine.8263be8b3"));
  for(let step of g.steps){
   if(top)s=m.steps.push(makeStep(String(step.des||'').slice(0,110)))-1;
   for(let r of step.bricks||[]){
    if(!v3(r.pos)||!v3(r.eul)||m.items.length>=2000)throw Error(rfT("engine.04d0d30ca"));
    const [x,y,z]=r.eul.map(n=>n*RAD),p=V([-r.pos[0],r.pos[1],r.pos[2]]).multiplyScalar(1000).applyQuaternion(rotation).add(t);
    const q=rotation.clone().multiply(new T.Quaternion().setFromEuler(new T.Euler(x,-y,-z,'YXZ')));
    if(r.type==='Group'){group(r,p,q,false,s,depth+1,assembly||uid());continue}
    const id=String(r.name).toUpperCase();if(!meta(id)){missing.add(id);continue}
    const node=instance(id,r.color||'',p.toArray(),q.toArray(),s);node.g=assembly;m.items.push(node);
    if(ctrlById[id])m.robot.controller=ctrlById[id];
   }
  }
 }group(doc.mainGroup);if(!m.items.length)throw Error(rfT("engine.9b74a6ed5"));if(m.robot.controller==='E7'){
 let wheels=m.items.filter(a=>a.id==='BP-8919').sort((a,b)=>b.p[0]-a.p[0]),drives=m.items.filter(a=>a.id==='BE-3582').sort((a,b)=>b.p[0]-a.p[0]);
 if(wheels.length===2&&drives.length===2&&Math.abs(wheels[0].p[0]-wheels[1].p[0]-134)<.1){
  Object.assign(m.robot,{track:134,diameter:70,front:'+Z',rpm:180,mass:600});
  wheels.forEach((a,i)=>a.role=['left','right'][i]);drives.forEach((a,i)=>a.port=['1','3'][i])
 }
 for(let a of m.items)if(a.role==='camera')a.port=a.id==='BE-1756'?'7':'8'
}
rebuildLinks(m);return {m:validate(m),missing:[...missing]}
}
function gearExample(){
 const m=fresh('45544-1',rfT("engine.25d050ed9"));
 m.page.bom=false;m.page.land=true;m.page.flow='4';
 m.steps=[rfT("engine.5ae42c51b"),rfT("engine.8a3f98b82"),rfT("engine.d004d6218"),rfT("engine.e4e7bfc53")].map(makeStep);
 const rot=(a,n)=>Q().setFromAxisAngle(V(a),n*RAD).toArray();
 const upright=rot([0,1,0],90),bearing=rot([0,0,1],-90);
 const motor=instance('95658','15');motor.port='B';
 m.items=[motor,instance('3706','0',[4,0,0]),instance('32524','71',[16,0,-8],bearing,1),
  instance('4519','71',[16,0,-24],undefined,2),instance('3713','71',[8,0,-24],upright,2),
  instance('3649','71',[24,0,0],upright,3),instance('10928','72',[24,0,-24],upright,3)];
 m.steps[0].sty={camera:'custom',az:58,el:17,zoom:90,partScale:90};
 rebuildLinks(m);return m
}

function devicesExample(kind){
 const twin=kind==='twin',m=fresh('',twin?rfT("engine.0dcae4e44"):rfT("engine.290de0159"),twin?'z':'v');
 m.page.flow='2c';m.page.bom=false;
 if(twin){
  const c=instance(twinHub),x=instance('BP-7629'),y=instance('BP-7629');
  m.items=[c];m.steps=[rfT("engine.f56b4a44f"),rfT("engine.8ccb0ee26"),rfT("engine.62d6bb134"),rfT("engine.0bb135d6f")].map(makeStep);
  for(const [a,i,s]of [[instance('BP-7012'),0,0],[x,42,1],[y,47,2],[instance('BP-7012'),40,3],[instance('BP-7012'),45,3]]){
   m.items.push(a);a.s=s;mate(m,[a],a,0,c,i)
  }
  applyDrive(drivePlan(m,x),31);applyDrive(drivePlan(m,y),-21);
  m.steps[3].note=rfT("engine.4588e8b7a")
 }else{
  const c=instance('VX-228-6480'),pack=instance('VX-228-7045'),motor=instance('VX-228-2560','',[135,11,0]);
  m.robot.controller='IQ2';
  m.steps=[rfT("engine.d355808f7"),rfT("engine.a71543e7d"),rfT("engine.bbd55f630"),rfT("engine.77ff805c7")].map(makeStep);
  m.items=[c,pack,motor];pack.s=1;motor.s=2;motor.spin=19.5;motor.port='12';mate(m,[pack],pack,0,c,16);
  m.wires.push({u:uid(),from:wireSockets(c)[11],to:wireSockets(motor)[0],s:3,via:[{p:[43,11,66]},{p:[76,7,60]},{p:[82,-20,13]}],length:0,color:'#343942'})
 }
 return m
}
// A translation key belongs only to a factory-provided field. A user rename
// detaches the key, even if the new value coincides with a phrase in the UI.
function fieldText(o,k){
 const text=o?.[k]||'',id=o?.[k+'Key'];
 return id&&Object.hasOwn(RFStrings,id)&&RFStrings[id].includes(text)?rfT(id):text
}
function restoreTextKeys(m,out){
 function copy(src,dst,k){
  const id=src?.[k+'Key'];
  if(typeof id==='string'&&/^(engine\.|ui\.newTitle$)/.test(id)&&RFStrings[id]?.includes(dst[k]))dst[k+'Key']=id
 }
 copy(m,out,'title');
 out.steps.forEach((s,i)=>{for(const k of ['name','note','nodeName'])copy(m.steps[i],s,k)})
}
function sample(which='ev3'){
 const m=makeExample(which);
 const keys=Object.keys(RFStrings).filter(k=>k.startsWith('engine.'));
 function mark(obj,k){
  const text=obj[k];if(!text)return;
  const id=keys.find(id=>rfT(id)===text);if(id)obj[k+'Key']=id
 }
 mark(m,'title');
 for(const s of m.steps){mark(s,'name');mark(s,'note')}
 return m
}

function makeExample(which='ev3'){
 if(which==='iq2'||which==='twin')return devicesExample(which);
 if(which==='belt')return beltExample();
 if(which==='gears')return gearExample();
 if(which==='wires')return wiredExample();
 let m;
 if(which==='ev3'){
  m=fresh('45544-1',rfT("engine.ff686dd94"));
  m.steps=[[rfT("engine.6fbf24429"),rfT("engine.1f63c3442")],[rfT("engine.1b936c071"),rfT("engine.8b66978c6")],[rfT("engine.c17741a94"),rfT("engine.283d36f56")]].map(([n,t])=>({...makeStep(n),note:t,manual:true}));
  m.items=RF.examples.ev3.map(t=>instance(t.id,{'95658':'15','6558':'1','64179':'71'}[t.id],t.position_mm,t.rotation_xyzw,t.step-1));
  [{"p":[97.12514,93.86601,-105.08067],"t":[-24,15.99986,41.99985]},{"p":[125.35887,-107.10064,206.13385],"t":[-8,15.99986,41.99985]},{"p":[-157.37357,-141.37372,188.13246],"t":[0,15.99986,41.99985]}].forEach((view,i)=>{m.steps[i].view=view});
  m.items[0].port='B';m.items[4].port='C';m.robot.front='-Z'
 }else if(which==='vex'){
  m=fresh('',rfT("engine.1263c49e0"),'v');m.robot.controller='IQ2';
  m.items=[instance('VX-228-2500-006','',[0,0,-3.175]),instance('VX-228-2500-060','',[0,0,0],undefined,1),instance('VX-228-2500-006','',[0,0,3.175],[0,0,Math.SQRT1_2,Math.SQRT1_2],2)];
  m.steps=[rfT("engine.c92aa64ad"),rfT("engine.daf86817d"),rfT("engine.496cad353")].map(makeStep)
 }else{
  m=fromRBB(new TextEncoder().encode(JSON.stringify(RF.examples.rbb[which]))).m;delete m.titleKey;m.title='ZMROBO · '+which;m.kit='set2508';m.brand='z';m.robot.front='+Z';m.robot.track=134;m.robot.diameter=70;m.robot.rpm=180;m.robot.mass=600;
  let wheels=m.items.filter(a=>a.id==='BP-8919').sort((a,b)=>b.p[0]-a.p[0]);
  wheels.forEach((a,i)=>a.role=['left','right'][i]||'part');m.items.filter(a=>a.role==='motor').forEach((a,i)=>a.port=String(1+2*i));
 }
 rebuildLinks(m);return m
}
const packs=new Map(),templates=new Map(),assets=new Map();
async function loadScript(src){return new Promise((ok,fail)=>{let script=document.createElement('script');script.onload=()=>ok();script.onerror=()=>fail(Error((rfT("engine.a013fb8a6")+" ")+src+rfT("engine.35a00dc5b")));script.src=src;document.head.append(script)})}
function un64(t){let b=atob(t),out=new Uint8Array(b.length);for(let i=0;i<b.length;i++)out[i]=b.charCodeAt(i);return out}
function b64(arr){let s='';for(let i=0;i<arr.length;i+=24576)s+=btoa(String.fromCharCode(...arr.subarray(i,i+24576)));return s}
async function inflate(data,format='gzip',max=90000000){
 let stream=new Blob([data]).stream().pipeThrough(new DecompressionStream(format)).getReader(),chunks=[],size=0;
 for(;;){let {done,value}=await stream.read();if(done)break;size+=value.length;if(size>max){stream.cancel();throw Error(rfT("engine.92802d288"))}chunks.push(value)}
 return new Uint8Array(await new Blob(chunks).arrayBuffer())
}
function modelData(id){
 if(!templates.has(id)){
  let task=(async()=>{
   let d=meta(id);if(!d)throw Error((rfT("engine.e66ae76c6")+" ")+id);
   if(d.stock){
    if(!RF.stockMesh[id])await loadScript('lib/stock/'+id+'.js');
    const [runs,str]=RF.stockMesh[id],bytes=await inflate(un64(str)),g=new T.Group();
    let offset=0;
    for(const [nv,ni,col] of runs){
     const geom=new T.BufferGeometry();
     geom.setAttribute('position',new T.BufferAttribute(new Float32Array(bytes.buffer,offset,3*nv),3));offset+=12*nv;
     geom.setIndex(new T.BufferAttribute(new Uint32Array(bytes.buffer,offset,ni),1));offset+=ni*4;
     geom.computeVertexNormals();
     g.add(new T.Mesh(geom,new T.MeshStandardMaterial({color:new T.Color(...col),side:T.DoubleSide,roughness:.65})))
    }
    assets.set(id,g);return g
   }
   if(d.io)return ioGeometry(id);
   if(!RF.raw[id]){let key=d.chunk;if(!packs.has(key))packs.set(key,loadScript('lib/geo/'+String(key).padStart(3,'0')+'.js'));await packs.get(key)}
   let bytes=await inflate(un64(RF.raw[id])),arr=bytes.buffer,g=new T.Group();
   if(d.b==='v'){
    let [nv,nt]=new Uint32Array(arr,0,2),geo=new T.BufferGeometry();
    geo.setAttribute('position',new T.BufferAttribute(new Float32Array(arr,8,nv*3),3));
    geo.setIndex(new T.BufferAttribute(new Uint32Array(arr,8+nv*12,nt*3),1));geo.computeVertexNormals();
    vexMesh(g,geo,d)
   }else{
    let l=new DataView(arr).getUint32(12,true),doc=JSON.parse(new TextDecoder().decode(bytes.subarray(20,20+l)));
    const block=i=>{let v=doc.bufferViews[i];return bytes.subarray(28+l+v.byteOffset,28+l+v.byteOffset+v.byteLength)};
    const access=i=>{let a=doc.accessors[i],b=block(a.bufferView);return new T.BufferAttribute(a.componentType===5126?new Float32Array(arr,b.byteOffset,b.byteLength/4):new Uint16Array(arr,b.byteOffset,b.byteLength/2),{SCALAR:1,VEC2:2,VEC3:3}[a.type])};
    let faces=doc.meshes[0].primitives;
    for(let pr of faces){
     let geom=new T.BufferGeometry(),attrs=pr.attributes;
     geom.setAttribute('position',access(attrs.POSITION));geom.setAttribute('normal',access(attrs.NORMAL));
     if('TEXCOORD_0' in attrs)geom.setAttribute('uv',access(attrs.TEXCOORD_0));
     geom.setIndex(access(pr.indices));geom.scale(1000,1000,1000);
     let info=doc.materials[pr.material],pb=info.pbrMetallicRoughness,f=pb.baseColorFactor;
     const mat=new T.MeshStandardMaterial({color:new T.Color(...f.slice(0,3)),side:T.DoubleSide,roughness:.64,metalness:pb.metallicFactor||0,opacity:f[3],transparent:f[3]<.99});
     mat.userData.tint=d.b==='l'?info.name==='LDraw 16':faces.length===1&&!pb.baseColorTexture;
     if(pb.baseColorTexture){
      let img=doc.images[doc.textures[pb.baseColorTexture.index].source],png=block(img.bufferView);mat.userData.img=b64(png);
      if(typeof createImageBitmap==='function'){
       const bitmap=await createImageBitmap(new Blob([png],{type:'image/png'}),{premultiplyAlpha:'none'});
       let tex=new T.Texture(bitmap);tex.flipY=false;tex.colorSpace=T.SRGBColorSpace;tex.needsUpdate=true;mat.map=tex
      }
     }
     g.add(new T.Mesh(geom,mat))
    }
   }
   if(id==='95646')splitCover(g,lidFaces);
   markRims(g,id);
   assets.set(id,g);return g
  })();templates.set(id,task);task.catch(()=>templates.delete(id))
 }
 return templates.get(id)
}
async function prepare(items){let unique=[...new Set(items.map(a=>a.id))];for(let i=0;i<unique.length;i+=10)await Promise.all(unique.slice(i,i+10).map(modelData))}
function partObject(a,highlight=false,selected=false,items=[]){
 const path=fittedBelt(a,items);
 const model=path?beltObject(a,path):assets.get(a.id).clone(),d=meta(a.id),hex=paint(d,a.c);
 replaceModules(model,a,items,true);moveRotor(model,a);
 model.name=a.id;model.userData.uid=a.u;model.position.copy(V(a.p));model.quaternion.copy(Q(a.q));
 for(let mesh of model.children){
  if(selected||highlight||hex&&mesh.material.userData.tint){
   const mat=mesh.material=mesh.material.clone();mat.userData.local=true;
   if(hex&&mat.userData.tint)mat.color.set('#'+hex);
   if(selected||highlight){mat.emissive.set(selected?0x2a9426:0xd98620);mat.emissiveIntensity=selected?.32:.21}
  }
 }
 return model
}
function freeParts(group){group.traverse(o=>{if(o.material?.userData?.local)o.material.dispose();if(o.userData.route)o.geometry.dispose()});group.clear()}

// Physical mates. Every new port is appended after the old numeric addresses.
const portNames={get LockInner(){return rfT("engine.9b3dac432")},get LockOuter(){return rfT("engine.af6015b2b")},get IQBay(){return rfT("engine.3b34045df")},get IQPack(){return rfT("engine.b1f4c0765")},get IQPort(){return rfT("engine.c9af05467")},get IQRadio(){return rfT("engine.d13104d3c")},get StudBall6(){return rfT("engine.06c69af91")},get Cup6(){return rfT("engine.53bd5d49f")},get StudBall9(){return rfT("engine.81bb2917b")},get Cup9(){return rfT("engine.77ee35736")},get Square(){return rfT("engine.3a2008475")},get SquareHole(){return rfT("engine.d71facc11")},get Stud(){return rfT("engine.e10749ec7")},get Under(){return rfT("engine.f4209f7d1")},get EV3Bay(){return rfT("engine.9c6d55b13")},get EV3Pack(){return rfT("engine.f2705b4ea")},get SpikeBay(){return rfT("engine.bc6208412")},get SpikePack(){return rfT("engine.0388e9c35")},get Turn246(){return rfT("engine.56764a148")},get Turn247(){return rfT("engine.e4c3de334")},get Hips(){return rfT("engine.8ad2c9637")},get Waist(){return rfT("engine.e5e66cf5e")},get Neck(){return rfT("engine.52b2efdce")},get Head(){return rfT("engine.f67741b52")},get HairPin(){return rfT("engine.2bd07cd7e")},get Hair(){return rfT("engine.634078811")},get ArmL(){return rfT("engine.b78a2a327")},get ArmR(){return rfT("engine.afa89dcda")},get ShoulderL(){return rfT("engine.714b9fd2e")},get ShoulderR(){return rfT("engine.d8fe77b37")},get Cuff(){return rfT("engine.9e14ab36b")},get Wrist(){return rfT("engine.1839a3c89")},get TreadA(){return rfT("engine.4bc05f774")},get TreadB(){return rfT("engine.4bc05f774")},get ChainA(){return rfT("engine.4bc05f774")},get ChainB(){return rfT("engine.4bc05f774")},get VRing193(){return rfT("engine.9360713a5")},get VTurn191(){return rfT("engine.bac14fb9f")},get VRing195(){return rfT("engine.9360713a5")},get VTurn194(){return rfT("engine.bac14fb9f")},get ShaftWasher(){return rfT("engine.39e88ebe8")},get SheetHole(){return rfT("engine.4992c8f89")},get SheetPin(){return rfT("engine.5fd05ea92")},get TurnBS(){return rfT("engine.8683542ba")},get TurnTS(){return rfT("engine.6be8bfe03")},get TurnBL(){return rfT("engine.06a5425e8")},get TurnTL(){return rfT("engine.ebf0caf24")}};
const sockets=t=>t==='Cup6'||t==='Cup9';
const isBallJoint=t=>sockets(t)||t==='StudBall6'||t==='StudBall9';
const looseBall=t=>/^Ball[0-9]+$/.test(t);
const oriented=t=>/^(Lock|IQ|Stud$|Under|EV3|Spike|Hips|Waist|Neck|Head|Hair|Arm|Shoulder|Cuff|Wrist|Tread|Chain|Turn24|VTurn|VRing|Sheet)/.test(t);
function acceptableDirection(x,y){
 if(looseBall(x.t)||looseBall(y.t))return true;
 const dot=x.n.dot(y.n);
 if(isBallJoint(x.t))return Math.abs(dot)>=Math.cos(38*RAD)-.00002;
 if(oriented(x.t))return dot>.998;
 return Math.abs(dot)>.998
}
const jointSets=['LockInner/LockOuter','IQBay/IQPack','IQPort/IQRadio','StudBall6/Cup6','StudBall9/Cup9','Stud/Under','Hips/Waist','Neck/Head','HairPin/Hair','Cuff/Wrist','ArmL/ShoulderL','ArmR/ShoulderR','EV3Bay/EV3Pack','SpikeBay/SpikePack','Square/SquareHole','Square/ShaftWasher','SheetPin/SheetHole','TreadA/TreadB','ChainA/ChainB','Turn246/Turn247','VTurn191/VRing193','VTurn194/VRing195','TurnTS/TurnBS','TurnTL/TurnBL'];
for(const u of [10,18,19,22,25])jointSets.push('Ball'+u+'/Race'+u);
for(const u of [10,24,28,30,36,44,50,56,64,65,68,70,100,150,1950,1953])jointSets.push('Wheel'+u+'/Tire'+u);
for(const t of jointSets)allowed.add(t);
function loadJoints(extra,replace){
 for(let d of RF.list){
  const read=([t,p,n,len,phase=0])=>({t,p,n,len,phase});
  for(let [i,x] of Object.entries(replace[d.id]||{}))d.ports[+i]=read(x);
  for(let x of extra[d.id]||[])d.ports.push(read(x))
 }
}
function findRodJoints(m,a){
 const found=[];
 for(const link of m.links){
  let i,b,j;
  if(link.a===a.u){i=link.i;b=link.b;j=link.j}else if(link.b===a.u){i=link.j;b=link.a;j=link.i}else continue;
  if(!sockets(meta(a.id).ports[i]?.t))continue;
  const fixed=m.items.find(x=>x.u===b);if(fixed)found.push({i,b:fixed,j,pivot:port(fixed,j).p});
 }
 return found
}
// A ball joint pivots about its centre. Solve the second end as the intersection
// of a rigid length constraint and the two finite swing cones.
function twistToFit(rod,first,second,dir,rotation){
 const normal=port(rod,first.i).n.applyQuaternion(rotation);
 const axes=[port(first.b,first.j).n];
 if(second)axes.push(port(second.b,second.j).n);
 const valid=v=>axes.every(axis=>Math.abs(axis.dot(v))>=Math.cos(38*RAD)-.00001);
 if(valid(normal))return rotation;
 for(let a=1;a<=90;a++)for(let s of [1,-1]){
   const twist=Q().setFromAxisAngle(dir,a*s*RAD);
   if(valid(normal.clone().applyQuaternion(twist)))return twist.multiply(rotation)
 }
 return null
}
function solveRod(rod,first,free,target){
 const delta=port(rod,free).p.sub(first.pivot),to=port(target.b,target.j).p.sub(first.pivot);
 if(Math.abs(to.length()-delta.length())>.06||delta.length()<.001)return null;
 const q=Q().setFromUnitVectors(delta.normalize(),to.normalize());
 return twistToFit(rod,first,target,to,q)
}
function attachToFixedRod(m,a,i,b,j){
 if(!sockets(meta(a.id).ports[i]?.t))return false;
 const first=findRodJoints(m,a).find(hit=>hit.i!==i);
 if(!first)return false;
 const rotation=solveRod(a,first,i,{b,j});
 if(!rotation)throw Error(rfT("engine.282bdb54a"));
 rigid([a],first.pivot,rotation);rebuildLinks(m,new Set([a.u]));return true
}
// Distinguish an EV3 with its original battery lid from an EV3 fitted with a rechargeable pack.
function bareEV3(a,items){
 return a.id==='95646'&&items.some(b=>b.id==='95656'&&pos(a,[0,-36,0]).distanceTo(V(b.p))<.32&&Q(a.q).angleTo(Q(b.q))<.04)
}
function splitCover(g,mask){
 for(const [index,list] of Object.entries(mask)){
  const src=g.children[+index],old=src.geometry,ix=old.index.array,flag=new Set(list),body=[],lid=[];
  for(let i=0;i<ix.length;i+=3)(flag.has(i/3)?lid:body).push(ix[i],ix[i+1],ix[i+2]);
  const top=old.clone();top.setIndex(lid);old.setIndex(body);let o=new T.Mesh(top,src.material);o.userData.lid=true;g.add(o)
 }
}
// The IQ CAD assembly includes a battery and a radio. Replace only the matching embedded solid.
const iqSlots=[{id:'VX-228-2604',p:[-.75,-1.15,0],angle:-90,body:57978,name:'pack'},{id:'VX-228-2621',p:[45.5,4.7,-2.6],angle:90,body:63128,name:'radio'}];
function insertsOf(a,items){
 if(a.id==='95646')return bareEV3(a,items)?['lid']:[];
 if(a.id!=='VX-228-2540')return [];
 return iqSlots.filter(r=>items.some(b=>(b.id===r.id||b.id===(r.name==='pack'?'VX-228-7045':'VX-228-3530'))&&pos(a,r.p).distanceTo(V(b.p))<.32&&Q(a.q).multiply(Q().setFromAxisAngle(V([0,1,0]),r.angle*RAD)).angleTo(Q(b.q))<.04)).map(r=>r.name)
}
function openings(a,items){return insertsOf(a,items).join('-')}
function replaceModules(o,block,items,remove=false){
 if(!o||!['95646','VX-228-2540'].includes(block.id))return;
 const hidden=insertsOf(block,items);if(block.id==='VX-228-2540')hidden.push('radio');
 for(let m of [...o.children]){
  const name=m.userData.lid?'lid':m.userData.builtIn;if(!name)continue;
  if(remove&&hidden.includes(name))o.remove(m);else m.visible=!hidden.includes(name)
 }
}

const lidFaces={"8": [2724, 2725, 2740, 2741, 2742, 2743, 2774, 2775, 3679, 3680, 3681, 3682, 3683, 3684, 3685, 3686, 3687, 3688, 3689, 3690, 3691, 3692, 3693, 3694, 3695, 3696, 3697, 3698, 3699, 3700, 3701, 3702, 3703, 3704, 3705, 3706, 3707, 3708, 3709, 3710, 3711, 3712, 3713, 3714, 3715, 3716, 3717, 3718, 3719, 3720, 3721, 3722, 3723, 3724, 3725, 3726, 3727, 3728, 3729, 3730, 3731, 3732, 3733, 3734, 3735, 3736, 3737, 3738, 3739, 3740, 3741, 3742, 3743, 3744, 3745, 3746, 3747, 3748, 3749, 3750, 3751, 3752, 3753, 3754, 3755, 3756, 3757, 3758, 3759, 3760, 3761, 3762, 3763, 3764, 3765, 3766, 3767, 3768, 3769, 3770, 3771, 3772, 3773, 3774, 3775, 3776, 3777, 3778, 3779, 3780, 3781, 3782, 3783, 3784, 3785, 3786, 3787, 3788, 3789, 3790, 3791, 3792, 3793, 3794, 3795, 3796, 3797, 3798, 3799, 3800, 3801, 3802, 3803, 3804, 3805, 3806, 3807, 3808, 3809, 3810, 3811, 3812, 3813, 3814, 3815, 3816, 3817, 3818, 3819, 3820, 3821, 3822, 3823, 3824, 3825, 3826, 3827, 3828, 3829, 3830, 3831, 3832, 3833, 3834, 3835, 3836, 3837, 3838, 3839, 3840, 3841, 3842, 3843, 3844, 3845, 3846, 3847, 3848, 3849, 3850, 3851, 3852, 3853, 3854, 3855, 3856, 3857, 3858, 3859, 3860, 3861, 3862, 3863, 3864, 3865, 3866, 3867, 3868, 3869, 3870, 3871, 3872, 3873, 3874, 3875, 3876, 3877, 3878, 3879, 3880, 3881, 3882, 3883, 3884, 3885, 3886, 3887, 3888, 3889, 3890, 3891, 3892, 3893, 3894, 3895, 3896, 3897, 3898, 3899, 3900, 3901, 3902, 3903, 3904, 3905, 3906, 3907, 3908, 3909, 3910, 3911, 3912, 3913, 3914, 3915, 3916, 3917, 3918, 3919, 3920, 3921, 3922, 3923, 3924, 3925, 3926, 3927, 3928, 3929, 3930, 3931, 3932, 3933, 3934, 3935, 3936, 3937, 3938, 3939, 3940, 3941, 3942, 3943, 3944, 3945, 3946, 3947, 3948, 3949, 3950, 3951, 3952, 3953, 3954, 3955, 3956, 3957, 3958, 3959, 3960, 3961, 3962, 3963, 3964, 3965, 3966, 3967, 3968, 3969, 3970, 3971, 3972, 3973, 3974, 3975, 3976, 3977, 3978, 3979, 3980, 3981, 3982, 3983, 3984, 3985, 3986, 3987, 3988, 3989, 3990, 3991, 3992, 3993, 3994, 3995, 3996, 3997, 3998, 3999, 4000, 4001, 4002, 4003, 4004, 4005, 4006, 4007, 4008, 4009, 4010, 4011, 4012, 4013, 4014, 4015, 4016, 4017, 4018, 4019, 4020, 4021, 4022, 4023, 4024, 4025, 4026, 4027, 4028, 4029, 4030, 4031, 4032, 4033, 4034, 4035, 4036, 4037, 4038, 4039, 4040, 4041, 4042, 4043, 4044, 4045, 4046, 4047, 4048, 4049, 4050, 4051, 4052, 4053, 4054, 4055, 4056, 4057, 4058, 4059, 4060, 4061, 4062, 4063, 4064, 4065, 4066, 4067, 4068, 4069, 4070, 4071, 4072, 4073, 4074, 4075, 4076, 4077, 4078, 4079, 4080, 4081, 4082, 4083, 4084, 4085, 4086, 4087, 4088, 4089, 4090, 4091, 4092, 4093, 4094, 4095, 4096, 4097, 4098, 4099, 4100, 4101, 4102, 4103, 4104, 4105, 4106, 4107, 4108, 4109, 4110, 4111, 4112, 4113, 4114, 4115, 4116, 4117, 4118, 4119, 4120, 4121, 4122, 4123, 4124, 4125, 4126, 4127, 4128, 4129, 4130, 4131, 4132, 4133, 4134, 4135, 4136, 4137, 4138, 4139, 4140, 4141, 4142, 4143, 4144, 4145, 4146, 4147, 4148, 4149, 4150, 4151, 4152, 4153, 4154, 4155, 4156, 4157, 4158, 4159, 4160, 4161, 4162, 4163, 4164, 4165, 4166, 4167, 4168, 4169, 4170, 4171, 4172, 4173, 4174, 4175, 4176, 4177, 4178, 4179, 4180, 4181, 4182, 4183, 4184, 4185, 4186, 4187, 4188, 4189, 4190, 4191, 4192, 4193, 4194, 4195, 4196, 4197, 4198, 4199, 4200, 4201, 4202, 4203, 4204, 4205, 4206, 4207, 4208, 4209, 4210, 4211, 4212, 4213, 4214, 4215, 4216, 4217, 4218, 4219, 4220, 4221, 4222, 4223, 4224, 4225, 4226, 4227, 4228, 4229, 4230, 4231, 4232, 4233, 4234, 4235, 4236, 4237, 4238, 4239, 4240, 4241, 4242, 4243, 4244, 4245, 4246, 4247, 4248, 4249, 4250, 4251, 4252, 4253, 4254, 4255, 4256, 4257, 4258, 4259, 4260, 4261, 4262, 4263, 4264, 4265, 4266, 4267, 4268, 4269, 4270, 4271, 4272, 4273, 4274, 4275, 4276, 4277, 4278, 4279, 4280, 4281, 4282, 4283, 4284, 4285, 4286, 4287, 4288, 4289, 4290, 4291, 4292, 4293, 4294, 4295, 4296, 4297, 4298, 4299, 4300, 4301, 4302, 4303, 4304, 4305, 4306, 4307, 4308, 4309, 4310, 4311, 4312, 4313, 4314, 4315, 4316, 4317, 4318, 4319, 4320, 4321, 4322, 4323, 4324, 4325, 4326, 4327, 4328, 4329, 4330, 4331, 4332, 4333, 4334, 4335, 4336, 4337, 4338, 4339, 4340, 4341, 4342, 4343, 4344, 4345, 4346, 4347, 4348, 4349, 4350, 4351, 4352, 4353, 4354, 4355, 4356, 4357, 4358, 4359, 4360, 4361, 4362, 4363, 4364, 4365, 4366, 4367, 4368, 4369, 4370, 4371, 4372, 4373, 4374, 4375, 4376, 4377, 4378, 4379, 4380, 4381, 4382, 4383, 4384, 4385, 4386, 4387, 4388, 4389, 4390, 4391, 4392, 4393, 4394, 4395, 4396, 4397, 4398, 4399, 4400, 4401, 4402, 4403, 4404, 4405, 4406, 4407, 4408, 4409, 4410, 4411, 4412, 4413, 4414, 4415, 4416, 4417, 4418, 4419, 4420, 4421, 4422, 4423, 4424, 4425, 4426, 4427, 4428, 4429, 4430, 4431, 4432, 4433, 4434, 4435, 4436, 4437, 4438, 4439, 4440, 4441, 4442, 4443, 4444, 4445, 4446, 4447, 4448, 4449, 4450, 4451, 4452, 4453, 4454, 4455, 4456, 4457, 4458, 4459, 4460, 4461, 4462, 4463, 4464, 4465, 4466, 4467, 4468, 4469, 4470, 4471, 4472, 4473, 4474, 4475, 4476, 4477, 4478, 4479, 4480, 4481, 4482, 4483, 4484, 4485, 4486, 4487, 4488, 4489, 4490, 4491, 4492, 4493, 4494, 4495, 4496, 4497, 4498, 4499, 4500, 4501, 4502, 4503, 4504, 4505, 4506, 4507, 4508, 4509, 4510, 4511, 4512, 4513, 4514, 4515, 4516, 4517, 4518, 4519, 4520, 4521, 4522, 4523, 4524, 4525, 4526, 4527, 4528, 4529, 4530, 4531, 4532, 4533, 4534, 4535, 4536, 4537, 4538, 4539, 4540, 4541, 4542, 4543, 4544, 4545, 4546, 4547, 4548, 4549, 4550, 4551, 4552, 4553, 4554, 4555, 4556, 4557, 4558, 4559, 4560, 4561, 4562, 4563, 4564, 4565, 4566, 4567, 4568, 4569, 4570, 4571, 4572, 4573, 4574, 4575, 4576, 4577, 4578, 4579, 4580, 4581, 4582, 4583, 4584, 4585, 4586, 4587, 4588, 4589, 4590, 4591, 4592, 4593, 4594, 4595, 4596, 4597, 4598, 4599, 4600, 4601, 4602, 4603, 4604, 4605, 4606, 4607, 4608, 4609, 4610, 4611, 4612, 4613, 4614, 4615, 4616, 4617, 4618, 4619, 4620, 4621, 4622, 4623, 4624, 4625, 4626, 4627, 4628, 4629, 4630, 4631, 4632, 4633, 4634, 4635, 4636, 4637, 4638, 4639, 4640, 4641, 4642, 4643, 4644, 4645, 4646, 4647, 4648, 4649, 4650, 4651, 4652, 4653, 4654, 4655, 4656, 4657, 4658, 4659, 4660, 4661, 4662, 4663, 4664, 4665, 4666, 4667, 4668, 4669, 4670, 4671, 4672, 4673, 4674, 4675, 4676, 4677, 4678, 4679, 4680, 4681, 4682, 4683, 4684, 4685, 4686, 4687, 4688, 4689, 4690, 4691, 4692, 4693, 4694, 4695, 4696, 4697, 4698, 4699, 4700, 4701, 4702, 4703, 4704, 4705, 4706, 4707, 4708, 4709, 4710, 4711, 4712, 4713, 4714, 4715, 4716, 4717, 4718, 4719, 4720, 4721, 4722, 4723, 4724, 4725, 4726, 4727, 4728, 4729, 4730, 4731, 4732, 4733, 4734, 4735, 4736, 4737, 4738, 4739, 4740, 4741, 4742, 4743, 4744, 4745, 4746, 4747, 4748, 4749, 4750, 4751, 4752, 4753, 4754, 4755, 4756, 4757, 4758, 4759, 4760, 4761, 4762, 4763, 4764, 4765, 4766, 4767, 4768, 4769, 4770, 4771, 4772, 4773, 4774, 4775, 4776, 4777, 4778, 4779, 4780, 4781, 4782, 4783, 4784, 4785, 4786, 4787, 4788, 4789, 4790, 4791, 4792, 4793, 4794, 4795, 4796, 4797, 4798, 4799, 4800, 4801, 4802, 4803, 4804, 4805, 4806, 4807, 4808, 4809, 4810, 4811, 4812, 4813, 4814, 4815, 4816, 4817, 4818, 4819, 4820, 4821, 4822, 4823, 4824, 4825, 4826, 4827, 4828, 4829, 4830, 4831, 4832, 4833, 4834, 4835, 4836, 4837, 4838, 4839, 4840, 4841, 4842, 4843, 4844, 4845, 4846, 4847, 4848, 4849, 4850, 4851, 4852, 4853, 4854, 4855, 4856, 4857, 4858, 4859, 4860, 4861, 4862, 4863, 4864, 4865, 4866, 4867, 4868, 4869, 4870, 4871, 4872, 4873, 4874, 4875, 4876, 4877, 4878, 4879, 4880, 4881, 4882, 4883, 4884, 4885, 4886, 4887, 4888, 4889, 4890, 4891, 4892, 4893, 4894, 4895, 4896, 4897, 4898, 4899, 4900, 4901, 4902, 4903, 4904, 4905, 4906, 4907, 4908, 4909, 4910, 4911, 4912, 4913, 4914, 4915, 4916, 4917, 4918, 4919, 4920, 4921, 4922, 4923, 4924, 4925, 4926, 4927, 4928, 4929, 4930, 4931, 4932, 4933, 4934, 4935, 4936, 4937, 4938, 4939, 4940, 4941, 4942, 4943, 4944, 4945, 4946, 4947, 4948, 4949, 4950, 4951, 4952, 4953, 4954, 4955, 4956, 4957, 4958, 4959, 4960, 4961, 4962, 4963, 4964, 4965, 4966, 4967, 4968, 4969, 4970, 4971, 4972, 4973, 4974, 4975, 4976, 4977, 4978, 4979, 4980, 4981, 4982, 4983, 4984, 4985, 4986, 4987, 4988, 4989, 4990, 4991, 4992, 4993, 4994, 4995, 4996, 4997, 4998, 4999, 5000, 5001, 5002, 5003, 5004, 5005, 5006, 5007, 5008, 5009, 5010, 5011, 5012, 5013, 5014, 5015, 5016, 5017, 5018, 5019, 5020, 5021, 5022, 5023, 5024, 5025, 5026, 5027, 5028, 5029, 5030, 5031, 5032, 5033, 5034, 5035, 5036, 5037, 5038, 5039, 5040, 5041, 5042, 5043, 5044, 5045, 5046, 5047, 5048, 5049, 5050, 5051, 5052, 5053, 5054, 5055, 5056, 5057, 5058, 5059, 5060, 5061, 5062, 5063, 5064, 5065, 5066, 5067, 5068, 5069, 5070, 5071, 5072, 5073, 5074, 5075, 5076, 5077, 5078, 5079, 5080, 5081, 5082, 5083, 5084, 5085, 5086, 5087, 5088, 5089, 5090, 5091, 5092, 5093, 5094, 5095, 5096, 5097, 5098, 5099, 5100, 5101, 5102, 5103, 5104, 5105, 5106, 5107, 5108, 5109, 5110, 5111, 5112, 5113, 5114, 5115, 5116, 5117, 5118, 5119, 5120, 5121, 5122, 5123, 5124, 5125, 5126, 5127, 5128, 5129, 5130, 5131, 5132, 5133, 5134, 5135, 5136, 5137, 5138, 5139, 5140, 5141, 5142, 5143, 5144, 5145, 5146, 5147, 5148, 5149, 5150, 5151, 5152, 5153, 5154, 5155, 5156, 5157, 5158, 5159, 5160, 5161, 5162, 5163, 5164, 5165, 5166, 5167, 5168, 5169, 5170, 5171, 5172, 5173, 5174, 5175, 5176, 5177, 5178, 5179, 5180, 5181, 5182, 5183, 5184, 5185, 5186, 5187, 5188, 5189, 5190, 5191, 5192, 5193, 5194, 5195, 5196, 5197, 5198, 5199, 5200, 5201, 5202, 5203, 5204, 5205, 5206, 5207, 5208, 5209, 5210, 5211, 5212, 5213, 5214, 5215, 5216, 5217, 5218, 5219, 5220, 5221, 5222, 5223, 5224, 5225, 5226, 5227, 5228, 5229, 5230, 5231, 5232, 5233, 5234, 5235, 5236, 5237, 5238, 5239, 5240, 5241, 5242, 5243, 5244, 5245, 5246, 5247, 5248, 5249, 5250, 5251, 5252, 5253, 5254, 5255, 5256, 5257, 5258, 5259, 5260, 5261, 5262, 5263, 5264, 5265, 5266, 5267, 5268, 5269, 5270, 5271, 5272, 5273, 5274, 5275, 5276, 5277, 5278, 5279, 5280, 5281, 5282, 5283, 5284, 5285, 5286, 5287, 5288, 5289, 5290, 5291, 5292, 5293, 5294, 5295, 5296, 5297, 5298, 5299, 5300, 5301, 5302, 5303, 5304, 5305, 5306, 5307, 5308, 5309, 5310, 5311, 5312, 5313, 5314, 5315, 5316, 5317, 5318, 5319, 5320, 5321, 5322, 5323, 5324, 5325, 5326, 5327, 5328, 5329, 5330, 5331, 5332, 5333, 5334, 5335, 5336, 5337, 5338, 5339, 5340, 5341, 5342, 5343, 5344, 5345, 5346, 5347, 5348, 5349, 5350, 5351, 5352, 5353, 5354, 5355, 5356, 5357, 5358, 5359, 5360, 5361, 5362, 5363, 5364, 5365, 5366, 5367, 5368, 5369, 5370, 5371, 5372, 5373, 5374, 5375, 5376, 5377, 5378, 5379, 5380, 5381, 5382, 5383, 5384, 5385, 5386, 5387, 5388, 5389, 5390, 5391, 5392, 5393, 5394, 5395, 5396, 5397, 5398, 5399, 5400, 5401, 5402, 5403, 5404, 5405, 5406, 5407, 5408, 5409, 5410, 5411, 5412, 5413, 5414, 5415, 5416, 5417, 5418, 5419, 5420, 5421, 5422, 5423, 5424, 5425, 5426, 5427, 5428, 5429, 5430, 5431, 5432, 5433, 5434, 5435, 5436, 5437, 5438, 5439, 5440, 5441, 5442, 5443, 5444, 5445, 5446, 5447, 5448, 5449, 5450, 5451, 5452, 5453, 5454, 5455, 5456, 5457, 5458, 5459, 5460, 5461, 5462, 5463, 5464, 5465, 5466, 5467, 5468, 5469, 5470, 5471, 5472, 5473, 5474, 5475, 5476, 5477, 5478, 5479, 5480, 5481, 5482, 5483, 5484, 5485, 5486, 5487, 5488, 5489, 5490, 5491, 5492, 5493, 5494, 5495, 5496, 5497, 5498, 5499, 5500, 5501, 5502, 5503, 5504, 5505, 5506, 5507, 5508, 5509, 5510, 5511, 5512, 5513, 5514, 5515, 5516, 5517, 5518, 5519, 5520, 5521, 5522, 5523, 5524, 5525, 5526, 5527, 5528, 5529, 5530, 5531, 5532, 5533, 5534, 5535, 5536, 5537, 5538, 5539, 5540, 5541, 5542, 5543, 5544, 5545, 5546, 5547, 5548, 5549, 5550, 5551, 5552, 5553, 5554, 5555, 5556, 5557, 5558, 5559, 5560, 5561, 5562, 5563, 5564, 5565, 5566, 5567, 5568, 5569, 5570, 5571, 5572, 5573, 5574, 5575, 5576, 5577, 5578, 5579, 5580, 5581, 5582, 5583, 5584, 5585, 5586, 5587, 5588, 5589, 5590, 5591, 5592, 5593, 5594, 5595, 5596, 5597, 5598, 5599, 5600, 5601, 5602, 5603, 5604, 5605, 5606, 5607, 5608, 5609, 5610, 5611, 5612, 5613, 5614, 5615, 5616, 5617, 5618, 5619, 5620, 5621, 5622, 5623, 5624, 5625, 5626, 5627, 5628, 5629, 5630, 5631, 5632, 5633, 5634, 5635, 5636, 5637, 5638, 5639, 5640, 5641, 5642, 5643, 5644, 5645, 5646, 5647, 5648, 5649, 5650, 5651, 5652, 5653, 5654, 5655, 5656, 5657, 5658, 5659, 5660, 5661, 5662, 5663, 5664, 5665, 5666, 5667, 5668, 5669, 5670, 5671, 5672, 5673, 5674, 5675, 5676, 5677, 5678, 5679, 5680, 5681, 5682, 5683, 5684, 5685, 5686, 5687, 5688, 5689, 5690, 5691, 5692, 5693, 5694, 5695, 5696, 5697, 5698, 5699, 5700, 5701, 5702, 5703, 5704, 5705, 5706, 5707, 5708, 5709, 5710, 5711, 5712, 5713, 5714, 5715, 5716, 5717, 5718, 5719, 5720, 5721, 5722, 5723, 5724, 5725, 5726, 5727, 5728, 5729, 5730, 5731, 5732, 5733, 5734, 5735, 5736, 5737, 5738, 5739, 5740, 5741, 5742, 5743, 5744, 5745, 5746, 5747, 5748, 5749, 5750, 5751, 5752, 5753, 5754, 5755, 5756, 5757, 5758, 5759, 5760, 5761, 5762, 5763, 5764, 5765, 5766, 5767, 5768, 5769, 5770, 5771, 5772, 5773, 5774, 5775, 5776, 5777, 5778, 5779, 5780, 5781, 5782, 5783, 5784, 5785, 5786, 5787, 5788, 5789, 5790, 5791, 5792, 5793, 5794, 5795, 5796, 5797, 5798, 5799, 5800, 5801, 5802, 5803, 5804, 5805, 5806, 5807, 5808, 5809, 5810, 5811, 5812, 5813, 5814, 5815, 5816, 5817, 5818, 5819, 5820, 5821, 5822, 5823, 5824, 5825, 5826, 5827, 5828, 5829, 5830, 5831, 5832, 5833, 5834, 5835, 5836, 5837, 5838, 5839, 5840, 5841, 5842, 5843, 5844, 5845, 5846, 5847, 5848, 5849, 5850, 5851, 5852, 5853, 5854, 5855, 5856, 5857, 5858, 5859, 5860, 5861, 5862, 5863, 5864, 5865, 5866, 5867, 5868, 5869, 5870, 5871, 5872, 5873, 5874, 5875, 5876, 5877, 5878, 5879, 5880, 5881, 5882, 5883, 5884, 5885, 5886, 5887, 5888, 5889, 5890, 5891, 5892, 5893, 5894, 5895, 5896, 5897, 5898, 5899, 5900, 5901, 5902, 5903, 5904, 5905, 5906, 5907, 5908, 5909, 5910, 5911, 5912, 5913, 5914, 5915, 5916, 5917, 5918, 5919, 5920, 5921, 5922, 5923, 5924, 5925, 5926, 5927, 5928, 5929, 5930, 5931, 5932, 5933, 5934, 5935, 5936, 5937, 5938, 5939, 5940, 5941, 5942, 5943, 5944, 5945, 5946, 5947, 5948, 5949, 5950, 5951, 5952, 5953, 5954, 5955, 5956, 5957, 5958, 5959, 5960, 5961, 5962, 5963, 5964, 5965, 5966, 5967, 5968, 5969, 5970, 5971, 5972, 5973, 5974, 5975, 5976, 5977, 5978, 5979, 5980, 5981, 5982, 5983, 5984, 5985, 5986, 5987, 5988, 5989, 5990, 5991, 5992, 5993, 5994, 5995, 5996, 5997, 5998, 5999, 6000, 6001, 6002, 6003, 6004, 6005, 6006, 6007, 6008, 6009, 6010, 6011, 6012, 6013, 6014, 6015, 6016, 6017, 6018, 6019, 6020, 6021, 6022, 6023, 6024, 6025, 6026, 6027, 6028, 6029, 6030, 6031, 6032, 6033, 6034, 6035, 6036, 6037, 6038, 6039, 6040, 6041, 6042, 6043, 6044, 6045, 6046, 6047, 6048, 6049, 6050, 6051, 6052, 6053, 6054, 6055, 6056, 6057, 6058, 6059, 6060, 6061, 6062, 6063, 6064, 6065, 6066, 6067, 6068, 6069, 6070, 6071, 6072, 6073, 6074, 6075, 6076, 6077, 6078, 6079, 6080, 6081, 6082, 6083, 6084, 6085, 6086, 6087, 6088, 6089, 6090, 6091, 6092, 6093, 6094, 6095, 6096, 6097, 6098, 6099, 6100, 6101, 6102, 6103, 6104, 6105, 6106, 6107, 6108, 6109, 6110, 6111, 6112, 6113, 6114, 6115, 6116, 6117, 6118, 6119, 6120, 6121, 6122, 6123, 6124, 6125, 6126, 6127, 6128, 6129, 6130, 6131, 6132, 6133, 6134, 6135, 6136, 6137, 6138, 6139, 6140, 6141, 6142, 6143, 6144, 6145, 6146, 6147, 6148, 6149, 6150, 6151, 6152, 6153, 6154, 6155, 6156, 6157, 6158, 6159, 6160, 6161, 6162, 6163, 6164, 6165, 6166, 6167, 6168, 6169, 6170, 6171, 6172, 6173, 6174, 6175, 6176, 6177, 6178, 6179, 6180, 6181, 6182, 6183, 6184, 6185, 6186, 6187, 6188, 6189, 6190, 6191, 6192, 6193, 6194, 6195, 6196, 6197, 6198, 6199, 6200, 6201, 6202, 6203, 6204, 6205, 6206, 6207, 6208, 6209, 6210, 6211, 6212, 6213, 6214, 6215, 6216, 6217, 6218, 6219, 6220, 6221, 6222, 6223, 6224, 6225, 6226, 6227, 6228, 6229, 6230, 6231, 6232, 6233, 6234, 6235, 6236, 6237, 6238, 6239, 6240, 6241, 6242, 6243, 6244, 6245, 6246, 6247, 6248, 6249, 6250, 6251, 6252, 6253, 6254, 6255, 6256, 6257, 6258, 6259, 6260, 6261, 6262, 6263, 6264, 6265, 6266, 6267, 6268, 6269, 6270, 6271, 6272, 6273, 6274, 6275, 6276, 6277, 6278, 6279, 6280, 6281, 6282, 6283, 6284, 6285, 6286, 6287, 6288, 6289, 6290, 6291, 6292, 6293, 6294, 6295, 6296, 6297, 6298, 6299, 6300, 6301, 6302, 6303, 6304, 6305, 6306, 6307, 6308, 6309, 6310, 6311, 6312, 6313, 6314, 6315, 6316, 6317, 6318, 6319, 6320, 6321, 6322, 6323, 6324, 6325, 6326, 6327, 6328, 6329, 6330, 6331, 6332, 6333, 6334, 6335, 6336, 6337, 6338, 6339, 6340, 6341, 6342, 6343, 6344, 6345, 6346, 6347, 6348, 6349, 6350, 6351, 6352, 6353, 6354, 6355, 6356, 6357, 6358, 6359, 6360, 6361, 6362, 6363, 6364, 6365, 6366, 6367, 6368, 6369, 6370, 6371, 6372, 6373, 6374, 6375, 6376, 6377, 6378, 6379, 6380, 6381, 6382, 6383, 6384, 6385, 6386, 6387, 6388, 6389, 6390, 6391, 6392, 6393, 6394, 6395, 6396, 6397, 6398, 6399, 6400, 6401, 6402, 6403, 6404, 6405, 6406, 6407, 6408, 6409, 6410, 6411, 6412, 6413, 6414, 6415, 6416, 6417, 6418, 6419, 6420, 6421, 6422, 6423, 6424, 6425, 6426, 6427, 6428, 6429, 6430, 6431, 6432, 6433, 6434, 6435, 6436, 6437, 6438, 6439, 6440, 6441, 6442, 6443, 6444, 6445, 6446, 6447, 6448, 6449, 6450, 6451, 6452, 6453, 6454, 6455, 6456, 6457, 6458, 6459, 6460, 6461, 6462, 6463, 6464, 6465, 6466, 6467, 6468, 6469, 6470, 6471, 6472, 6473, 6474, 6475, 6476, 6477, 6478, 6479, 6480, 6481, 6482, 6483, 6484, 6485, 6486, 6487, 6488, 6489, 6490, 6491, 6492, 6493, 6494, 6495, 6496, 6497, 6498, 6499, 6500, 6501, 6502, 6503, 6504, 6505, 6506, 6507, 6508, 6509, 6510, 6511, 6512, 6513, 6514, 6515, 6516, 6517, 6518, 6519, 6520, 6521, 6522, 6523, 6524, 6525, 6526, 6527, 6528, 6529, 6530, 6531, 6532, 6533, 6534, 6535, 6536, 6537, 6538, 6539, 6540, 6541, 6542, 6543, 6544, 6545, 6546, 6547, 6548, 6549, 6550, 6551, 6552, 6553, 6554, 6555, 6556, 6557, 6558, 6559, 6560, 6561, 6562, 6563, 6564, 6565, 6566, 6567, 6568, 6569, 6570, 6571, 6572, 6573, 6574, 6575, 6576, 6577, 6578, 6579, 6580, 6581, 6582, 6583, 6584, 6585, 6586, 6587, 6588, 6589, 6590, 6591, 6592, 6593, 6594, 6595, 6596, 6597, 6598, 6599, 6600, 6601, 6602, 6603, 6604, 6605, 6606, 6607, 6608, 6609, 6610, 6611, 6612, 6613, 6614, 6615, 6616, 6617, 6618, 6619, 6620, 6621, 6622, 6623, 6624, 6625, 6626, 6627, 6628, 6629, 6630, 6631, 6632, 6633, 6634, 6635, 6636, 6637, 6638, 6639, 6640, 6641, 6642, 6643, 6644, 6645, 6646, 6647, 6648, 6649, 6650, 6651, 6652, 6653, 6654, 6655, 6656, 6657, 6658, 6659, 6660, 6661, 6662, 6663, 6664, 6665, 6666, 6667, 6668, 6669, 6670, 6671, 6672, 6673, 6674, 6675, 6676, 6677, 6678, 6679, 6680, 6681, 6682, 6683, 6684, 6685, 6686, 6687, 6688, 6689, 6690, 6691, 6692, 6693, 6694, 6695, 6696, 6697, 6698, 6699, 6700, 6701, 6702, 6703, 6704, 6705, 6706, 6707, 6708, 6709, 6710, 6711, 6712, 6713, 6714, 6715, 6716, 6717, 6718, 6719, 6720, 6721, 6722, 6723, 6724, 6725, 6726, 6727, 6728, 6729, 6730, 6731, 6732, 6733, 6734, 6735, 6736, 6737, 6738, 6739, 6740, 6741, 6742, 6743, 6744, 6745, 6746, 6747, 6748, 6749, 6750, 6751, 6752, 6753, 6754, 6755, 6756, 6757, 6758, 6759, 6760, 6761, 6762, 6763, 6764, 6765, 6766, 6767, 6768, 6769, 6770, 6771, 6772, 6773, 6774, 6775, 6776, 6777, 6778, 6779, 6780, 6781, 6782, 6783, 6784, 6785, 6786, 6787, 6788, 6789, 6790, 6791, 6792, 6793, 6794, 6795, 6796, 6797, 6798, 6799, 6800, 6801, 6802, 6803, 6804, 6805, 6806, 6807, 6808, 6809, 6810, 6811, 6812, 6813, 6814, 6815, 6816, 6817, 6818, 6819, 6820, 6821, 6822, 6823, 6824, 6825, 6826, 6827, 6828, 6829, 6830, 6831, 6832, 6833, 6834, 6835, 6836, 6837, 6838, 6839, 6840, 6841, 6842, 6843, 6844, 6845, 6846, 6847, 6848, 6849, 6850, 6851, 6852, 6853, 6854, 6855, 6856, 6857, 6858, 6859, 6860, 6861, 6862, 6863, 6864, 6865, 6866, 6867, 6868, 6869, 6870, 6871, 6872, 6873, 6874, 6875, 6876, 6877, 6878, 6879, 6880, 6881, 6882, 6883, 6884, 6885, 6886, 6887, 6888, 6889, 6890, 6891, 6892, 6893, 6894, 6895, 6896, 6897, 6898, 6899, 6900, 6901, 6902, 6903, 6904, 6905, 6906, 6907, 6908, 6909, 6910, 6911, 6912, 6913, 6914, 6915, 6916, 6917, 6918, 6919, 6920, 6921, 6922, 6923, 6924, 6925, 6926, 6927, 6928, 6929, 6930, 6931, 6932, 6933, 6934, 6935, 6936, 6937, 6938, 6939, 6940, 6941, 6942, 6943, 6944, 6945, 6946, 6947, 6948, 6949, 6950, 6951, 6952, 6953, 6954, 6955, 6956, 6957, 6958, 6959, 6960, 6961, 6962, 6963, 6964, 6965, 6966, 6967, 6968, 6969, 6970, 6971, 6972, 6973, 6974, 6975, 6976, 6977, 6978, 6979, 6980, 6981, 6982, 6983, 6984, 6985, 6986, 6987, 6988, 6989, 6990, 6991, 6992, 6993, 6994, 6995, 6996, 6997, 6998, 6999, 7000, 7001, 7002, 7003, 7004, 7005, 7006, 7007, 7008, 7009, 7010, 7011, 7012, 7013, 7014, 7015, 7016, 7017, 7018, 7019, 7020, 7021, 7022, 7023, 7024, 7025, 7026, 7027, 7028, 7029, 7030, 7031, 7032, 7033, 7034, 7035, 7036, 7037, 7038, 7039, 7040, 7041, 7042, 7043, 7044, 7045, 7046, 7047, 7048, 7049, 7050, 7051, 7052, 7053, 7054, 7055, 7056, 7057, 7058, 7059, 7060, 7061, 7062, 7063, 7064, 7065, 7066, 7067, 7068, 7069, 7070, 7071, 7072, 7073, 7074, 7075, 7076, 7077, 7078, 7079, 7080, 7081, 7082, 7083, 7084, 7085, 7086, 7087, 7088, 7089, 7090, 7091, 7092, 7093, 7094, 7095, 7096, 7097, 7098, 7099, 7100, 7101, 7102, 7103, 7104, 7105, 7106, 7107, 7108, 7109, 7110, 7111, 7112, 7113, 7114, 7115, 7116, 7117, 7118, 7119, 7120, 7121, 7122, 7123, 7124, 7125, 7126, 7127, 7128, 7129, 7130, 7131, 7132, 7133, 7134, 7135, 7136, 7137, 7138, 7139, 7140, 7141, 7142, 7143, 7144, 7145, 7146, 7147, 7148, 7149, 7150, 7151, 7152, 7153, 7154, 7155, 7156, 7157, 7158, 7159, 7160, 7161, 7162, 7163, 7164, 7165, 7166, 7167, 7168, 7169, 7170, 7171, 7172, 7173, 7174, 7175, 7176, 7177, 7178, 7179, 7180, 7181, 7182, 7183, 7184, 7185, 7186, 7187, 7188, 7189, 7190, 7191, 7192, 7193, 7194, 7195, 7196, 7197, 7198, 7199, 7200, 7201, 7202, 7203, 7204, 7205, 7206, 7207, 7208, 7209, 7210, 7211, 7212, 7213, 7214, 7215, 7216, 7217, 7218, 7219, 7220, 7221, 7222, 7223, 7224, 7225, 7226, 7227, 7228, 7229, 7230, 7231, 7232, 7233, 7234, 7235, 7236, 7237, 7238, 7239, 7240, 7241, 7242, 7243, 7244, 7245, 7246, 7247, 7248, 7249, 7250, 7251, 7252, 7253, 7254, 7255, 7256, 7257, 7258, 7259, 7260, 7261, 7262, 7263, 7264, 7265, 7266, 7267, 7268, 7269, 7270, 7271, 7272, 7273, 7274, 7275, 7276, 7277, 7278, 7279, 7280, 7281, 7282, 7283, 7284, 7285, 7286, 7287, 7288, 7289, 7290, 7291, 7292, 7293, 7294, 7295, 7296, 7297, 7298, 7299, 7300, 7301, 7302, 7303, 7304, 7305, 7306, 7307, 7308, 7309, 7310, 7311, 7312, 7313, 7314, 7315, 7316, 7317, 7318, 7319, 7320, 7321, 7322, 7323, 7324, 7325, 7326, 7327, 7328, 7329, 7330, 7331, 7332, 7333, 7334, 7335, 7336, 7337, 7338, 7339, 7340, 7341, 7342, 7343, 7344, 7345, 7346, 7347, 7348, 7349, 7350, 7351, 7352, 7353, 7354, 7355, 7356, 7357, 7358, 7359, 7360, 7361, 7362, 7363, 7364, 7365, 7366, 7367, 7368, 7369, 7370, 7371, 7372, 7373, 7374, 7375, 7376, 7377, 7378, 7379, 7380, 7381, 7382, 7383, 7384, 7385, 7386, 7387, 7388, 7389, 7390, 7391, 7392, 7393, 7394, 7395, 7396, 7397, 7398, 7399, 7400, 7401, 7402, 7403, 7404, 7405, 7406, 7407, 7408, 7409, 7410, 7411, 7412, 7413, 7414, 7415, 7416, 7417, 7418, 7419, 7420, 7421, 7422, 7423, 7424, 7425, 7426, 7427, 7428, 7429, 7430, 7431, 7432, 7433, 7434, 7435, 7436, 7437, 7438, 7439, 7440, 7441, 7442, 7443, 7444, 7445, 7446, 7447, 7448, 7449, 7450, 7451, 7452, 7453, 7454, 7455, 7456, 7457, 7458, 7459, 7460, 7461, 7462, 7463, 7464, 7465, 7466, 7467, 7468, 7469, 7470, 7471, 7472, 7473, 7474, 7475, 7476, 7477, 7478, 7479, 7480, 7481, 7482, 7483, 7484, 7485, 7486, 7487, 7488, 7489, 7490, 7491, 7492, 7493, 7494, 7495, 7496, 7497, 7498, 7499, 7500, 7501, 7502, 7503, 7504, 7505, 7506, 7507, 7508, 7509, 7510, 7511, 7512, 7513, 7514, 7515, 7516, 7517, 7518, 7519, 7520, 7521, 7522, 7523, 7524, 7525, 7526, 7527, 7528, 7529, 7530, 7531, 7532, 7533, 7534, 7535, 7536, 7537, 7538, 7539, 7540, 7541, 7542, 7543, 7544, 7545, 7546, 7547, 7548, 7549, 7550, 7551, 7552, 7553, 7554, 7555, 7556, 7557, 7558, 7559, 7560, 7561, 7562, 7563, 7564, 7565, 7566, 7567, 7568, 7569, 7570, 7571, 7572, 7573, 7574, 7575, 7576, 7577, 7578, 7579, 7580, 7581, 7582, 7583, 7584, 7585, 7586, 7587, 7588, 7589, 7590, 7591, 7592, 7593, 7594, 7595, 7596, 7597, 7598, 7599, 7600, 7601, 7602]};
loadJoints(...[{"15535":[["Under",[-4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,4.0],[0,1.0,0],0],["Under",[4.0,-3.2,4.0],[0,1.0,0],0]],"18674":[["Under",[-4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,4.0],[0,1.0,0],0],["Under",[4.0,-3.2,4.0],[0,1.0,0],0],["Stud",[0,0,0],[0,1.0,0],0]],"24309":[["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0],["Under",[-4.0,-9.6,8.0],[0,1.0,0],0],["Under",[4.0,-9.6,8.0],[0,1.0,0],0],["Under",[-4.0,-6.4,-8.0],[0,1.0,0],0],["Under",[4.0,-6.4,-8.0],[0,1.0,0],0]],"2736":[["StudBall6",[-4.8,0,0],[1.0,0,0],0]],"2739A":[["Cup6",[0,0,0],[0,-1.0,0],0],["Cup6",[0,0,-40.0],[0,-1.0,0],0]],"2815":[["Tire68",[0,0,0],[0,0,1.0],0]],"3003":[["Under",[-4.0,-9.6,-4.0],[0,1.0,0],0],["Under",[4.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-4.0,-9.6,4.0],[0,1.0,0],0],["Under",[4.0,-9.6,4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0]],"3004":[["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0],["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0]],"3023B":[["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0],["Under",[-4.0,-3.2,0],[0,1.0,0],0],["Under",[4.0,-3.2,0],[0,1.0,0],0]],"30648":[["Tire100",[0,0,0],[0,0,1.0],0]],"3065":[["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0],["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0]],"3069B":[["Under",[-4.0,-3.2,0],[0,1.0,0],0],["Under",[4.0,-3.2,0],[0,1.0,0],0]],"32001":[["Stud",[-20.0,0,-4.0],[0,1.0,0],0],["Stud",[-12.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[12.0,0,-4.0],[0,1.0,0],0],["Stud",[20.0,0,-4.0],[0,1.0,0],0],["Stud",[-20.0,0,4.0],[0,1.0,0],0],["Stud",[-12.0,0,4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0],["Stud",[12.0,0,4.0],[0,1.0,0],0],["Stud",[20.0,0,4.0],[0,1.0,0],0],["Under",[-20.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-12.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[12.0,-3.2,-4.0],[0,1.0,0],0],["Under",[20.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-20.0,-3.2,4.0],[0,1.0,0],0],["Under",[-12.0,-3.2,4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,4.0],[0,1.0,0],0],["Under",[4.0,-3.2,4.0],[0,1.0,0],0],["Under",[12.0,-3.2,4.0],[0,1.0,0],0],["Under",[20.0,-3.2,4.0],[0,1.0,0],0],["PinHole",[-16.0,-1.6,0],[0,1.0,0],3.2],["PinHole",[-8.0,-1.6,0],[0,1.0,0],3.2],["PinHole",[0,-1.6,0],[0,1.0,0],3.2],["PinHole",[8.0,-1.6,0],[0,1.0,0],3.2],["PinHole",[16.0,-1.6,0],[0,1.0,0],3.2]],"32014":[["Under",[-4.0,12.0,4.0],[0,-1.0,0],0],["Under",[4.0,12.0,4.0],[0,-1.0,0],0],["Under",[-4.0,4.0,12.0],[0,0,-1.0],0],["Under",[4.0,4.0,12.0],[0,0,-1.0],0]],"32064C":[["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0],["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0]],"32192":[["Under",[-4.00001,3.99999,12.0],[0,0,-1.0],0],["Under",[3.99999,3.99999,12.0],[0,0,-1.0],0]],"32293":[["Cup6",[0,0,0],[0,1.0,0],0],["Cup6",[0,0,-64.0],[0,1.0,0],0]],"33299":[["Under",[0,0,-16.0],[0,-1.0,0],0]],"3700":[["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0],["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0]],"3701":[["Stud",[-12.0,0,0],[0,1.0,0],0],["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0],["Stud",[12.0,0,0],[0,1.0,0],0],["Under",[-12.0,-9.6,0],[0,1.0,0],0],["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0],["Under",[12.0,-9.6,0],[0,1.0,0],0]],"3702":[["Stud",[-28.0,0,0],[0,1.0,0],0],["Stud",[-20.0,0,0],[0,1.0,0],0],["Stud",[-12.0,0,0],[0,1.0,0],0],["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0],["Stud",[12.0,0,0],[0,1.0,0],0],["Stud",[20.0,0,0],[0,1.0,0],0],["Stud",[28.0,0,0],[0,1.0,0],0],["Under",[-28.0,-9.6,0],[0,1.0,0],0],["Under",[-20.0,-9.6,0],[0,1.0,0],0],["Under",[-12.0,-9.6,0],[0,1.0,0],0],["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0],["Under",[12.0,-9.6,0],[0,1.0,0],0],["Under",[20.0,-9.6,0],[0,1.0,0],0],["Under",[28.0,-9.6,0],[0,1.0,0],0]],"3703":[["Stud",[-60.0,0,0],[0,1.0,0],0],["Stud",[-52.0,0,0],[0,1.0,0],0],["Stud",[-44.0,0,0],[0,1.0,0],0],["Stud",[-36.0,0,0],[0,1.0,0],0],["Stud",[-28.0,0,0],[0,1.0,0],0],["Stud",[-20.0,0,0],[0,1.0,0],0],["Stud",[-12.0,0,0],[0,1.0,0],0],["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0],["Stud",[12.0,0,0],[0,1.0,0],0],["Stud",[20.0,0,0],[0,1.0,0],0],["Stud",[28.0,0,0],[0,1.0,0],0],["Stud",[36.0,0,0],[0,1.0,0],0],["Stud",[44.0,0,0],[0,1.0,0],0],["Stud",[52.0,0,0],[0,1.0,0],0],["Stud",[60.0,0,0],[0,1.0,0],0],["Under",[-60.0,-9.6,0],[0,1.0,0],0],["Under",[-52.0,-9.6,0],[0,1.0,0],0],["Under",[-44.0,-9.6,0],[0,1.0,0],0],["Under",[-36.0,-9.6,0],[0,1.0,0],0],["Under",[-28.0,-9.6,0],[0,1.0,0],0],["Under",[-20.0,-9.6,0],[0,1.0,0],0],["Under",[-12.0,-9.6,0],[0,1.0,0],0],["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0],["Under",[12.0,-9.6,0],[0,1.0,0],0],["Under",[20.0,-9.6,0],[0,1.0,0],0],["Under",[28.0,-9.6,0],[0,1.0,0],0],["Under",[36.0,-9.6,0],[0,1.0,0],0],["Under",[44.0,-9.6,0],[0,1.0,0],0],["Under",[52.0,-9.6,0],[0,1.0,0],0],["Under",[60.0,-9.6,0],[0,1.0,0],0]],"3709B":[["Stud",[-12.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[12.0,0,-4.0],[0,1.0,0],0],["Stud",[-12.0,0,4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0],["Stud",[12.0,0,4.0],[0,1.0,0],0],["Under",[-12.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[12.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-12.0,-3.2,4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,4.0],[0,1.0,0],0],["Under",[4.0,-3.2,4.0],[0,1.0,0],0],["Under",[12.0,-3.2,4.0],[0,1.0,0],0],["PinHole",[-8.0,-1.6,0],[0,1.0,0],3.2],["PinHole",[0,-1.6,0],[0,1.0,0],3.2],["PinHole",[8.0,-1.6,0],[0,1.0,0],3.2]],"3710":[["Stud",[-12.0,0,0],[0,1.0,0],0],["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0],["Stud",[12.0,0,0],[0,1.0,0],0],["Under",[-12.0,-3.2,0],[0,1.0,0],0],["Under",[-4.0,-3.2,0],[0,1.0,0],0],["Under",[4.0,-3.2,0],[0,1.0,0],0],["Under",[12.0,-3.2,0],[0,1.0,0],0]],"3738":[["Stud",[-28.0,0,-4.0],[0,1.0,0],0],["Stud",[-20.0,0,-4.0],[0,1.0,0],0],["Stud",[-12.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[12.0,0,-4.0],[0,1.0,0],0],["Stud",[20.0,0,-4.0],[0,1.0,0],0],["Stud",[28.0,0,-4.0],[0,1.0,0],0],["Stud",[-28.0,0,4.0],[0,1.0,0],0],["Stud",[-20.0,0,4.0],[0,1.0,0],0],["Stud",[-12.0,0,4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0],["Stud",[12.0,0,4.0],[0,1.0,0],0],["Stud",[20.0,0,4.0],[0,1.0,0],0],["Stud",[28.0,0,4.0],[0,1.0,0],0],["Under",[-28.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-20.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-12.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[12.0,-3.2,-4.0],[0,1.0,0],0],["Under",[20.0,-3.2,-4.0],[0,1.0,0],0],["Under",[28.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-28.0,-3.2,4.0],[0,1.0,0],0],["Under",[-20.0,-3.2,4.0],[0,1.0,0],0],["Under",[-12.0,-3.2,4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,4.0],[0,1.0,0],0],["Under",[4.0,-3.2,4.0],[0,1.0,0],0],["Under",[12.0,-3.2,4.0],[0,1.0,0],0],["Under",[20.0,-3.2,4.0],[0,1.0,0],0],["Under",[28.0,-3.2,4.0],[0,1.0,0],0],["PinHole",[-24.0,-1.6,0],[0,1.0,0],3.2],["PinHole",[-16.0,-1.6,0],[0,1.0,0],3.2],["PinHole",[-8.0,-1.6,0],[0,1.0,0],3.2],["PinHole",[0,-1.6,0],[0,1.0,0],3.2],["PinHole",[8.0,-1.6,0],[0,1.0,0],3.2],["PinHole",[16.0,-1.6,0],[0,1.0,0],3.2],["PinHole",[24.0,-1.6,0],[0,1.0,0],3.2]],"3894":[["Stud",[-20.0,0,0],[0,1.0,0],0],["Stud",[-12.0,0,0],[0,1.0,0],0],["Stud",[-4.0,0,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0],["Stud",[12.0,0,0],[0,1.0,0],0],["Stud",[20.0,0,0],[0,1.0,0],0],["Under",[-20.0,-9.6,0],[0,1.0,0],0],["Under",[-12.0,-9.6,0],[0,1.0,0],0],["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0],["Under",[12.0,-9.6,0],[0,1.0,0],0],["Under",[20.0,-9.6,0],[0,1.0,0],0]],"39370":[["Race19",[0,-18.4,0],[0,1.0,0],0]],"3941":[["Under",[4.0,-9.6,4.0],[0,1.0,0],0],["Under",[-4.0,-9.6,4.0],[0,1.0,0],0],["Under",[4.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-4.0,-9.6,-4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0]],"39789":[["Under",[-12.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-4.0,-9.6,-4.0],[0,1.0,0],0],["Under",[4.0,-9.6,-4.0],[0,1.0,0],0],["Under",[12.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-12.0,-9.6,4.0],[0,1.0,0],0],["Under",[-4.0,-9.6,4.0],[0,1.0,0],0],["Under",[4.0,-9.6,4.0],[0,1.0,0],0],["Under",[12.0,-9.6,4.0],[0,1.0,0],0],["Stud",[-12.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[12.0,0,-4.0],[0,1.0,0],0],["Stud",[-12.0,0,4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0],["Stud",[12.0,0,4.0],[0,1.0,0],0]],"39793":[["Under",[0,4.0,8.0],[0,-1.0,0],0],["Under",[0,4.0,-8.0],[0,-1.0,0],0],["Under",[8.0,4.0,0],[0,-1.0,0],0],["Under",[0,4.0,0],[0,-1.0,0],0],["Under",[-8.0,4.0,0],[0,-1.0,0],0],["Under",[0,-4.0,-8.0],[0,1.0,0],0],["Under",[-8.0,-4.0,0],[0,1.0,0],0],["Under",[0,-4.0,0],[0,1.0,0],0],["Under",[0,-4.0,8.0],[0,1.0,0],0]],"39794":[["Under",[-16.0,0,-44.0],[0,0,1.0],0],["Under",[0,0,-44.0],[0,0,1.0],0],["Under",[16.0,0,-44.0],[0,0,1.0],0]],"4032A":[["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,4.0],[0,1.0,0],0],["Under",[4.0,-3.2,4.0],[0,1.0,0],0]],"41749":[["Stud",[0,0,4.0],[0,1.0,0],0],["Stud",[0,0,-4.0],[0,1.0,0],0],["Under",[-16.0,-9.6,4.0],[0,1.0,0],0],["Under",[-16.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-8.0,-9.6,4.0],[0,1.0,0],0],["Under",[-8.0,-9.6,-4.0],[0,1.0,0],0],["Under",[0,-9.6,4.0],[0,1.0,0],0],["Under",[0,-9.6,-4.0],[0,1.0,0],0],["Under",[0,-19.2,44.0],[0,1.0,0],0],["Under",[0,-19.2,52.0],[0,1.0,0],0]],"41750":[["Under",[0,-9.6,4.0],[0,1.0,0],0],["Under",[0,-9.6,-4.0],[0,1.0,0],0],["Under",[8.0,-9.6,4.0],[0,1.0,0],0],["Under",[8.0,-9.6,-4.0],[0,1.0,0],0],["Under",[16.0,-9.6,4.0],[0,1.0,0],0],["Under",[16.0,-9.6,-4.0],[0,1.0,0],0],["Stud",[0,0,4.0],[0,1.0,0],0],["Stud",[0,0,-4.0],[0,1.0,0],0],["Under",[0,-19.2,44.0],[0,1.0,0],0],["Under",[0,-19.2,52.0],[0,1.0,0],0]],"41751":[["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Under",[20.0,-9.6,-4.0],[0,1.0,0],0],["Under",[20.0,-9.6,4.0],[0,1.0,0],0],["Under",[12.0,-9.6,-4.0],[0,1.0,0],0],["Under",[4.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-4.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-12.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-20.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-20.0,-9.6,4.0],[0,1.0,0],0],["Under",[4.0,-19.2,44.0],[0,1.0,0],0],["Under",[4.0,-19.2,52.0],[0,1.0,0],0],["Under",[-4.0,-19.2,44.0],[0,1.0,0],0],["Under",[-4.0,-19.2,52.0],[0,1.0,0],0]],"4185":[["Wheel68",[0,0,0],[0,0,1.0],0]],"41897":[["Tire36",[0,0,0],[0,0,-1.0],0]],"42610":[["Wheel150",[0,0,0],[0,0,1.0],0]],"4282":[["Stud",[-60.0,0,-4.0],[0,1.0,0],0],["Stud",[-52.0,0,-4.0],[0,1.0,0],0],["Stud",[-44.0,0,-4.0],[0,1.0,0],0],["Stud",[-36.0,0,-4.0],[0,1.0,0],0],["Stud",[-28.0,0,-4.0],[0,1.0,0],0],["Stud",[-20.0,0,-4.0],[0,1.0,0],0],["Stud",[-12.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[12.0,0,-4.0],[0,1.0,0],0],["Stud",[20.0,0,-4.0],[0,1.0,0],0],["Stud",[28.0,0,-4.0],[0,1.0,0],0],["Stud",[36.0,0,-4.0],[0,1.0,0],0],["Stud",[44.0,0,-4.0],[0,1.0,0],0],["Stud",[52.0,0,-4.0],[0,1.0,0],0],["Stud",[60.0,0,-4.0],[0,1.0,0],0],["Stud",[-60.0,0,4.0],[0,1.0,0],0],["Stud",[-52.0,0,4.0],[0,1.0,0],0],["Stud",[-44.0,0,4.0],[0,1.0,0],0],["Stud",[-36.0,0,4.0],[0,1.0,0],0],["Stud",[-28.0,0,4.0],[0,1.0,0],0],["Stud",[-20.0,0,4.0],[0,1.0,0],0],["Stud",[-12.0,0,4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0],["Stud",[12.0,0,4.0],[0,1.0,0],0],["Stud",[20.0,0,4.0],[0,1.0,0],0],["Stud",[28.0,0,4.0],[0,1.0,0],0],["Stud",[36.0,0,4.0],[0,1.0,0],0],["Stud",[44.0,0,4.0],[0,1.0,0],0],["Stud",[52.0,0,4.0],[0,1.0,0],0],["Stud",[60.0,0,4.0],[0,1.0,0],0],["Under",[-60.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-52.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-44.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-36.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-28.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-20.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-12.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[12.0,-3.2,-4.0],[0,1.0,0],0],["Under",[20.0,-3.2,-4.0],[0,1.0,0],0],["Under",[28.0,-3.2,-4.0],[0,1.0,0],0],["Under",[36.0,-3.2,-4.0],[0,1.0,0],0],["Under",[44.0,-3.2,-4.0],[0,1.0,0],0],["Under",[52.0,-3.2,-4.0],[0,1.0,0],0],["Under",[60.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-60.0,-3.2,4.0],[0,1.0,0],0],["Under",[-52.0,-3.2,4.0],[0,1.0,0],0],["Under",[-44.0,-3.2,4.0],[0,1.0,0],0],["Under",[-36.0,-3.2,4.0],[0,1.0,0],0],["Under",[-28.0,-3.2,4.0],[0,1.0,0],0],["Under",[-20.0,-3.2,4.0],[0,1.0,0],0],["Under",[-12.0,-3.2,4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,4.0],[0,1.0,0],0],["Under",[4.0,-3.2,4.0],[0,1.0,0],0],["Under",[12.0,-3.2,4.0],[0,1.0,0],0],["Under",[20.0,-3.2,4.0],[0,1.0,0],0],["Under",[28.0,-3.2,4.0],[0,1.0,0],0],["Under",[36.0,-3.2,4.0],[0,1.0,0],0],["Under",[44.0,-3.2,4.0],[0,1.0,0],0],["Under",[52.0,-3.2,4.0],[0,1.0,0],0],["Under",[60.0,-3.2,4.0],[0,1.0,0],0]],"44126":[["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Under",[4.0,-9.6,-4.0],[0,1.0,0],0],["Under",[4.0,-9.6,4.0],[0,1.0,0],0],["Under",[4.0,-9.6,12.0],[0,1.0,0],0],["Under",[4.0,-9.6,20.0],[0,1.0,0],0],["Under",[4.0,-9.6,28.0],[0,1.0,0],0],["Under",[4.0,-9.6,36.0],[0,1.0,0],0],["Under",[-4.0,-9.6,-4.0],[0,1.0,0],0],["Under",[-4.0,-9.6,4.0],[0,1.0,0],0],["Under",[-4.0,-9.6,12.0],[0,1.0,0],0],["Under",[-4.0,-9.6,20.0],[0,1.0,0],0],["Under",[-4.0,-9.6,28.0],[0,1.0,0],0],["Under",[-4.0,-9.6,36.0],[0,1.0,0],0]],"44309":[["Tire28",[0,0,0],[0,0,1.0],0]],"44375B":[["Under",[-4.0,-6.4,-20.00001],[0,1.0,0],0],["Under",[4.0,-6.4,-20.00001],[0,1.0,0],0],["Under",[20.0,-6.4,-4.00001],[0,1.0,0],0],["Under",[20.0,-6.4,3.99999],[0,1.0,0],0],["Under",[-4.0,-6.4,19.99999],[0,1.0,0],0],["Under",[4.0,-6.4,19.99999],[0,1.0,0],0],["Under",[-20.0,-6.4,-4.00001],[0,1.0,0],0],["Under",[-20.0,-6.4,3.99999],[0,1.0,0],0],["Under",[-4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,4.0],[0,1.0,0],0],["Under",[4.0,-3.2,4.0],[0,1.0,0],0],["Stud",[-4.0,0,-4.0],[0,1.0,0],0],["Stud",[4.0,0,-4.0],[0,1.0,0],0],["Stud",[-4.0,0,4.0],[0,1.0,0],0],["Stud",[4.0,0,4.0],[0,1.0,0],0]],"46372":[["Under",[0,-8.0,4.0],[0,0,-1.0],0],["Under",[8.0,0,4.0],[0,0,-1.0],0],["Under",[-8.0,1e-05,4.0],[0,0,-1.0],0],["Under",[0,-8.0,-4.0],[0,0,1.0],0],["Under",[-8.0,1e-05,-4.0],[0,0,1.0],0],["Under",[8.0,0,-4.0],[0,0,1.0],0]],"50951":[["Tire150",[0,0,0],[0,0,1.0],0]],"52629":[["Ball19",[0,0,0],[0,-1.0,0],0]],"53992C01":[["Tire28",[-47.956,0,0.312],[0,0,1.0],0],["Tire28",[47.952,0,0.312],[0,0,1.0],0]],"55976":[["Tire28",[0,0,0],[0,0,1.0],0]],"55981":[["Wheel100",[0,0,0],[0,0,1.0],0]],"56145":[["Wheel28",[0,0,0],[0,0,-1.0],0]],"56903":[["Wheel24",[0,0,0],[0,0,1.0],0]],"56908":[["Wheel36",[0,-0.00028,0],[0,0,1.0],0]],"61254":[["Tire24",[0,0,0],[0,0,1.0],0]],"6587":[["Stud",[12.0,0,0],[1.0,0,0],0],["Axle",[-8.0,0,0],[1.0,0,0],8],["Axle",[0,0,0],[1.0,0,0],8]],"6628":[["StudBall6",[-4.0,0,0],[1.0,0,0],0]],"73200B-F1":[["Under",[-4.0,-4.0,-3.5],[0,0,1.0],0],["Under",[4.0,-4.0,-3.5],[0,0,1.0],0],["Under",[-4.0,-12.0,-3.5],[0,0,1.0],0],["Under",[4.0,-12.0,-3.5],[0,0,1.0],0],["Under",[-4.0,-16.0,0.5],[0,1.0,0],0],["Under",[4.0,-16.0,0.5],[0,1.0,0],0],["Hips",[0,0,0],[0,1.0,0],0]],"85984":[["Under",[4.0,0,0],[0,1.0,0],0],["Under",[-4.0,0,0],[0,1.0,0],0]],"92911":[["Race18",[0,0,0],[0,0,1.0],0]],"99009":[["Turn247",[0,-3.2,0],[0,1.0,0],0]],"99010":[["Turn246",[0,-3.2,0],[0,1.0,0],0]],"99948":[["Ball18",[0,0,0],[0,1.0,0],0]],"VX-228-2500-210":[["Tire44",[0,0,0],[0,0,1.0],0]],"6035":[["Under",[-4.0,-9.6,0],[0,1.0,0],0],["Stud",[-4.0,0,0],[0,1.0,0],0],["Under",[4.0,-9.6,0],[0,1.0,0],0],["Stud",[4.0,0,0],[0,1.0,0],0]],"98138P0K":[["Under",[0,-3.2,0],[0,1.0,0],0]],"98138PX6":[["Under",[0,-3.2,0],[0,1.0,0],0]],"14769PB209":[["Under",[-4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[-4.0,-3.2,4.0],[0,1.0,0],0],["Under",[4.0,-3.2,-4.0],[0,1.0,0],0],["Under",[4.0,-3.2,4.0],[0,1.0,0],0]],"57539":[["Pin",[-4.0,0,0],[1.0,0,0],8],["Pin",[140.0,0,0],[1.0,0,0],8]],"87083":[["Axle",[-12.0,0,0],[1.0,0,0],8],["Axle",[-4.0,0,0],[1.0,0,0],8],["Axle",[4.0,0,0],[1.0,0,0],8]],"55013":[["Axle",[-28.0,0,0],[1.0,0,0],8],["Axle",[-20.0,0,0],[1.0,0,0],8],["Axle",[-12.0,0,0],[1.0,0,0],8],["Axle",[-4.0,0,0],[1.0,0,0],8],["Axle",[4.0,0,0],[1.0,0,0],8],["Axle",[12.0,0,0],[1.0,0,0],8],["Axle",[20.0,0,0],[1.0,0,0],8]],"57518":[["TreadA",[0,0,0],[1.0,0,0],0],["TreadB",[0,0,12.0],[1.0,0,0],0]],"95646":[["EV3Bay",[0,-36.0,0],[0,1.0,0],0]],"95656":[["EV3Pack",[0,0,0],[0,1.0,0],0]],"BB1142C01":[["SpikeBay",[0,9.6,0],[0,1.0,0],0]],"55422C01":[["SpikePack",[0,9.6,0],[0,1.0,0],0]],"BL_973PB2346C01":[["Waist",[-8.0,0,-4.0],[0,1.0,0],0],["Neck",[-8.0,12.8,-4.0],[0,1.0,0],0]],"BL_973PB2680C01":[["Waist",[-8.0,0,-4.0],[0,1.0,0],0],["Neck",[-8.0,12.8,-4.0],[0,1.0,0],0]],"973P2D":[["Waist",[0,-12.8,0],[0,1.0,0],0],["Neck",[0,0,0],[0,1.0,0],0],["ShoulderR",[-5.832,-3.632,0],[-0.98533,0.17067,0],0],["ShoulderL",[5.832,-3.632,0],[0.98533,0.17067,0],0]],"3626BP01":[["Head",[0,-9.6,0],[0,1.0,0],0],["HairPin",[0,0,0],[0,1.0,0],0],["Stud",[0,0,0],[0,1.0,0],0]],"3626BP8C":[["Head",[0,-9.6,0],[0,1.0,0],0],["HairPin",[0,0,0],[0,1.0,0],0],["Stud",[0,0,0],[0,1.0,0],0]],"3626CP73":[["Head",[0,-9.6,0],[0,1.0,0],0],["HairPin",[0,0,0],[0,1.0,0],0],["Stud",[0,0,0],[0,1.0,0],0]],"62696":[["Hair",[0,0,0],[0,1.0,0],0]],"98385":[["Hair",[0,0,0],[0,1.0,0],0]],"4485B":[["Hair",[0,0,0],[0,1.0,0],0]],"6093A":[["Hair",[0,0,0],[0,1.0,0],0]],"3818":[["ArmR",[0.4,0,0],[-1.0,0,0],0],["Cuff",[-2.0,-7.6,3.8],[0,-0.70711,0.70711],0]],"3819":[["ArmL",[-0.4,0,0],[1.0,0,0],0],["Cuff",[2.0,-7.6,4.0],[0,-0.70711,0.70711],0]],"3820":[["Wrist",[0,0,0],[0,0,1.0],0]],"41752":[["PinHole",[-4.0,0,0],[0,0,1.0],8],["PinHole",[4.0,0,0],[0,0,1.0],8]],"41753":[["PinHole",[-4.0,0,0],[0,0,1.0],8],["PinHole",[4.0,0,0],[0,0,1.0],8]],"VX-228-2500-1916":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-324":[["SquareHole",[0,-6.35,0],[0,1.0,0],4.572],["SquareHole",[0,6.35,0],[0,1.0,0],4.572]],"VX-228-2500-1917":[["SquareHole",[0,0,-6.35],[0,0,1.0],4.572]],"VX-228-2500-163":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-463":[["SquareHole",[0,0,-9.525],[0,0,1.0],4.572]],"VX-228-2500-250":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-213":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-461":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-2181":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-1407":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-233":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-244":[["SquareHole",[0,0,-9.525],[0,0,1.0],4.572]],"VX-228-2500-420":[["SquareHole",[0,0,-3.175],[0,0,1.0],4.572]],"VX-228-2500-246":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-1141":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-141":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-1548":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-164":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-2182":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-251":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-235":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-227":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-421":[["SquareHole",[0,0,-9.525],[0,0,1.0],4.572]],"VX-228-2500-1926":[["SquareHole",[0,0,-9.525],[0,0,1.0],4.572]],"VX-228-2500-1950":[["SquareHole",[0,0,0],[0,0,1.0],4.572],["Wheel1950",[0,0,-9.08],[0,0,1.0],0]],"VX-228-2500-1953":[["SquareHole",[0,0,0],[0,0,1.0],4.572],["Wheel1953",[0,0,-9.08],[0,0,1.0],0]],"VX-228-2500-1140":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-140":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-1925":[["SquareHole",[0,0,0],[0,1.0,0],4.572]],"VX-228-2500-165":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-236":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-218":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-252":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-214":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-462":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-1919":[["SquareHole",[0,0,0],[0,1.0,0],4.572]],"VX-228-2500-1159":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-161":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-1410":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-237":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-166":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-253":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-228":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-1922":[["SquareHole",[0,0,0],[0,1.0,0],4.572]],"VX-228-2500-1383":[["SquareHole",[20.7865,23.0385,31.181],[0,0,1.0],4.572]],"VX-228-2500-254":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-215":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-2180":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-232":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-319":[["SquareHole",[0,0,0],[1.0,0,0],6.1]],"VX-228-2500-318":[["SquareHole",[0,0,0],[1.0,0,0],6.1]],"VX-228-2500-1303":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-355":[["SquareHole",[0,0,6.35],[0,0,1.0],4.572]],"VX-228-2500-354":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-473":[["SquareHole",[0,0,0],[0,1.0,0],4.572]],"VX-228-2500-297":[["SquareHole",[0,0,0],[0,1.0,0],4.572]],"VX-228-2500-477":[["SquareHole",[0,0,-6.35],[0,0,1.0],4.572]],"VX-228-2500-1446":[["SquareHole",[0,0,0],[0,1.0,0],4.572]],"VX-228-2500-219":[["SquareHole",[0,0,9.525],[0,0,1.0],17.272]],"VX-228-2500-1306":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-1211":[["SquareHole",[0,0,0],[0,0,1.0],4.572],["Wheel64",[0,0,6.35],[0,0,1.0],0]],"VX-228-2500-211":[["SquareHole",[0,0,0],[0,0,1.0],6.35],["Wheel64",[0,0,6.35],[0,0,1.0],0]],"VX-228-2500-125":[["SquareHole",[0,0,-3.6195],[0,0,1.0],5.461],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-1305":[["SquareHole",[0,0,0],[0,0,1.0],4.572]],"VX-228-2500-1907":[["SquareHole",[0,0,-3.175],[0,0,1.0],4.572]],"VX-228-2500-1208":[["SquareHole",[0,0,0],[0,0,1.0],4.572],["Wheel44",[0,0,6.35],[0,0,1.0],0]],"VX-228-2500-208":[["SquareHole",[0,0,0],[0,0,1.0],6.35],["Wheel44",[0,0,6.35],[0,0,1.0],0]],"VX-228-2500-063":[["Pin",[0,0,-6.35],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-064":[["Pin",[0,0,-9.525],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-109":[["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-066":[["Pin",[0,0,-22.225],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-1470":[["Pin",[0,-12.7,0],[0,-1.0,0],6.35]],"VX-228-2500-065":[["Pin",[0,0,-15.875],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-129":[["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-130":[["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-279":[["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-1254":[["Pin",[-9.525,0,-6.35],[-1.0,0,0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-1255":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35],["Pin",[22.225,0,-6.35],[1.0,0,0],6.35]],"VX-228-2500-314":[["Pin",[-19.05,-3.175,0],[0,-1.0,0],6.35],["Pin",[19.05,-3.175,0],[0,-1.0,0],6.35]],"VX-228-2500-067":[["Pin",[0,0,-28.575],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-133":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-128":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-135":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-283":[["Pin",[-12.7,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-132":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-131":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-134":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-136":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-137":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-372":[["Pin",[-12.7,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-371":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-368":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-069":[["Pin",[0,0,-41.275],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-1906":[["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-070":[["Pin",[0,0,-53.975],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-1934":[["Pin",[-61.44294,4.03106,7.90371],[-1.0,0,0],6.35],["Pin",[21.10706,4.03106,7.90371],[1.0,0,0],6.35]],"VX-228-2500-072":[["Pin",[0,0,-79.375],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-1061":[["Pin",[0,0,-104.775],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-270":[["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,15.875],[0,0,1.0],6.35]],"VX-228-2500-272":[["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,28.575],[0,0,1.0],6.35]],"VX-228-2500-259":[["Pin",[-3.175,0,0],[-1.0,0,0],6.35],["Pin",[-3.175,12.7,0],[-1.0,0,0],6.35],["Pin",[28.575,0,0],[1.0,0,0],6.35],["Pin",[28.575,12.7,0],[1.0,0,0],6.35]],"VX-228-2500-271":[["Pin",[-12.7,0,-3.175],[0,0,-1.0],6.35],["Pin",[-12.7,0,15.875],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,15.875],[0,0,1.0],6.35]],"VX-228-2500-274":[["Pin",[-12.7,0,-3.175],[0,0,-1.0],6.35],["Pin",[-12.7,0,22.225],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,22.225],[0,0,1.0],6.35]],"VX-228-2500-220":[["Pin",[0,0,-28.575],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,-28.575],[0,0,-1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-277":[["Pin",[-12.7,0,-3.175],[0,0,-1.0],6.35],["Pin",[-12.7,0,41.275],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,41.275],[0,0,1.0],6.35]],"VX-228-2500-241":[["Pin",[-5.15772,-3.50443,18.9],[0,-1.0,0],6.35],["Pin",[7.54228,-3.50443,18.9],[0,-1.0,0],6.35]],"VX-228-2500-1859":[["Pin",[-15.875,-11.5,5.0],[-1.0,0,0],6.35],["Pin",[-15.875,-11.5,17.7],[-1.0,0,0],6.35],["Pin",[15.875,-11.5,5.0],[1.0,0,0],6.35],["Pin",[15.875,-11.5,17.7],[1.0,0,0],6.35]],"VX-228-2500-1853":[["Pin",[0,0,2.175],[0,0,1.0],6.35]],"VX-228-2500-1258":[["Pin",[-9.525,0,-19.05],[-1.0,0,0],6.35],["Pin",[-9.525,0,-6.35],[-1.0,0,0],6.35],["Pin",[0,0,-28.575],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,-28.575],[0,0,-1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35],["Pin",[22.225,0,-19.05],[1.0,0,0],6.35],["Pin",[22.225,0,-6.35],[1.0,0,0],6.35]],"VX-228-2500-240":[["Pin",[-4.86397,-1.06804,18.9],[0,-1.0,0],6.35],["Pin",[7.83603,-1.06804,18.9],[0,-1.0,0],6.35]],"VX-228-2500-239":[["Pin",[0.37999,2.25931,18.19979],[0,-1.0,0],6.35],["Pin",[13.07999,2.25931,18.19979],[0,-1.0,0],6.35]],"VX-228-2500-1251":[["Pin",[-9.525,0,-6.35],[-1.0,0,0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35],["Pin",[22.225,0,-6.35],[1.0,0,0],6.35]],"VX-228-2500-1250":[["Pin",[-6.35,0,-15.875],[0,0,-1.0],6.35],["Pin",[-6.35,0,3.175],[0,0,1.0],6.35],["Pin",[3.175,0,-6.35],[1.0,0,0],6.35]],"VX-228-2500-1253":[["Pin",[0,0,-28.575],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[12.7,0,-28.575],[0,0,-1.0],6.35],["Pin",[12.7,0,3.175],[0,0,1.0],6.35],["Pin",[22.225,0,-19.05],[1.0,0,0],6.35],["Pin",[22.225,0,-6.35],[1.0,0,0],6.35]],"VX-228-2500-126":[["Pin",[0,-3.175,-19.05],[0,-1.0,0],6.35],["Pin",[0,-3.175,-6.35],[0,-1.0,0],6.35],["Pin",[0,6.35,3.175],[0,0,1.0],6.35],["Pin",[0,19.05,3.175],[0,0,1.0],6.35]],"VX-228-2500-242":[["Pin",[2.63021,8.85522,13.08657],[0,-1.0,0],6.35],["Pin",[15.33021,8.85522,13.08657],[0,-1.0,0],6.35]],"VX-228-2500-127":[["Pin",[0,-3.175,-6.35],[0,-1.0,0],6.35],["Pin",[0,6.35,3.175],[0,0,1.0],6.35]],"VX-228-2500-084":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35]],"VX-228-2500-2258":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35]],"VX-228-2500-097":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,-9.525],[0,0,-1.0],6.35]],"VX-228-2500-085":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,-9.525],[0,0,-1.0],6.35]],"VX-228-2500-073":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35]],"VX-228-2500-098":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,-9.525],[0,0,-1.0],6.35]],"VX-228-2500-086":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35]],"VX-228-2500-090":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35]],"VX-228-2500-087":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,-9.525],[0,0,-1.0],6.35]],"VX-228-2500-099":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["SheetPin",[0,0,0.127],[0,1.0,0],0]],"VX-228-2500-093":[["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Pin",[0,0,3.175],[0,0,-1.0],6.35],["Pin",[0,0,11.295],[0,0,1.0],6.35],["Pin",[0,0,17.645],[0,0,1.0],6.35],["Pin",[0,0,23.995],[0,0,1.0],6.35]],"VX-228-2500-091":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Square",[0,0,-10.89],[0,0,1.0],6.35]],"VX-228-2500-328":[["Square",[0,0,-0.46],[0,0,1.0],6.35],["Square",[0,0,-6.81],[0,0,1.0],6.35]],"VX-228-2500-092":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-3.175],[0,0,-1.0],6.35],["Square",[0,0,-15.75],[0,0,1.0],6.35]],"VX-228-2500-078":[["Square",[0,0,12.236],[0,0,1.0],6.35],["Square",[0,0,5.886],[0,0,1.0],6.35],["Square",[0,0,-0.464],[0,0,1.0],6.35],["Square",[0,0,-6.814],[0,0,1.0],6.35],["Square",[0,0,-13.164],[0,0,1.0],6.35]],"VX-228-2500-2234":[["Square",[0,0,-0.46],[0,0,1.0],6.35],["Square",[0,0,-6.81],[0,0,1.0],6.35],["Square",[0,0,-13.16],[0,0,1.0],6.35],["Square",[0,0,-19.51],[0,0,1.0],6.35],["Square",[0,0,-25.86],[0,0,1.0],6.35]],"VX-228-2500-094":[["Square",[0,0,18.586],[0,0,1.0],6.35],["Square",[0,0,12.236],[0,0,1.0],6.35],["Square",[0,0,5.886],[0,0,1.0],6.35],["Square",[0,0,-0.464],[0,0,1.0],6.35],["Square",[0,0,-6.814],[0,0,1.0],6.35],["Square",[0,0,-13.164],[0,0,1.0],6.35],["Square",[0,0,-19.514],[0,0,1.0],6.35]],"VX-228-2500-2236":[["Square",[0,0,-0.46],[0,0,1.0],6.35],["Square",[0,0,-6.81],[0,0,1.0],6.35],["Square",[0,0,-13.16],[0,0,1.0],6.35],["Square",[0,0,-19.51],[0,0,1.0],6.35],["Square",[0,0,-25.86],[0,0,1.0],6.35],["Square",[0,0,-32.21],[0,0,1.0],6.35],["Square",[0,0,-38.56],[0,0,1.0],6.35]],"VX-228-2500-079":[["Square",[0,0,24.936],[0,0,1.0],6.35],["Square",[0,0,18.586],[0,0,1.0],6.35],["Square",[0,0,12.236],[0,0,1.0],6.35],["Square",[0,0,5.886],[0,0,1.0],6.35],["Square",[0,0,-0.464],[0,0,1.0],6.35],["Square",[0,0,-6.814],[0,0,1.0],6.35],["Square",[0,0,-13.164],[0,0,1.0],6.35],["Square",[0,0,-19.514],[0,0,1.0],6.35],["Square",[0,0,-25.864],[0,0,1.0],6.35]],"VX-228-2500-2238":[["Square",[0,0,-0.46],[0,0,1.0],6.35],["Square",[0,0,-6.81],[0,0,1.0],6.35],["Square",[0,0,-13.16],[0,0,1.0],6.35],["Square",[0,0,-19.51],[0,0,1.0],6.35],["Square",[0,0,-25.86],[0,0,1.0],6.35],["Square",[0,0,-32.21],[0,0,1.0],6.35],["Square",[0,0,-38.56],[0,0,1.0],6.35],["Square",[0,0,-44.91],[0,0,1.0],6.35],["Square",[0,0,-51.26],[0,0,1.0],6.35]],"VX-228-2500-2230":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35],["Square",[0,0,-98.425],[0,0,1.0],6.35],["Square",[0,0,-104.775],[0,0,1.0],6.35],["Square",[0,0,-111.125],[0,0,1.0],6.35],["Square",[0,0,-117.475],[0,0,1.0],6.35]],"VX-228-2500-261":[["Square",[0,0,60.325],[0,0,1.0],6.35],["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35]],"VX-228-2500-2231":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35],["Square",[0,0,-98.425],[0,0,1.0],6.35],["Square",[0,0,-104.775],[0,0,1.0],6.35],["Square",[0,0,-111.125],[0,0,1.0],6.35],["Square",[0,0,-117.475],[0,0,1.0],6.35],["Square",[0,0,-123.825],[0,0,1.0],6.35],["Square",[0,0,-130.175],[0,0,1.0],6.35]],"VX-228-2500-262":[["Square",[0,0,66.675],[0,0,1.0],6.35],["Square",[0,0,60.325],[0,0,1.0],6.35],["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35]],"VX-228-2500-2232":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35],["Square",[0,0,-98.425],[0,0,1.0],6.35],["Square",[0,0,-104.775],[0,0,1.0],6.35],["Square",[0,0,-111.125],[0,0,1.0],6.35],["Square",[0,0,-117.475],[0,0,1.0],6.35],["Square",[0,0,-123.825],[0,0,1.0],6.35],["Square",[0,0,-130.175],[0,0,1.0],6.35],["Square",[0,0,-136.525],[0,0,1.0],6.35],["Square",[0,0,-142.875],[0,0,1.0],6.35]],"VX-228-2500-263":[["Square",[0,0,73.025],[0,0,1.0],6.35],["Square",[0,0,66.675],[0,0,1.0],6.35],["Square",[0,0,60.325],[0,0,1.0],6.35],["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35]],"VX-228-2500-264":[["Square",[0,0,85.725],[0,0,1.0],6.35],["Square",[0,0,79.375],[0,0,1.0],6.35],["Square",[0,0,73.025],[0,0,1.0],6.35],["Square",[0,0,66.675],[0,0,1.0],6.35],["Square",[0,0,60.325],[0,0,1.0],6.35],["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35]],"VX-228-2500-265":[["Square",[0,0,98.425],[0,0,1.0],6.35],["Square",[0,0,92.075],[0,0,1.0],6.35],["Square",[0,0,85.725],[0,0,1.0],6.35],["Square",[0,0,79.375],[0,0,1.0],6.35],["Square",[0,0,73.025],[0,0,1.0],6.35],["Square",[0,0,66.675],[0,0,1.0],6.35],["Square",[0,0,60.325],[0,0,1.0],6.35],["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35],["Square",[0,0,-98.425],[0,0,1.0],6.35]],"VX-228-2500-266":[["Square",[0,0,111.125],[0,0,1.0],6.35],["Square",[0,0,104.775],[0,0,1.0],6.35],["Square",[0,0,98.425],[0,0,1.0],6.35],["Square",[0,0,92.075],[0,0,1.0],6.35],["Square",[0,0,85.725],[0,0,1.0],6.35],["Square",[0,0,79.375],[0,0,1.0],6.35],["Square",[0,0,73.025],[0,0,1.0],6.35],["Square",[0,0,66.675],[0,0,1.0],6.35],["Square",[0,0,60.325],[0,0,1.0],6.35],["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35],["Square",[0,0,-98.425],[0,0,1.0],6.35],["Square",[0,0,-104.775],[0,0,1.0],6.35],["Square",[0,0,-111.125],[0,0,1.0],6.35]],"VX-228-2500-2220":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35]],"VX-228-2500-267":[["Square",[0,0,123.825],[0,0,1.0],6.35],["Square",[0,0,117.475],[0,0,1.0],6.35],["Square",[0,0,111.125],[0,0,1.0],6.35],["Square",[0,0,104.775],[0,0,1.0],6.35],["Square",[0,0,98.425],[0,0,1.0],6.35],["Square",[0,0,92.075],[0,0,1.0],6.35],["Square",[0,0,85.725],[0,0,1.0],6.35],["Square",[0,0,79.375],[0,0,1.0],6.35],["Square",[0,0,73.025],[0,0,1.0],6.35],["Square",[0,0,66.675],[0,0,1.0],6.35],["Square",[0,0,60.325],[0,0,1.0],6.35],["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35],["Square",[0,0,-98.425],[0,0,1.0],6.35],["Square",[0,0,-104.775],[0,0,1.0],6.35],["Square",[0,0,-111.125],[0,0,1.0],6.35],["Square",[0,0,-117.475],[0,0,1.0],6.35],["Square",[0,0,-123.825],[0,0,1.0],6.35]],"VX-228-2500-268":[["Square",[0,0,136.525],[0,0,1.0],6.35],["Square",[0,0,130.175],[0,0,1.0],6.35],["Square",[0,0,123.825],[0,0,1.0],6.35],["Square",[0,0,117.475],[0,0,1.0],6.35],["Square",[0,0,111.125],[0,0,1.0],6.35],["Square",[0,0,104.775],[0,0,1.0],6.35],["Square",[0,0,98.425],[0,0,1.0],6.35],["Square",[0,0,92.075],[0,0,1.0],6.35],["Square",[0,0,85.725],[0,0,1.0],6.35],["Square",[0,0,79.375],[0,0,1.0],6.35],["Square",[0,0,73.025],[0,0,1.0],6.35],["Square",[0,0,66.675],[0,0,1.0],6.35],["Square",[0,0,60.325],[0,0,1.0],6.35],["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35],["Square",[0,0,-98.425],[0,0,1.0],6.35],["Square",[0,0,-104.775],[0,0,1.0],6.35],["Square",[0,0,-111.125],[0,0,1.0],6.35],["Square",[0,0,-117.475],[0,0,1.0],6.35],["Square",[0,0,-123.825],[0,0,1.0],6.35],["Square",[0,0,-130.175],[0,0,1.0],6.35],["Square",[0,0,-136.525],[0,0,1.0],6.35]],"VX-228-2500-269":[["Square",[0,0,149.225],[0,0,1.0],6.35],["Square",[0,0,142.875],[0,0,1.0],6.35],["Square",[0,0,136.525],[0,0,1.0],6.35],["Square",[0,0,130.175],[0,0,1.0],6.35],["Square",[0,0,123.825],[0,0,1.0],6.35],["Square",[0,0,117.475],[0,0,1.0],6.35],["Square",[0,0,111.125],[0,0,1.0],6.35],["Square",[0,0,104.775],[0,0,1.0],6.35],["Square",[0,0,98.425],[0,0,1.0],6.35],["Square",[0,0,92.075],[0,0,1.0],6.35],["Square",[0,0,85.725],[0,0,1.0],6.35],["Square",[0,0,79.375],[0,0,1.0],6.35],["Square",[0,0,73.025],[0,0,1.0],6.35],["Square",[0,0,66.675],[0,0,1.0],6.35],["Square",[0,0,60.325],[0,0,1.0],6.35],["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35],["Square",[0,0,-98.425],[0,0,1.0],6.35],["Square",[0,0,-104.775],[0,0,1.0],6.35],["Square",[0,0,-111.125],[0,0,1.0],6.35],["Square",[0,0,-117.475],[0,0,1.0],6.35],["Square",[0,0,-123.825],[0,0,1.0],6.35],["Square",[0,0,-130.175],[0,0,1.0],6.35],["Square",[0,0,-136.525],[0,0,1.0],6.35],["Square",[0,0,-142.875],[0,0,1.0],6.35],["Square",[0,0,-149.225],[0,0,1.0],6.35]],"VX-228-2500-080":[["Square",[0,0,8.636],[0,0,1.0],6.35],["Square",[0,0,2.286],[0,0,1.0],6.35],["Square",[0,0,-4.064],[0,0,1.0],6.35]],"VX-228-2500-2219":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35]],"VX-228-2500-074":[["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35]],"VX-228-2500-117":[["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35]],"VX-228-2500-081":[["Square",[0,0,14.986],[0,0,1.0],6.35],["Square",[0,0,8.636],[0,0,1.0],6.35],["Square",[0,0,2.286],[0,0,1.0],6.35],["Square",[0,0,-4.064],[0,0,1.0],6.35],["Square",[0,0,-10.414],[0,0,1.0],6.35]],"VX-228-2500-2221":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35]],"VX-228-2500-075":[["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35]],"VX-228-2500-119":[["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35]],"VX-228-2500-2224":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35]],"VX-228-2500-082":[["Square",[0,0,21.336],[0,0,1.0],6.35],["Square",[0,0,14.986],[0,0,1.0],6.35],["Square",[0,0,8.636],[0,0,1.0],6.35],["Square",[0,0,2.286],[0,0,1.0],6.35],["Square",[0,0,-4.064],[0,0,1.0],6.35],["Square",[0,0,-10.414],[0,0,1.0],6.35],["Square",[0,0,-16.764],[0,0,1.0],6.35]],"VX-228-2500-2223":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35]],"VX-228-2500-076":[["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35]],"VX-228-2500-120":[["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35]],"VX-228-2500-083":[["Square",[0,0,27.686],[0,0,1.0],6.35],["Square",[0,0,21.336],[0,0,1.0],6.35],["Square",[0,0,14.986],[0,0,1.0],6.35],["Square",[0,0,8.636],[0,0,1.0],6.35],["Square",[0,0,2.286],[0,0,1.0],6.35],["Square",[0,0,-4.064],[0,0,1.0],6.35],["Square",[0,0,-10.414],[0,0,1.0],6.35],["Square",[0,0,-16.764],[0,0,1.0],6.35],["Square",[0,0,-23.114],[0,0,1.0],6.35]],"VX-228-2500-2225":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35]],"VX-228-2500-077":[["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35]],"VX-228-2500-121":[["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35]],"VX-228-2500-2226":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35]],"VX-228-2500-122":[["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35]],"VX-228-2500-2227":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35]],"VX-228-2500-123":[["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35]],"VX-228-2500-2228":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35]],"VX-228-2500-124":[["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35]],"VX-228-2500-2229":[["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35],["Square",[0,0,-60.325],[0,0,1.0],6.35],["Square",[0,0,-66.675],[0,0,1.0],6.35],["Square",[0,0,-73.025],[0,0,1.0],6.35],["Square",[0,0,-79.375],[0,0,1.0],6.35],["Square",[0,0,-85.725],[0,0,1.0],6.35],["Square",[0,0,-92.075],[0,0,1.0],6.35],["Square",[0,0,-98.425],[0,0,1.0],6.35],["Square",[0,0,-104.775],[0,0,1.0],6.35]],"VX-228-2500-260":[["Square",[0,0,53.975],[0,0,1.0],6.35],["Square",[0,0,47.625],[0,0,1.0],6.35],["Square",[0,0,41.275],[0,0,1.0],6.35],["Square",[0,0,34.925],[0,0,1.0],6.35],["Square",[0,0,28.575],[0,0,1.0],6.35],["Square",[0,0,22.225],[0,0,1.0],6.35],["Square",[0,0,15.875],[0,0,1.0],6.35],["Square",[0,0,9.525],[0,0,1.0],6.35],["Square",[0,0,3.175],[0,0,1.0],6.35],["Square",[0,0,-3.175],[0,0,1.0],6.35],["Square",[0,0,-9.525],[0,0,1.0],6.35],["Square",[0,0,-15.875],[0,0,1.0],6.35],["Square",[0,0,-22.225],[0,0,1.0],6.35],["Square",[0,0,-28.575],[0,0,1.0],6.35],["Square",[0,0,-34.925],[0,0,1.0],6.35],["Square",[0,0,-41.275],[0,0,1.0],6.35],["Square",[0,0,-47.625],[0,0,1.0],6.35],["Square",[0,0,-53.975],[0,0,1.0],6.35]],"VX-228-2560":[["SquareHole",[-9.525,-2.875,0],[0,1.0,0],6,-14.12]],"VX-228-2500-143":[["SquareHole",[4.09056,6.26487,8.09528],[0,1.0,0],6.35]],"VX-228-2500-168":[["SquareHole",[-4.9145,2.86808,1.41999],[0,1.0,0],6.35]],"VX-228-2500-112":[["ShaftWasher",[0,0,0],[0,0,1.0],0.762]],"VX-228-2500-2268":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-9.525],[0,0,-1.0],6.35]],"VX-228-2500-2269":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-15.875],[0,0,-1.0],6.35]],"VX-228-2500-2271":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[0,0,-28.575],[0,0,-1.0],6.35]],"VX-228-2500-2288":[["Pin",[0,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-2295":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[-12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-2296":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[-12.7,0,3.175],[0,0,1.0],6.35]],"VX-228-2500-1473":[["Pin",[-31.75,-6.35,0],[0,-1.0,0],6.35],["Pin",[31.75,-6.35,0],[0,-1.0,0],6.35]],"VX-228-2500-320":[["Pin",[0,-6.375,6.35],[0,-1.0,0],6.35],["Pin",[0,-6.375,-6.35],[0,-1.0,0],6.35]],"VX-228-2500-321":[["Pin",[0,-6.375,-6.35],[0,-1.0,0],6.35],["Pin",[0,-6.375,6.35],[0,-1.0,0],6.35]],"VX-228-2500-194":[["PinHole",[12.7,0,0],[0,1.0,0],3.05],["PinHole",[0,0,12.7],[0,1.0,0],3.05],["PinHole",[0,0,-12.7],[0,1.0,0],3.05],["PinHole",[0,0,0],[0,1.0,0],3.05],["PinHole",[-6.35,0,6.35],[0,1.0,0],3.05],["PinHole",[-6.35,0,-6.35],[0,1.0,0],3.05],["PinHole",[6.35,0,-6.35],[0,1.0,0],3.05],["PinHole",[6.35,0,6.35],[0,1.0,0],3.05],["PinHole",[-12.7,0,0],[0,1.0,0],3.05],["VTurn194",[0,0,0],[0,1.0,0],0]],"VX-228-2500-195":[["PinHole",[25.4,-0.974,6.35],[0,1.0,0],3.05],["PinHole",[25.4,-0.974,-6.35],[0,1.0,0],3.05],["PinHole",[-6.35,-0.974,25.4],[0,1.0,0],3.05],["PinHole",[6.35,-0.974,25.4],[0,1.0,0],3.05],["PinHole",[-25.4,-0.974,-6.35],[0,1.0,0],3.05],["PinHole",[-25.4,-0.974,6.35],[0,1.0,0],3.05],["PinHole",[6.35,-0.974,-25.4],[0,1.0,0],3.05],["PinHole",[-6.35,-0.974,-25.4],[0,1.0,0],3.05],["VRing195",[0,0,0],[0,1.0,0],0]],"VX-228-2500-193":[["PinHole",[19.05,-0.974,6.35],[0,1.0,0],3.05],["PinHole",[19.05,-0.974,-6.35],[0,1.0,0],3.05],["PinHole",[-6.35,-0.974,19.05],[0,1.0,0],3.05],["PinHole",[6.35,-0.974,19.05],[0,1.0,0],3.05],["PinHole",[-19.05,-0.974,-6.35],[0,1.0,0],3.05],["PinHole",[-19.05,-0.974,6.35],[0,1.0,0],3.05],["PinHole",[6.35,-0.974,-19.05],[0,1.0,0],3.05],["PinHole",[-6.35,-0.974,-19.05],[0,1.0,0],3.05],["VRing193",[0,0,0],[0,1.0,0],0]],"VX-228-2500-196":[["PinHole",[-63.50045,0,1.525],[0,0,1.0],3.05],["PinHole",[-31.75022,54.993,1.525],[0,0,1.0],3.05],["PinHole",[31.75022,54.993,1.525],[0,0,1.0],3.05],["PinHole",[63.50045,0,1.525],[0,0,1.0],3.05],["PinHole",[31.75022,-54.993,1.525],[0,0,1.0],3.05],["PinHole",[-31.75022,-54.993,1.525],[0,0,1.0],3.05],["PinHole",[-57.15034,10.99872,1.525],[0,0,1.0],3.05],["PinHole",[-50.80034,21.99724,1.525],[0,0,1.0],3.05],["PinHole",[-44.45034,32.99576,1.525],[0,0,1.0],3.05],["PinHole",[-38.10034,43.99428,1.525],[0,0,1.0],3.05],["PinHole",[-38.10034,-43.99428,1.525],[0,0,1.0],3.05],["PinHole",[-44.45034,-32.99576,1.525],[0,0,1.0],3.05],["PinHole",[-50.80034,-21.99724,1.525],[0,0,1.0],3.05],["PinHole",[-57.15034,-10.99872,1.525],[0,0,1.0],3.05],["PinHole",[-50.80045,0,1.525],[0,0,1.0],3.05],["PinHole",[-38.10045,0,1.525],[0,0,1.0],3.05],["PinHole",[19.05,-54.993,1.525],[0,0,1.0],3.05],["PinHole",[6.35,-54.993,1.525],[0,0,1.0],3.05],["PinHole",[-6.35,-54.993,1.525],[0,0,1.0],3.05],["PinHole",[-19.05,-54.993,1.525],[0,0,1.0],3.05],["PinHole",[-25.40022,-43.99448,1.525],[0,0,1.0],3.05],["PinHole",[-19.05022,-32.99595,1.525],[0,0,1.0],3.05],["PinHole",[57.15034,-10.99872,1.525],[0,0,1.0],3.05],["PinHole",[50.80034,-21.99724,1.525],[0,0,1.0],3.05],["PinHole",[44.45034,-32.99576,1.525],[0,0,1.0],3.05],["PinHole",[38.10034,-43.99428,1.525],[0,0,1.0],3.05],["PinHole",[25.40022,-43.99448,1.525],[0,0,1.0],3.05],["PinHole",[19.05022,-32.99595,1.525],[0,0,1.0],3.05],["PinHole",[38.10034,43.99428,1.525],[0,0,1.0],3.05],["PinHole",[44.45034,32.99576,1.525],[0,0,1.0],3.05],["PinHole",[50.80034,21.99724,1.525],[0,0,1.0],3.05],["PinHole",[57.15034,10.99872,1.525],[0,0,1.0],3.05],["PinHole",[50.80045,0,1.525],[0,0,1.0],3.05],["PinHole",[38.10045,0,1.525],[0,0,1.0],3.05],["PinHole",[-19.05,54.993,1.525],[0,0,1.0],3.05],["PinHole",[-6.35,54.993,1.525],[0,0,1.0],3.05],["PinHole",[6.35,54.993,1.525],[0,0,1.0],3.05],["PinHole",[19.05,54.993,1.525],[0,0,1.0],3.05],["PinHole",[25.40022,43.99448,1.525],[0,0,1.0],3.05],["PinHole",[19.05022,32.99595,1.525],[0,0,1.0],3.05],["PinHole",[-25.40022,43.99448,1.525],[0,0,1.0],3.05],["PinHole",[-19.05022,32.99595,1.525],[0,0,1.0],3.05],["PinHole",[-12.7,44.45,1.525],[0,0,1.0],3.05],["PinHole",[-6.35,38.1,1.525],[0,0,1.0],3.05],["PinHole",[0,44.45,1.525],[0,0,1.0],3.05],["PinHole",[6.35,38.1,1.525],[0,0,1.0],3.05],["PinHole",[12.7,44.45,1.525],[0,0,1.0],3.05],["PinHole",[-44.84483,11.22648,1.525],[0,0,1.0],3.05],["PinHole",[-36.17057,13.55074,1.525],[0,0,1.0],3.05],["PinHole",[-38.49483,22.225,1.525],[0,0,1.0],3.05],["PinHole",[-29.82057,24.54926,1.525],[0,0,1.0],3.05],["PinHole",[-32.14483,33.22352,1.525],[0,0,1.0],3.05],["PinHole",[-32.14483,-33.22352,1.525],[0,0,1.0],3.05],["PinHole",[-29.82057,-24.54926,1.525],[0,0,1.0],3.05],["PinHole",[-38.49483,-22.225,1.525],[0,0,1.0],3.05],["PinHole",[-36.17057,-13.55074,1.525],[0,0,1.0],3.05],["PinHole",[-44.84483,-11.22648,1.525],[0,0,1.0],3.05],["PinHole",[12.7,-44.45,1.525],[0,0,1.0],3.05],["PinHole",[6.35,-38.1,1.525],[0,0,1.0],3.05],["PinHole",[0,-44.45,1.525],[0,0,1.0],3.05],["PinHole",[-6.35,-38.1,1.525],[0,0,1.0],3.05],["PinHole",[-12.7,-44.45,1.525],[0,0,1.0],3.05],["PinHole",[44.84483,-11.22648,1.525],[0,0,1.0],3.05],["PinHole",[36.17057,-13.55074,1.525],[0,0,1.0],3.05],["PinHole",[38.49483,-22.225,1.525],[0,0,1.0],3.05],["PinHole",[29.82057,-24.54926,1.525],[0,0,1.0],3.05],["PinHole",[32.14483,-33.22352,1.525],[0,0,1.0],3.05],["PinHole",[32.14483,33.22352,1.525],[0,0,1.0],3.05],["PinHole",[29.82057,24.54926,1.525],[0,0,1.0],3.05],["PinHole",[38.49483,22.225,1.525],[0,0,1.0],3.05],["PinHole",[36.17057,13.55074,1.525],[0,0,1.0],3.05],["PinHole",[44.84483,11.22648,1.525],[0,0,1.0],3.05]],"VX-228-2500-199":[["PinHole",[12.7,1.525,38.1],[0,1.0,0],3.05],["PinHole",[0,1.525,38.1],[0,1.0,0],3.05],["PinHole",[-12.7,1.525,38.1],[0,1.0,0],3.05],["PinHole",[-38.1,1.525,25.4],[0,1.0,0],3.05],["PinHole",[-31.75,1.525,31.75],[0,1.0,0],3.05],["PinHole",[-25.4,1.525,38.1],[0,1.0,0],3.05],["PinHole",[19.05,1.525,44.45],[0,1.0,0],3.05],["PinHole",[-19.05,1.525,44.45],[0,1.0,0],3.05],["PinHole",[6.35,1.525,44.45],[0,1.0,0],3.05],["PinHole",[-6.35,1.525,44.45],[0,1.0,0],3.05],["PinHole",[38.1,1.525,-12.7],[0,1.0,0],3.05],["PinHole",[38.1,1.525,0],[0,1.0,0],3.05],["PinHole",[38.1,1.525,12.7],[0,1.0,0],3.05],["PinHole",[25.4,1.525,38.1],[0,1.0,0],3.05],["PinHole",[31.75,1.525,31.75],[0,1.0,0],3.05],["PinHole",[38.1,1.525,25.4],[0,1.0,0],3.05],["PinHole",[44.45,1.525,-19.05],[0,1.0,0],3.05],["PinHole",[44.45,1.525,19.05],[0,1.0,0],3.05],["PinHole",[44.45,1.525,-6.35],[0,1.0,0],3.05],["PinHole",[44.45,1.525,6.35],[0,1.0,0],3.05],["PinHole",[-12.7,1.525,-38.1],[0,1.0,0],3.05],["PinHole",[0,1.525,-38.1],[0,1.0,0],3.05],["PinHole",[12.7,1.525,-38.1],[0,1.0,0],3.05],["PinHole",[38.1,1.525,-25.4],[0,1.0,0],3.05],["PinHole",[31.75,1.525,-31.75],[0,1.0,0],3.05],["PinHole",[25.4,1.525,-38.1],[0,1.0,0],3.05],["PinHole",[-19.05,1.525,-44.45],[0,1.0,0],3.05],["PinHole",[19.05,1.525,-44.45],[0,1.0,0],3.05],["PinHole",[-6.35,1.525,-44.45],[0,1.0,0],3.05],["PinHole",[6.35,1.525,-44.45],[0,1.0,0],3.05],["PinHole",[-38.1,1.525,12.7],[0,1.0,0],3.05],["PinHole",[-38.1,1.525,0],[0,1.0,0],3.05],["PinHole",[-38.1,1.525,-12.7],[0,1.0,0],3.05],["PinHole",[-25.4,1.525,-38.1],[0,1.0,0],3.05],["PinHole",[-31.75,1.525,-31.75],[0,1.0,0],3.05],["PinHole",[-38.1,1.525,-25.4],[0,1.0,0],3.05],["PinHole",[-44.45,1.525,19.05],[0,1.0,0],3.05],["PinHole",[-44.45,1.525,-19.05],[0,1.0,0],3.05],["PinHole",[-44.45,1.525,6.35],[0,1.0,0],3.05],["PinHole",[-44.45,1.525,-6.35],[0,1.0,0],3.05]],"VX-228-2500-2710":[["SheetHole",[69.85,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[69.85,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[57.15,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[57.15,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[44.45,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[44.45,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[31.75,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[31.75,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[19.05,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[19.05,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[6.35,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[6.35,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[-6.35,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[-6.35,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[-19.05,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[-19.05,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[-44.45,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[-44.45,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[-57.15,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[-57.15,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[-69.85,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[-69.85,0.127,-6.35],[0,1.0,0],0.254]],"VX-228-2500-2711":[["SheetHole",[31.75,0.127,19.05],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,19.05],[0,1.0,0],0.254],["SheetHole",[31.75,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[31.75,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[31.75,0.127,-19.05],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,-19.05],[0,1.0,0],0.254],["SheetHole",[31.75,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[31.75,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[19.05,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[19.05,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[6.35,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[6.35,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-6.35,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-6.35,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-19.05,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-19.05,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,-31.75],[0,1.0,0],0.254]],"VX-228-2500-2712":[["SheetHole",[69.85,0.127,19.05],[0,1.0,0],0.254],["SheetHole",[69.85,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[69.85,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[69.85,0.127,-19.05],[0,1.0,0],0.254],["SheetHole",[69.85,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[69.85,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[57.15,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[57.15,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[44.45,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[44.45,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[31.75,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[31.75,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[19.05,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-69.85,0.127,19.05],[0,1.0,0],0.254],["SheetHole",[19.05,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-69.85,0.127,6.35],[0,1.0,0],0.254],["SheetHole",[6.35,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-69.85,0.127,-6.35],[0,1.0,0],0.254],["SheetHole",[6.35,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-69.85,0.127,-19.05],[0,1.0,0],0.254],["SheetHole",[-6.35,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-6.35,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-19.05,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-19.05,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-31.75,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-44.45,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-44.45,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-57.15,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-57.15,0.127,-31.75],[0,1.0,0],0.254],["SheetHole",[-69.85,0.127,31.75],[0,1.0,0],0.254],["SheetHole",[-69.85,0.127,-31.75],[0,1.0,0],0.254]],"VX-228-2500-1664":[["Cup9",[-12.7,0,0],[0,1.0,0],0],["Cup9",[12.7,0,0],[0,1.0,0],0]],"VX-228-2500-1665":[["Cup9",[-19.05,0,0],[0,1.0,0],0],["Cup9",[19.05,0,0],[0,1.0,0],0]],"VX-228-2500-1689":[["Cup9",[-38.1,0,0],[0,1.0,0],0]],"VX-228-2500-1660":[["StudBall9",[0,0,0],[0,1.0,0],0]],"VX-228-2500-230":[["ChainA",[0,0,0],[1.0,0,0],0],["ChainB",[0,0,-6.35],[1.0,0,0],0]],"VX-228-2500-231":[["ChainA",[0,0,0],[1.0,0,0],0],["ChainB",[0,0,-6.35],[1.0,0,0],0]],"VX-228-2500-191":[["VTurn191",[0,0,0],[0,1.0,0],0]],"VX-228-2500-209":[["Tire44",[0,0,0],[0,0,1.0],0]],"VX-228-2500-212":[["Tire64",[0,0,0],[0,0,1.0],0]],"VX-228-2500-1951":[["Tire1950",[0,0,9.525],[0,0,1.0],0]],"VX-228-2500-1952":[["Tire1950",[0,0,9.525],[0,0,1.0],0]],"VX-228-2500-1957":[["Tire1950",[0,0,9.525],[0,0,1.0],0]],"VX-228-2500-1954":[["Tire1953",[0,0,9.525],[0,0,1.0],0]],"VX-228-2500-1955":[["Tire1953",[0,0,9.525],[0,0,1.0],0]],"VX-228-2500-1956":[["Tire1953",[0,0,9.525],[0,0,1.0],0]],"VX-228-2500-1958":[["Tire1953",[0,0,9.525],[0,0,1.0],0]],"VX-228-2500-1413":[["Wheel10",[0,0,0],[0,0,1.0],0]],"VX-228-2500-207":[["Tire10",[0,0,0],[0,0,1.0],0]],"VX-228-2500-1960":[["Tire1950",[-38.1,0,0],[0,0,1.0],0],["Tire1950",[38.1,0,0],[0,0,1.0],0]],"VX-228-2500-1961":[["Tire1950",[-63.5,0,0],[0,0,1.0],0],["Tire1950",[63.5,0,0],[0,0,1.0],0]],"VX-228-2500-1960-132":[["Tire1953",[-25.4,0,0],[0,0,1.0],0],["Tire1953",[25.4,0,0],[0,0,1.0],0]],"VX-228-2500-1961-134":[["Tire1953",[-50.8,0,0],[0,0,1.0],0],["Tire1953",[50.8,0,0],[0,0,1.0],0]],"VX-228-2540":[["IQBay",[-0.75,-1.15,0],[0,1.0,0],0],["IQPort",[45.5,4.7,-2.6],[0,1.0,0],0]],"VX-228-2604":[["IQPack",[0,0,0],[0,1.0,0],0]],"VX-228-2621":[["IQRadio",[0,0,0],[0,1.0,0],0]],"VX-228-2500-225":[["LockInner",[0,4.52,0],[0,1.0,0],0]],"VX-228-2500-226":[["LockOuter",[0,0,0],[0,0,1.0],0]],"VX-228-2500-243":[["Pin",[0,0,3.175],[0,0,1.0],6.35],["Pin",[38.1,21.99705,3.175],[0,0,1.0],6.35],["Pin",[38.1,-21.99705,3.175],[0,0,1.0],6.35],["Pin",[0,0,9.525],[0,0,1.0],6.35]],"BM-3071":[["ScrewHole",[0,0,0],[0,1.0,0],0.5]],"VX-228-2530":[],"BE-1008":[],"VX-228-2500-1225":[],"VX-228-2500-221":[],"VX-228-2500-222":[],"VX-228-2500-223":[],"VX-228-2500-224":[],"54821":[],"VX-228-2500-470":[],"VX-228-2500-468":[],"VX-228-2500-475":[],"VX-228-2500-474":[],"98568P02":[],"85544":[],"VX-228-2500-1394":[],"BP-3045":[],"85546":[],"22119":[]},{"VX-228-2500-062":{"0":["Pin",[0,0,3.175],[0,0,1.0],6.35],"1":["Pin",[0,0,-3.175],[0,0,1.0],6.35],"2":["Pin",[0,0,-9.525],[0,0,-1.0],6.35],"3":["Pin",[0,0,-15.875],[0,0,-1.0],6.35]},"VX-228-2500-089":{"0":["Pin",[0,0,3.175],[0,0,1.0],6.35],"1":["Pin",[0,0,-3.175],[0,0,1.0],6.35],"2":["Pin",[0,0,-9.525],[0,0,1.0],6.35],"3":["Pin",[0,0,-15.875],[0,0,-1.0],6.35],"4":["Pin",[0,0,-22.225],[0,0,-1.0],6.35],"5":["Pin",[0,0,-28.575],[0,0,-1.0],6.35]},"BM-3035":{"0":["Ball10",[0,0,0],[0,1.0,0],0]},"BP-3957":{"0":["Race10",[0,-1.08,0],[0,1.0,0],0]},"BP-8894":{"0":["Race25",[0,-12.6,0],[0,1.0,0],0]},"BP-8840":{"0":["Race25",[0,-12.6,0],[0,1.0,0],0]},"BP-7621":{"0":["Race22",[0,-13.4,0],[0,1.0,0],0]},"BM-3045":{"0":["Ball22",[0,0,0],[0,1.0,0],0]},"BP-9126":{"0":["Ball25",[0,0,0],[0,1.0,0],0]},"BP-7085":{"1":["Wheel65",[0,0,0],[1.0,0,0],10]},"BP-8893":{"0":["Wheel65",[0,0,0],[0,1.0,0],10]},"BP-8100":{"0":["Tire65",[0,0,0],[-1.0,0,0],10]},"BP-8919":{"0":["Tire70",[0,0,0],[1.0,0,0],10]},"BP-8000":{"0":["Wheel70",[0,0,0],[-1.0,0,0],10]},"BP-7694":{"0":["Wheel56",[0,0,0],[-1.0,0,0],14]},"BP-7120":{"0":["Tire56",[0,0,0],[-1.0,0,0],14]},"BP-8841":{"0":["Wheel50",[0,0,0],[-1.0,0,0],10]},"BP-8850":{"0":["Tire50",[0,0,0],[1.0,0,0],10]},"BP-3035":{"0":["Tire30",[0,0,0],[-1.0,0,0],2.45]},"BP-7095":{"1":["Wheel30",[0,0,0],[-1.0,0,0],2.45]},"BP-7618":{"0":["TurnBS",[0,2.5,0],[0,-1.0,0],38095]},"BP-7619":{"0":["TurnTS",[0,0,0],[0,1.0,0],38095]},"BP-7666":{"0":["TurnTL",[0,0,0],[0,1.0,0],38330]},"BP-7667":{"0":["TurnBL",[0,0,0],[0,1.0,0],38330]},"BP-6926":{"0":["ScrewHole",[0,0,0],[0,1.0,0],1.6],"1":["ScrewHole",[0,0,10.0],[0,1.0,0],1.6],"2":["ScrewHole",[0,0,20.0],[0,1.0,0],1.6],"3":["ScrewHole",[7.07107,0,-7.07107],[0,1.0,0],1.6],"4":["ScrewHole",[14.14214,0,-14.14214],[0,1.0,0],1.6],"5":["ScrewHole",[24.14214,0,-14.14214],[0,1.0,0],1.6],"6":["ScrewHole",[34.14214,0,-14.14214],[0,1.0,0],1.6]}}]);

const faceColors={"VX-228-2560":["54585a",[[5600,924,"898d8d"],[6524,216,"76232f"],[7928,386,"898d8d"]]],"VX-228-2540":["54585a",[[11848,4632,"898d8d"]]],"VX-228-2500-2234":["ffffff",[[1032,544,"d22630"]]],"VX-228-2500-094":["00b2b9",[]],"VX-228-2500-2236":["ffffff",[[1032,544,"d22630"]]],"VX-228-2500-2238":["ffffff",[[1032,544,"d22630"]]],"VX-228-2621":["54585a",[]],"VX-228-2677":["c0c0c0",[]],"VX-228-3012":["bfbfbf",[[0,386,"898d8d"]]],"VX-228-2530":["545858",[[650,82,"282828"],[756,830,"282828"],[7917,82,"282828"],[8023,830,"282828"],[9868,1753,"282828"],[14797,1882,"898d8d"],[17875,2,"cad1ee"],[55520,3279,"282828"],[58803,83,"282828"],[58898,135,"282828"],[59070,3245,"282828"],[62319,82,"282828"],[62413,1930,"282828"],[64414,912,"282828"],[65399,912,"282828"],[67273,2,"cad1ee"],[67281,29,"cad1ee"],[67411,59,"cad1ee"],[67478,12,"cad1ee"],[67502,13,"cad1ee"],[67527,72,"282828"],[67599,310,"78ff00"],[67909,72,"282828"],[67981,310,"78ff00"],[68291,679,"282828"],[68970,20,"cad1ee"],[69043,77,"cad1ee"],[69302,448,"78ff00"],[69750,371,"282828"],[82538,1472,"898d8d"],[91394,1087,"282828"],[92493,116,"282828"],[92613,2299,"282828"],[98957,1069,"282828"],[100038,2432,"282828"],[103629,3,"cad1ee"],[103700,64,"cad1ee"],[103832,64,"cad1ee"],[103930,32,"cad1ee"],[103996,35,"cad1ee"],[104035,4,"cad1ee"],[104041,3,"cad1ee"],[109374,2,"cad1ee"],[109540,1,"cad1ee"],[109545,9,"cad1ee"],[109557,12,"cad1ee"],[109597,16,"cad1ee"],[109619,5,"cad1ee"],[109626,3,"cad1ee"],[109660,69,"cad1ee"],[110022,41,"cad1ee"],[110069,43,"cad1ee"],[110372,39,"cad1ee"],[110416,11,"cad1ee"],[110442,5,"cad1ee"],[110450,5,"cad1ee"],[110460,3,"cad1ee"],[110465,18,"cad1ee"],[110517,2,"cad1ee"],[110545,13,"cad1ee"],[110570,13,"cad1ee"],[110599,4,"cad1ee"],[110625,2,"cad1ee"],[110653,13,"cad1ee"],[110678,13,"cad1ee"],[110707,15,"cad1ee"],[110837,10,"cad1ee"],[110891,15,"cad1ee"],[110936,12,"cad1ee"],[110967,16,"cad1ee"],[111009,2,"cad1ee"],[111033,37,"cad1ee"],[111086,14,"cad1ee"],[111287,6,"cad1ee"],[111586,26,"cad1ee"],[112036,38,"cad1ee"],[112242,16,"cad1ee"],[112409,43,"cad1ee"],[112559,4,"cad1ee"],[112632,2,"cad1ee"],[112636,3,"cad1ee"],[112651,9,"cad1ee"],[112663,2,"cad1ee"],[112674,4,"cad1ee"],[112681,2,"cad1ee"],[112692,4,"cad1ee"],[112699,2,"cad1ee"],[112710,2,"cad1ee"],[112716,6,"cad1ee"],[112726,2,"cad1ee"],[112738,6,"cad1ee"],[112750,2,"cad1ee"],[112768,2,"cad1ee"],[112774,2,"cad1ee"],[112778,6,"cad1ee"],[112830,1,"cad1ee"],[112859,2,"cad1ee"],[112940,4,"cad1ee"],[113077,4,"cad1ee"],[113083,2,"cad1ee"],[113087,8,"cad1ee"],[113109,2,"cad1ee"],[113159,19,"cad1ee"],[113255,19,"cad1ee"],[113359,19,"cad1ee"],[113501,19,"cad1ee"],[113597,19,"cad1ee"],[113701,19,"cad1ee"],[113805,2,"cad1ee"],[114259,68,"cad1ee"]]],"VX-228-7106":["54585a",[[3584,222,"0077c8"],[3806,226,"898d8d"],[4032,44,"25282a"]]],"VX-228-3011":["bfbfbf",[[4684,386,"898d8d"]]],"VX-228-3014":["bfbfbf",[[2656,386,"898d8d"]]],"VX-228-7082":["54585a",[[4240,222,"0077c8"]]],"VX-228-2604":["54585a",[]],"VX-228-3010":["bfbfbf",[[2620,386,"898d8d"]]],"VX-228-2500-2260":["d22630",[]],"VX-228-2500-2261":["97d700",[]],"VX-228-2500-2268":["ffcd00",[]],"VX-228-2500-2258":["e10098",[]],"VX-228-2500-250":["0077c8",[]],"VX-228-2500-448":["af9b87",[[0,132,"25282a"],[1676,816,"25282a"]]],"VX-228-2500-430":["af9b87",[[0,132,"25282a"],[1676,816,"25282a"]]],"VX-228-2500-2269":["004c97",[]],"VX-228-2500-2288":["d22630",[]],"VX-228-2500-141":["e10098",[]],"VX-228-2500-436":["af9b87",[[772,132,"25282a"],[1676,816,"25282a"]]],"VX-228-2500-1960":["ffffff",[]],"VX-228-2500-1960-132":["25282a",[]],"VX-228-2500-1961":["ffffff",[]],"VX-228-2500-1961-134":["25282a",[]],"VX-228-2500-251":["0077c8",[]],"VX-228-2500-227":["0077c8",[]],"VX-228-2500-438":["25282a",[[132,772,"af9b87"]]],"VX-228-2500-1560":["898d8d",[[0,2052,"25282a"]]],"VX-228-2500-2271":["ff671f",[]],"VX-228-2500-2295":["ffcd00",[]],"VX-228-2500-2296":["004c97",[]],"VX-228-2500-2710":["ffffff",[]],"VX-228-2500-140":["25282a",[]],"VX-228-2500-252":["0077c7",[]],"VX-228-2500-253":["0077c8",[]],"VX-228-2500-1383":["cad1ee",[]],"VX-228-2500-254":["0077c8",[]],"VX-228-2500-1934":["cad1ee",[]],"VX-228-2500-1402":["cad1ee",[]],"VX-228-2500-2712":["ffffff",[]],"VX-228-2500-2711":["ffffff",[]],"VX-228-2500-1700":["cad1ee",[]],"VX-228-2500-320":["af9b87",[[0,4532,"d9d9d6"],[15772,2744,"d9d9d6"]]],"VX-228-2500-321":["af9b87",[[7168,6100,"d9d9d6"]]],"VX-228-2500-225":["25282a",[]],"VX-228-2500-241":["cad1ee",[]],"VX-228-2500-226":["25282a",[]],"VX-228-2500-216":["cad1ee",[]],"VX-228-2500-243":["898d8d",[]],"VX-228-2500-240":["cad1ee",[]],"VX-228-2500-239":["cad1ee",[]],"VX-228-2500-1394":["cad1ee",[]],"VX-228-2500-242":["cad1ee",[]],"VX-228-2500-168":["cad1ee",[]]};
for(let k of Object.keys(RF.kits))if(/^setlebo5\.0-[1-4]$/.test(k))delete RF.kits[k];
const vexNames={get '292d33'(){return rfT("engine.08eff6cf7")},get '54585a'(){return rfT("engine.b8ce4c325")},get '898d8d'(){return rfT("engine.366969341")},get 'a0a5a9'(){return rfT("engine.bf508add8")},get 'd9d9d6'(){return rfT("engine.bf508add8")},get 'af9b87'(){return rfT("engine.17c38b1a5")},get 'c91a09'(){return rfT("engine.8717c2ffa")},get '0055b7'(){return rfT("engine.398bc3d0f")},get 'f2cd37'(){return rfT("engine.9377245a5")},get 'ffffff'(){return rfT("engine.2818a16c6")},get '6c6e68'(){return rfT("engine.b5f09b443")},get 'e4e6e5'(){return rfT("engine.2818a16c6")},get 'b8bdc1'(){return rfT("engine.d6db073e1")},get '359b63'(){return rfT("engine.f2f31df2c")},get 'f18820'(){return rfT("engine.676674457")},get '76232f'(){return rfT("engine.2cc07fa08")}};
RF.colors.l['151']='e4e6e5';
Object.assign(faceColors,{"VX-228-3530":["0055c5",[[880,396,"f7f8f6"]]],"VX-228-2621":["787f85",[]],"VX-228-6480":["54585a",[[35199,900,"898d8d"],[36099,471,"0075c8"],[36570,472,"d9d9d6"],[37042,432,"33383e"],[37474,449,"f7f8f6"]]],"VX-228-7045":["54585a",[[10991,458,"0075c8"],[11449,481,"d9d9d6"],[11930,1376,"009e38"]]],"VX-228-2560":["54585a",[[8570,1058,"898d8d"],[9628,244,"222225"],[9872,233,"0075c8"],[10105,192,"33383e"]]],"VX-228-2540":["b8bdc2",[[16928,2558,"777d83"],[19486,664,"315946"],[20150,318,"373b41"],[20468,1148,"1a1d21"],[21616,184,"30363b"],[21800,38,"aebda3"],[21838,4632,"747d85"],[26470,3396,"pack"],[29866,1048,"radio"],[30914,547,"f7f8f6"],[31461,2,"92db88"]]]});
RF.colors.v=Object.fromEntries([...new Set(Object.keys(vexNames).concat(Object.values(faceColors).map(x=>x[0])))].map(c=>['#'+c,c]));
function vexMesh(g,geo,d){
 const entry=faceColors[d.id],ix=geo.index.array;
 const add=(part,c,tint)=>{const mat=new T.MeshStandardMaterial({color:'#'+c,roughness:.65,side:T.DoubleSide});
  mat.userData.tint=tint;g.add(new T.Mesh(part,mat))};
 if(!entry?.[1].length)return add(geo,(d.default||'#54585a').slice(1),true);
 const [base,colors]=entry,sets=new Map([[base,[]]]);
 const runs=colors;
 let off=0;
 function fill(to,c){if(!sets.has(c))sets.set(c,[]);const a=sets.get(c);while(off<to*3)a.push(ix[off++])}
 for(let [start,len,c] of runs){fill(start,base);fill(start+len,c)}
 fill(ix.length/3,base);
 for(let [c,ids] of sets)if(ids.length){
  // Compact buffers keep bounds and STEP indices local to this colour.
  let verts=[],norms=[],local=[],lookup=new Map();
  for(let id of ids){
   if(!lookup.has(id)){lookup.set(id,lookup.size);for(let z=0;z<3;z++){verts.push(geo.attributes.position.array[id*3+z]);norms.push(geo.attributes.normal.array[id*3+z])}}
   local.push(lookup.get(id))
  }
  let part=new T.BufferGeometry();part.setAttribute('position',new T.Float32BufferAttribute(verts,3));part.setAttribute('normal',new T.Float32BufferAttribute(norms,3));part.setIndex(local);
  const component=['pack','radio'].includes(c);add(part,component?'868b91':c,c===base);
  if(component)g.children.at(-1).userData.builtIn=c
 }
 geo.dispose()
}


// All dimensions for printing are in millimetres. Angles are in degrees.
const sheetSizes={A5:[148,210],A4:[210,297],A3:[297,420],Letter:[215.9,279.4]};
const layouts={'1':[1,1],'2r':[1,2],'2c':[2,1],'3r':[1,3],'3c':[3,1],'4':[2,2],'6r':[2,3],'6c':[3,2]};
const paperFonts=['Arial','Calibri','Verdana','Georgia','Times New Roman','Tahoma','Trebuchet MS','Courier New'];
const printDefaults={
 fill:true,paper:'#ffffff',frame:false,line:'#1d2024',weight:.4,radius:0,cols:true,rows:true,rule:'#171717',ruleWidth:.75,gx:3,gy:3,
 number:true,parts:true,highlight:true,glow:'#ed2024',thick:2,preview:false,callout:false,multiplier:true,quantity:1,separator:true,arrowType:'→',arrowColor:'#313131',arrowWidth:1,
 partScale:100,countPlace:'низ',countX:0,countY:0,lengthLabel:true,colorNames:true,includeScale:false,
 zoom:100,rx:0,ry:0,rz:0,camera:'auto',az:-35,el:30,roll:0
};
for(let [prefix,bg] of Object.entries({parts:'#dbf1ff',unit:'#fff3d4',call:'#fff3d4',size:'#ffffff',colors:'#ffffff'}))
 Object.assign(printDefaults,{[prefix+'Fill']:true,[prefix+'Bg']:bg,[prefix+'Border']:true,[prefix+'Ink']:'#252626',[prefix+'Width']:.45,[prefix+'Radius']:0,[prefix+'X']:1.5,[prefix+'Y']:1.5});
for(let [p,size] of Object.entries({num:14,count:3.6,unit:6,call:6,size:4.5,colors:3.5,note:5}))
 Object.assign(printDefaults,{[p+'Font']:'Arial',[p+'Color']:'#12161b',[p+'Size']:size,[p+'Bold']:['num','unit','call'].includes(p)});
for(let p of ['num','parts','unit','call','colors','size'])for(let k of ['Top','Right','Bottom','Left'])printDefaults[p+k]=p==='num'?1.5:2;
const sheetKeys=['fill','paper','frame','line','weight','radius','cols','rows','rule','ruleWidth','gx','gy','includeScale'];
const viewKeys=['rx','ry','rz','camera','zoom','az','el','roll'];
const paintOptions={camera:['auto','iso','top','front','side','left','back','bottom','custom'],arrowType:['→','➜','—','нет'],countPlace:['низ','верх','слева','справа']};
const isSheetKey=k=>sheetKeys.includes(k);
function paperLimits(k){
 if(['az','el','roll','rx','ry','rz'].includes(k))return [-360,360];
 if(['countX','countY'].includes(k))return [-15,15];
 if(k==='zoom')return [10,300];if(k==='partScale')return [25,180];
 if(k==='quantity')return [1,999];
 if(/Size$/.test(k))return [1,30];if(k==='thick')return [1,8];
 if(k==='arrowWidth'||/Width$|^weight$/.test(k))return [.1,4];
 return [0,24]
}
function cleanPaperStyle(s){
 const out={};for(const [k,v] of Object.entries(printDefaults)){
  const x=s?.[k];if(x==null)continue;
  if(typeof v==='number'&&Number.isFinite(+x))out[k]=clamp(+x,...paperLimits(k));
  if(typeof v==='boolean'&&typeof x==='boolean')out[k]=x;
  if(typeof v==='string'&&(k.endsWith('Font')?paperFonts.includes(x):paintOptions[k]?paintOptions[k].includes(x):typeof x==='string'&&/^#[a-f0-9]{6}$/i.test(x)))out[k]=x
 }return out
}
function stepValues(st){
 return Object.fromEntries(Object.entries(st||{}).filter(([k])=>!isSheetKey(k)&&Object.hasOwn(printDefaults,k)))
}
function restoreOffsets(raw){
 const out={};
 for(const k of ['model','unit','number','parts','photo','text','arrow','flip','size','colors','stock']){
  const v=raw?.[k];if(Array.isArray(v)&&v.length===2&&v.every(Number.isFinite))out[k]=v.map(x=>clamp(x,-100,100))
 }
 return out
}
function normalizePaper(m,orig){
 const p=m.page,x=orig.page||{};
 p.size=Object.hasOwn(sheetSizes,x.size)?x.size:'A4';p.margin=Number.isFinite(+x.margin)?clamp(+x.margin,0,40):10;
 p.flow=Object.hasOwn(layouts,x.flow)?x.flow:({1:'1',2:'2r',3:'3r',4:'4',6:'6r'})[p.layout]||'1';
 p.style=cleanPaperStyle(x.style);p.sheets={};p.profile=String(x.profile||'Стандартный').slice(0,40);
 for(let [k,v] of Object.entries(x.sheets||{}).slice(0,3200)){
  if(!/^(s|b|e)\d{1,5}(-\d{1,4})?$/.test(k)||!v)continue;
  const r={style:cleanPaperStyle(v.style),locked:!!v.locked};if(Object.hasOwn(layouts,v.layout))r.layout=v.layout;
  if(v.follow)r.follow=true;
  if(r.locked&&Number.isInteger(v.span))r.span=clamp(v.span,1,6);
  if(v.freeText)r.freeText=String(v.freeText).slice(0,2000);
  if(typeof v.photo==='string'&&v.photo.length<2500000&&/^data:image\/(?:png|jpeg|webp);base64,[A-Za-z0-9+/=]+$/.test(v.photo))r.photo=v.photo;
  for(let f of ['text','photo'])if(Array.isArray(v.pos?.[f])&&v.pos[f].length===2&&v.pos[f].every(Number.isFinite))(r.pos??={})[f]=v.pos[f].map(a=>clamp(a,-100,100));
  p.sheets[k]=r
 }
 const keys=counts(m).map(stepTileKey);
 restoredAngles(p,keys,x.tileAngles);
 for(let [i,t] of m.steps.entries()){
  let st=orig.steps[i];if(st.locked)t.locked=true;
  if(st.pinnedPose){
   t.pinnedPose=stepValues(cleanPaperStyle(st.pinnedPose));
   if(st.pinnedLayout){
    t.pinnedLayout={pos:restoreOffsets(st.pinnedLayout.pos)};
    restoredAngles(t.pinnedLayout,keys,st.pinnedLayout.tileAngles)
   }
  }
  restoredAngles(t,keys,st.tileAngles);
  t.sty=cleanPaperStyle(st.sty);
  if(st.ownView===true||st.ownView==null&&i>0&&viewKeys.some(k=>k!=='zoom'&&Object.hasOwn(t.sty,k)))t.ownView=true;t.freeText=String(st.freeText||'').slice(0,2000);
  t.extras={};for(let k of ['flip','size','colors','stock'])if(st.extras?.[k])t.extras[k]=true;
  t.pos=restoreOffsets(st.pos);
  if(t.arrow&&!t.pos.arrow)t.pos.arrow=[t.ax-50,t.ay-50];
  if(typeof st.ruler==='string'&&meta(st.ruler))t.ruler=st.ruler
 }
}


// A run of assembly steps belongs to one node. The next ordinary step installs
// all preceding completed nodes. Coordinates and stock always use the real parts.
function nodePlan(m){
 const at=[],mounts=[],nodes=new Map();let pending=[],current;
 for(let [i,t] of m.steps.entries()){
  if(t.nodeId){
   if(current?.id!==t.nodeId){
    current={id:t.nodeId,name:fieldText(t,'nodeName')||rfT("engine.564eba152"),first:i,last:i,mount:-1};
    nodes.set(current.id,current);pending.push(current)
   }
   current.last=i;at[i]=current
  }else{
   if(pending.length){mounts[i]=pending;for(const n of pending)n.mount=i}
   pending=[];current=null
  }
 }
 return {at,mounts,nodes}
}
function assemblyItems(m,i,plan=nodePlan(m)){
 const part=plan.at[i],rows=[];
 for(const a of m.items){
  if(a.s>i)continue;
  const n=plan.at[a.s];
  if(part){if(n===part)rows.push(a)}
  else if(!n)rows.push(a);
  else if(n.mount===i)rows.push({...a,s:i});
  else if(n.mount<i)rows.push(a)
 }
 return rows
}
function nodeLabel(m,i,plan=nodePlan(m)){
 const n=plan.at[i];
 return n?n.name+' · '+(i-n.first+1)+'/'+(n.last-n.first+1):''
}
function installLabel(nodes){return nodes?.length?(rfT("engine.ce88d35b1")+" ")+nodes.map(n=>'«'+n.name+'»').join(', '):''}
function cleanNodeSteps(m,src){
 const seen=new Set();let n=null;
 for(const [i,t] of m.steps.entries()){
  const x=src.steps[i],id=x.nodeId;
  if(typeof id!=='string'||!/^[\w-]{1,90}$/.test(id)){n=null;continue}
  if(n?.nodeId!==id){
   if(seen.has(id))throw Error(rfT("engine.0b0e29f31"));
   seen.add(id);n={nodeId:id,nodeName:String(x.nodeName||rfT("engine.564eba152")).trim().slice(0,80)||rfT("engine.564eba152")}
  }
  Object.assign(t,n)
 }
 if(m.steps.at(-1)?.nodeId)throw Error(rfT("engine.a5f858a42"))
}
// Retain the identity of steps, parts and page records while reordering the tree.
function mapSteps(m,next,assigned=new Map(),anchors=new Map()){
 if(!next.length||next.length>1000)throw Error(rfT("engine.5cfa45263"));
 const old=m.steps,idx=new Map(next.map((v,i)=>[v,i]));
 for(const a of [...m.items,...(m.deferredCables||[]),...(m.wires||[])]){
  const step=old[a.s],k=idx.get(assigned.get(a)||step)??idx.get(anchors.get(step));
  if(k==null&&m.items.includes(a))throw Error(rfT("engine.b03fc61a7"));
  a.s=k??0
 }
 const sheets=m.page.sheets;
 if(sheets){
  const dst={};
  for(const [key,x] of Object.entries(sheets)){
   const r=/^([se])(\d+)(.*)$/.exec(key);
   if(!r){dst[key]=x;continue}
   const t=old[+r[2]],j=idx.get(r[1]==='s'&&anchors.has(t)?anchors.get(t):t);
   if(j!=null)dst[r[1]+j+r[3]]=x
  }
  m.page.sheets=dst
 }
 m.steps=next
}
function nodeStep(n){return {...makeStep(),nodeId:n.id,nodeName:n.name}}
function buildNode(m,items,name){
 if(!items.length||items.some(a=>m.steps[a.s].nodeId))throw Error(rfT("engine.75b782b8a"));
 const plan=nodePlan(m),n={id:uid(),name:name.trim().slice(0,80)||rfT("engine.564eba152")},picked=new Set(items);
 const steps=[...new Set(items.map(a=>a.s))].sort((a,b)=>a-b),mount=steps.at(-1),target=m.steps[mount];
 const groups=new Map(),assigned=new Map(),anchors=new Map(),omit=new Set();
 // Preserve existing construction order. For a single step, keep identical pieces together.
 for(const i of steps){
  const old=m.steps[i],rows=items.filter(a=>a.s===i);
  const reusable=i!==mount&&!plan.mounts[i]&&!m.items.some(a=>a.s===i&&!picked.has(a));
  for(const a of rows){
   const key=steps.length===1?a.id+'|'+a.c:i;
   if(!groups.has(key)){
    const t=reusable?Object.assign(old,{nodeId:n.id,nodeName:n.name}):nodeStep(n);
    groups.set(key,t);if(reusable)omit.add(old)
   }
   assigned.set(a,groups.get(key))
  }
 }
 if(!plan.mounts[mount]&&!m.items.some(a=>a.s===mount&&!picked.has(a))){
  const last=[...groups.values()].at(-1);
  last.name=target.name;target.name='';
  if(steps.length>1&&target.view)last.view=clone(target.view)
 }
 const next=m.steps.filter(t=>!omit.has(t)),before=next.indexOf(target);
 next.splice(before,0,...groups.values());
 if(!plan.mounts[mount])anchors.set(target,groups.values().next().value);
 mapSteps(m,next,assigned,anchors);
 return nodePlan(m).nodes.get(n.id)
}
function releaseNode(m,id){
 const plan=nodePlan(m),n=plan.nodes.get(id);if(!n)return;
 const target=m.steps[n.mount],assigned=new Map(),anchors=new Map();
 for(const a of m.items)if(plan.at[a.s]===n)assigned.set(a,target);
 if(!target.name&&!m.items.some(a=>a.s===n.mount))target.name=m.steps[n.last].name;
 anchors.set(m.steps[n.first],target);
 mapSteps(m,m.steps.filter(t=>t.nodeId!==id),assigned,anchors);
 return m.steps.indexOf(target)
}
function stepTileKey(r){return r.id+'|'+r.c}
function restoredAngles(out,keys,from){
 if(!from||typeof from!=='object')return;
 for(const key of keys){
  const values=from[key];
  if(v3(values,2)) (out.tileAngles??={})[key]=values.map(v=>round(v%360,3))
 }
}

// Wire routes are separate from mechanical joints. Sockets and bends on a
// surface use part-local coordinates. Free bends are stored in world space.
const leadTypes={200:'55804',350:'55805',500:'55806'};

const pneumatic={
 '74981-F1':[[[0,4,10.4],[0,0,1]],[[0,24,10.4],[0,0,1]]],
 '47224C01-F1':[[[0,0,14.4],[0,0,1]],[[0,38.4,14.4],[0,0,1]]],
 '74982-F1':[[[0,4,10.4],[0,0,1]]],'2797C01-F1':[[[0,0,14.4],[0,0,1]]],
 '47223A-F1':[[[9.6,-4.4,12],[1,0,0]],[[9.6,0,9.6],[1,0,0]],[[9.6,4.4,12],[1,0,0]]],
 '4697B':[[[0,0,-8],[0,0,-1]],[[0,-8,0],[0,-1,0]],[[0,0,8],[0,0,1]]],
 '75974':[[[-29.33,-12.53,0],[-.7071,-.7071,0]],[[29.33,-12.53,0],[.7071,-.7071,0]]]
};
const wedo1=['63521','63522','63523','58120'],wedo2=['19071C01','21980','20841','20844'];
function wireColor(a){return ({air:'#5486ab',spike:'#f5f5f2',wedo2:'#e5e6e5',wedo1:'#999999',z:'#90949a'})[wireFamily(a)]||'#242830'}
function wireFamily(a){
 if(pneumatic[a?.id])return 'air';
 if(wedo1.includes(a?.id))return 'wedo1';
 if(wedo2.includes(a?.id))return 'wedo2';
 const d=meta(a?.id);
 if(!d)return '';
 if(d.b==='v'||d.b==='z')return d.b;
 return d.spike||a.id==='BB1142C01'?'spike':'mind'
}
// ZMROBO electronics have a single home in the palette. The parent category
// stays intact for kit and robot lookups. Keep variants of each family together.
const zmGroups=['Контроллеры','Моторы','Датчики','Прочее'];
const zmFamilies=[
 [[5148],[5166],[5147],[5161],[5168],[5158],[5171]],
 [[3570],[3571],[3569,3588],[3582,3579,9523,3581],[9529,9528,9520]],
 [[2626,2632],[1624,1601,2257],[1149,1157],[2260],[1416,1146,1152,1165,1148,1158],[1147,1153,1133],[1756,1743,1759],[6311,6313,6317],[1245,6208],[1531],[1322],[2222,2209,2218],[1154,9255],[2701,2705]],
 [[1008],[9262,9225,9254],[1534,1536,1537,1553],[2116],[3720],[7788,8904]]
];
const zmIndex=new Map();
zmFamilies.forEach((types,k)=>types.forEach((ids,i)=>ids.forEach((id,j)=>zmIndex.set(id,{group:zmGroups[k],i,j}))));
const zmInfo=d=>d?.b==='z'&&d.cat==='Электроника'?zmIndex.get(+d.id.slice(3)):null;
const zmType=d=>zmInfo(d)?.group;
function wireHub(a){return ['19071C01','63521'].includes(a?.id)||!!ctrlById[a?.id]||zmType(meta(a?.id))===zmGroups[0]}
// Socket centres in part-local mm, normals point towards the emerging wire.
// Each bank follows the jack spacing on that housing, not the construction grid.
const zmJacks=new Map();
function zmBank(id,output,first,centres,centreY,edge,side=false){
 const normal=side?[Math.sign(edge),0,0]:[0,0,Math.sign(edge)];
 if(!zmJacks.has(id))zmJacks.set(id,[]);
 centres.forEach((x,i)=>zmJacks.get(id).push([(output?'M':'P')+(first+i),side?[edge,centreY,x]:[x,centreY,edge],normal]))
}
function zmSides(id,edge,y,motors,inputs,back){
 // The two ports at the display end of each side complete the sensor bank.
 for(const sign of [1,-1]){
  const offset=sign===1?0:motors.length;
  zmBank(id,true,offset+1,motors,y,sign*edge,true);
  for(const [j,z] of inputs.entries())zmBank(id,false,(sign===1?5:6)+2*j,[z],y,sign*edge,true)
 }
 zmBank(id,false,1,back,y,55)
}
zmSides(5148,35.09,5.65,[-18.98,-7.88],[7.88,18.98],[19.21,8.11,-8.08,-19.18]);
zmSides(5166,35.05,3.85,[-31.68,-20.58,-9.48,1.62],[22.62,33.72],[16.63,5.53,-5.57,-16.67]);
zmBank(5147,true,1,[18.01,7.01,-3.99,-14.99],-3.21,-35);
zmBank(5147,false,1,[24.31,13.31,2.31,-8.69,-23.99],-3.21,35);
zmBank(5158,true,1,[-23.99,-12.99],-.31,35);
zmBank(5158,false,1,[1.81,12.81,23.81],-.31,35);
zmBank(5161,true,1,[-5.4,5.6,16.6],-1.9,-35);
zmBank(5161,false,1,[-16.6,-5.6,5.4,16.4],-1.9,35);
zmBank(5168,false,1,[-4.6,6.4,17.4],4.6,-45);
for(const s of [-1,1]){
 zmBank(5171,true,s<0?1:4,[-24.4,-10.2,4],.22,s*34.8,true);
 zmBank(5171,false,s<0?1:3,[16.2,26.4],.22,s*34.8,true)
}
zmBank(5171,false,5,[-15.75,-5.25,5.25,15.75],.22,39.8);
zmBank(3720,true,1,[-5.69,5.69],-5.2,-42);
const zmSmall=new Set([5171,1133,1553,1601,2632,2705,9225,2218,1148,1149,1157,1165,1756,1759,6317,2116,3588,9529,3579,3581,9528,3569]);
function zmEnd(ids,p,normal,slot='S'){
 for(const id of ids){
  if(!zmJacks.has(id))zmJacks.set(id,[]);
  zmJacks.get(id).push([slot,p,normal])
 }
}
zmEnd([1146,1147,1158,1245,1531,1536,1624,2626],[0,16.51,15.03],[0,0,1]);
zmEnd([1152,1153,1154,1322,1416,1537,2222,2257,2260,2701,6208,9262],[0,10.99,-15.03],[0,0,-1]);
zmEnd([9255],[0,1.5,29],[0,0,1]);
zmEnd([6311],[0,19.01,15.03],[0,0,1]);
zmEnd([1743],[0,-15,3.05],[0,-1,0]);
zmEnd([1534],[0,1.3,-19.48],[0,0,-1]);
// BE-1756: centre of the 11 × 6 mm opening on the six-pin side.
zmEnd([1756],[-34,20.75,-4],[-1,0,0]);
zmEnd([6313,2209],[0,-5,-2.5],[0,-1,0]);
zmEnd([9254],[0,-10,-12],[0,-1,0]);
zmEnd([1133,1553,1601,2632,2705,9225],[-19.9,4,-14.5],[0,0,-1]);
zmEnd([2218,6317],[-19.9,4,-24.51],[0,0,-1]);
zmEnd([1148],[-10,0,-6.8],[-1,0,0]);
zmEnd([1149,1157],[0,8.55,2],[0,1,0]);
zmEnd([1165],[0,11.7,-8],[0,1,0]);
zmEnd([1759],[-13.65,1,34.58],[0,0,1]);
zmEnd([2116],[0,9.25,-14.8],[0,0,-1]);
zmEnd([3570],[0,21.14,25],[0,0,1],'M');
zmEnd([3571],[0,22.14,52],[0,0,1],'M');
zmEnd([3582],[0,4.85,34.61],[0,0,1],'M');
zmEnd([9520],[0,4.85,24.91],[0,0,1],'M');
zmEnd([9523],[3.05,0,24.91],[0,0,1],'M');
zmEnd([3579,3581],[0,4,33.35],[0,0,1],'M');
zmEnd([9528],[0,-1.77,25],[0,0,1],'M');
zmEnd([9529],[0,7.5,25],[0,0,1],'M');
zmEnd([3588],[-6,15.5,35],[0,0,1],'M');
zmEnd([3569],[0,18.4,-30],[0,1,0],'M');

// Latches on these jacks face the construction plane.
const zmDown=new Set([5147,5148,5166,5161,5168,5158,3570,3571,3582,9520,1152,1153,1154,1322,1416,1537,2222,2257,2260,2701,6208,9262]);
// Use the same camera profiles for wiring and RoboMost export.
function aiPorts(profile,id){
 if(profile==='E7'&&['BE-1743','BE-1756'].includes(id))return [7,8];
 if(id==='BE-1743')return profile==='E6'?[8]:profile==='M6'?[5]:[];
 return []
}
function zmPair(hub,device,slot){
 const motor=slot[0]==='M';
 if(device.id==='BE-9528'&&['BE-5148','BE-5147'].includes(hub.id)){
  const span=hub.id==='BE-5148'?[4,6]:[3,5],p=Number(slot.slice(1));
  return !motor&&span[0]<=p&&p<=span[1]?'':rfT("engine.3f4ea3ae7")+span[0]+'–P'+span[1]+'.'
 }
 if(['BE-1756','BE-1743'].includes(device.id)){
  const ports=aiPorts(ctrlById[hub.id],device.id);
  if(!ports.includes(Number(slot.slice(1)))||motor)return ports.length?rfT('engine.cameraSlots',ports.map(n=>'P'+n).join(' '+rfT('engine.30bb0333c')+' ')):rfT("engine.5283e44ed")
 }
 return null
}
function wireSockets(a){
 const list=[],add=(slot,p,n)=>list.push({u:a.u,p,n,slot}),back=[0,0,-1],front=[0,0,1];
 if(pneumatic[a.id]){pneumatic[a.id].forEach(([p,n],i)=>add('T'+(i+1),p,n));return list}
 if(wedo2.includes(a.id)||wedo1.includes(a.id)){
  const d=meta(a.id),mx=(d.lo[0]+d.hi[0])/2,my=(d.lo[1]+d.hi[1])/2;
  if(wireHub(a))for(let i=0;i<2;++i)add(String(1+i),[mx+8*(2*i-1),my,d.hi[2]],front);
  else add('S',[mx,my,d.lo[2]],back);
  return list
 }
 if(meta(a.id)?.b==='z'){for(const [slot,p,n] of zmJacks.get(+a.id.slice(3))||[])add(slot,[...p],[...n]);return list}
 const row=(str,xx,y,z)=>xx.forEach((x,i)=>add(str[i],[x,y,z],z>0?front:back));
 switch(a.id){
  case '95646':
   row('ABCD',[-22.8,-11.6,-.4,10.8],-7.2,-55.6);row('1234',[-22.8,-7.6,7.6,22.8],-7.2,55.6);break;
  case '53788':row('ABC',[-22.8,-7.6,7.6],29.2,-55.6);row('1234',[-22.8,-7.6,7.6,22.8],29.2,55.6);break;
  case '95658':add('M',[0,23.6,95.6],front);break;
  case '99455':add('M',[0,.8,-72.4],back);break;
  case '53787':add('M',[0,-16.4,96.4],front);break;
  case '95648':case '95650':case '95652':case '95654':case '99380':
   add('S',[0,18.4,-11.6],back);break;
  case '55963':case '53793':case '55969':case '53792':case 'MS1042':
   add('S',[0,14,-11.6],back);break;
  case 'BB1142C01':
   for(let j=0;j<6;j++){const x=j%2?1:-1;add('ABCDEF'[j],[28*x,27,16*(Math.floor(j/2)-1)],[x,0,0])}break;
  case '54675':case '54696':add('M',[0,-4,-60],back);break;
  case '37316C01':add('S',[0,-5,-4],back);break;
  case '37308C01':case '37312C01':add('S',[0,0,meta(a.id).lo[2]],back);break;
  case 'VX-228-6480':
   row(['1','2','3','4','5','6'],[-35,-21,-7,7,21,35],10.98,-38.1);
   row(['7','8','9','10','11','12'],[-35,-21,-7,7,21,35],10.98,38.1);break;
  case 'VX-228-2540':
   row(['1','2','3','4','5','6'],[-35,-21,-7,7,21,35],10,-38);
   row(['7','8','9','10','11','12'],[-35,-21,-7,7,21,35],10,38);break;
  case 'VX-228-2560':add('M',[-28.5,-36.65,0],[-1,0,0]);break;
  case 'VX-228-3010':add('S',[-12.5,12,25],front);break;
  case 'VX-228-3012':add('S',[0,6,6],front);break
 }
 return list
}
const wireMap=rows=>new Map(rows.map(a=>[a.u,a]));
function wirePoint(p,map){
 const a=map.get(p.u);
 return a?pos(a,p.p):V(p.p)
}
function localBend(p,a){
 return a?{u:a.u,p:pretty(p.clone().sub(V(a.p)).applyQuaternion(Q(a.q).invert()).toArray())}:{p:pretty(p.toArray())}
}
function sameSocket(a,b){
 return !!a&&!!b&&a.u===b.u&&(a.slot&&b.slot?a.slot===b.slot:V(a.p).distanceTo(V(b.p))<4)
}
function wirePair(a,b,map){
 if(!a||!b)return '';
 const src=map.get(a.u),dst=map.get(b.u);
 if(!src||!dst||src===dst)return rfT("engine.1f027c860");
 if(wireFamily(src)!==wireFamily(dst))return rfT("engine.b4b13c17f");
 if(wireFamily(src)==='air')return '';
 if(a.slot&&b.slot){
  const first=wireHub(src)||src.id==='BE-3720'&&/^M/.test(a.slot),second=wireHub(dst)||dst.id==='BE-3720'&&/^M/.test(b.slot);
  if(first===second)return rfT("engine.2a4dfabcd");
  const device=first?b:a,hub=first?a:b;
  if(wireFamily(src)==='z'){
   const special=zmPair(map.get(hub.u),map.get(device.u),hub.slot);if(special!==null)return special;
   if(/^M/.test(hub.slot)!==(device.slot==='M'))return device.slot==='M'?rfT("engine.b064690bd"):rfT("engine.98ea43fb9")
  }
  if(wireFamily(src)==='mind'&&(/^\d+$/.test(hub.slot)!==(device.slot==='S')))return device.slot==='M'?rfT("engine.c8c165719"):rfT("engine.088c761ab")
 }
 return ''
}
function availableStep(m,w,map=wireMap(m.items),plan=nodePlan(m)){
 const ids=[w.from,w.to,...w.via].map(k=>map.get(k?.u)).filter(Boolean);
 const node=plan.at[ids[0]?.s],first=Math.max(0,...ids.map(a=>a.s));
 if(node&&ids.every(a=>plan.at[a.s]===node)&&w.s<=node.last)return Math.max(w.s,first);
 const min=Math.max(first,w.s,...ids.map(a=>plan.at[a.s]?.mount??0));
 const s=m.steps.findIndex((t,i)=>i>=min&&!t.nodeId);
 return s<0?m.steps.length-1:s
}
function cleanRoutes(m,src=m){
 const map=wireMap(m.items),plan=nodePlan(m),seen=new Set(),ends=new Map();
 function clean(k,end){
  if(!v3(k?.p))return;
  const a=map.get(k.u);
  if(!end)return a?{u:a.u,p:k.p}:!k.u?{p:k.p}:null;
  if(!a||!v3(k.n)||V(k.n).length()<.01)return;
  const port=k.slot&&wireSockets(a).find(p=>p.slot===k.slot);
  return port||{u:a.u,p:k.p,n:pretty(V(k.n).normalize().toArray()),slot:''}
 }
 const routes=[];
 for(const raw of (Array.isArray(src.wires)?src.wires:[]).slice(0,1000)){
  const from=clean(raw?.from,true),to=clean(raw?.to,true);
  if(!from||!to||wirePair(from,to,map)||[from,to].some(p=>ends.get(p.u)?.some(k=>sameSocket(p,k))))continue;
  const u=typeof raw.u==='string'&&/^[\w-]{1,90}$/.test(raw.u)&&!seen.has(raw.u)&&!map.has(raw.u)?raw.u:uid();
  const via=(Array.isArray(raw.via)?raw.via:[]).slice(0,64).map(p=>clean(p,false)).filter(Boolean);
  const w={u,from,to,via,s:clamp(Number.isInteger(raw.s)?raw.s:0,0,m.steps.length-1),
   color:/^#[0-9a-f]{6}$/i.test(raw.color)?raw.color:wireColor(map.get(from.u)),length:wireFamily(map.get(from.u))==='mind'&&Object.hasOwn(leadTypes,+raw.length)?+raw.length:0};
  w.s=availableStep(m,w,map,plan);routes.push(w);seen.add(u);
  for(const p of [from,to]){if(!ends.has(p.u))ends.set(p.u,[]);ends.get(p.u).push(p)}
 }
 m.wires=routes;
 for(const [i,t] of m.steps.entries()){
  const raw=src.steps[i]?.pull;
  if(!Array.isArray(raw)){delete t.pull;continue}
  const keys=new Set(assemblyItems(m,i,plan).filter(a=>a.s===i).map(a=>a.u));
  const ok=raw.filter(v=>keys.has(v?.u)&&v3(v.dir)&&V(v.dir).length()>.01&&Number.isFinite(v.mm)&&v.mm>0&&keys.delete(v.u))
   .map(v=>({u:v.u,dir:pretty(V(v.dir).normalize().toArray()),mm:clamp(round(v.mm,1),1,200)}));
  if(ok.length)t.pull=ok;else delete t.pull
 }
}
function wireLabel(w,map){
 const end=p=>{const a=map.get(p?.u);if(!a)return '…';
  return meta(a.id).name+(p.slot&&p.slot!=='M'&&p.slot!=='S'?' · '+p.slot:'')};
 return end(w.from)+' ↔ '+end(w.to)
}
function visibleWires(m,rows,i=-1){
 const ids=new Set(rows.map(a=>a.u));
 return (m.wires||[]).filter(w=>(i<0||w.s<=i)&&ids.has(w.from.u)&&ids.has(w.to.u)&&w.via.every(v=>!v.u||ids.has(v.u)))
}
function leadShape(w,map,cursor=null){
 const knots=[];
 function add(p){if(!knots.length||knots.at(-1).distanceToSquared(p)>.001)knots.push(p)}
 const end=(p,rev)=>{
  const a=map.get(p?.u);if(!a)return;
  const v=wirePoint(p,map),out=v.clone().addScaledVector(direction(a,p.n),8);
  add(rev?out:v);add(rev?v:out)
 };
 end(w.from,false);for(const v of w.via)add(wirePoint(v,map));
 if(w.to)end(w.to,true);else if(cursor)add(cursor);
 // Interpolating cubic with bounded tangents. A short straight lead exits each plug.
 const line=knots.slice(0,1);
 for(let i=1;i<knots.length;i++){
  const a=knots[i-1],b=knots[i],p=knots[i-2]||a,q=knots[i+1]||b;
  if(i===1||w.to&&i===knots.length-1){line.push(b);continue}
  const d=a.distanceTo(b),n=clamp(Math.ceil(d/2.5),12,64);
  const v=b.clone().sub(a).normalize(),before=a.clone().sub(p),after=q.clone().sub(b);
  const tangent=(neighbor,fixed)=>{
   const length=neighbor.length(),basis=neighbor.normalize();
   const axis=fixed?basis:basis.add(v).normalize();
   if(!axis.lengthSq())return V();
   const reach=d*(1+.28*(1-axis.dot(v)));
   return axis.multiplyScalar(fixed?Math.min(reach,Math.max(d*.8,32)):Math.min(reach,length*1.65))
  };
  const s=tangent(before,i===2),t=tangent(after,w.to&&i===knots.length-2);
  for(let j=1;j<=n;j++){
   const r=j/n,k=r*r*(3-2*r);
   line.push(a.clone().lerp(b,k).addScaledVector(s,r*(1-r)**2).addScaledVector(t,r*r*(r-1)))
  }
 }
 const mm=line.reduce((acc,p,i)=>i?acc+p.distanceTo(line[i-1]):acc,0);
 return {line,mm,knots}
}
function leadSize(w,mm,map,kit=''){
 if(wireFamily(map.get(w.from.u))!=='mind')return 0;
 const sizes=[200,350,500].filter(n=>mm<=n);
 return w.length||sizes.find(n=>(typeof kit==='object'?kitRows(kit):RF.kits[kit]?.rows)?.some(r=>r[0]===leadTypes[n]))||sizes[0]||0
}
function leadTitle(w,map,kit=''){
 const mm=leadShape(w,map).mm,len=leadSize(w,mm,map,kit);
 return wireLabel(w,map)+' · '+(len?len/10+(" "+rfT("engine.df5763ef7"))+(mm>len?(" "+rfT("engine.5cf1b2c49")):''):'≈ '+Math.ceil(mm)+(" "+rfT("engine.b8d125b76")))
}
function extraInstructions(m,i){
 const map=wireMap(m.items),lines=[];
 for(const v of m.steps[i].pull||[])lines.push(rfT('engine.pull',meta(map.get(v.u).id).name,v.mm));
 for(const w of m.wires||[])if(w.s===i){
  lines.push(((wireFamily(map.get(w.from.u))==="air"?rfT("rm2.hoseAction"):rfT("engine.4650ee873"))+" ")+leadTitle(w,map,m));
  w.via.forEach((v,j)=>lines.push('   '+(j+1)+'. '+(v.u?meta(map.get(v.u).id).name+' · ':'')+(rfT("engine.c11da7a5f")+"  ")+pretty(wirePoint(v,map).toArray()).map(x=>round(x,1)).join('  ')))
 }
 return lines
}

// Extract the complete 933c01 assembly at the +X end of the included LDraw
// 55804. The stored mesh already has the latch, six contacts and conductors.
// Philippe Hurbain [Philo], CC BY 2.0. See source/LDraw-credits.txt.
let plugTemplate=null;
function cablePlug(){
 if(plugTemplate)return plugTemplate;
 const model=assets.get('55804');
 if(!model)return [];
 const pieces=[];
 for(const [index,o] of model.children.entries()){
  const src=o.geometry,pp=src.attributes.position,nn=src.attributes.normal,faces=src.index.array;
  const ids=new Map(),vertices=[],normals=[],tri=[];
  const inside=v=>pp.getX(v)>14.75&&pp.getZ(v)>21;
  for(let j=0;j<faces.length;j+=3){
   if(!inside(faces[j])||!inside(faces[j+1])||!inside(faces[j+2]))continue;
   for(let k=0;k<3;k++){
    const v=faces[j+k];
    if(!ids.has(v)){
     ids.set(v,vertices.length/3);
     // Local +Z points out of the jack, +Y towards the latch.
     vertices.push(pp.getY(v),30-pp.getZ(v),21.6-pp.getX(v));
     normals.push(nn.getY(v),-nn.getZ(v),-nn.getX(v))
    }
    tri.push(ids.get(v))
   }
  }
  if(!tri.length)continue;
  const geo=new T.BufferGeometry();
  geo.setAttribute('position',new T.Float32BufferAttribute(vertices,3));
  geo.setAttribute('normal',new T.Float32BufferAttribute(normals,3));
  geo.setIndex(tri);
  pieces.push({geo,index,color:o.material.color.clone()})
 }
 plugTemplate=pieces;return pieces
}
function leadFrame(endpoint,map){
 const a=map.get(endpoint?.u);if(!a)return null;
 const n=direction(a,endpoint.n),family=wireFamily(a);
 const inverted=family==='z'&&zmDown.has(+a.id.slice(3))||['53787','55963','55969','53792','53793','MS1042'].includes(a.id);
 const up=direction(a,a.id==='BE-1756'&&endpoint.slot==='S'?[0,0,1]:['BE-9523','BE-3588'].includes(a.id)?[1,0,0]:Math.abs(endpoint.n[1])>.94?[0,0,-1]:[0,inverted?-1:1,0]);
 const small=family==='z'&&zmSmall.has(+a.id.slice(3));
 const x=up.cross(n).normalize(),y=n.clone().cross(x).normalize();
 const size=family==='spike'?.66:family==='v'?.94:family==='z'?.88:1;
 const depth=(endpoint.slot?small?2:3.6:.55)*size;
 const matrix=new T.Matrix4().makeBasis(x,y,n).scale(V([size,size,size]));
 matrix.setPosition(wirePoint(endpoint,map).addScaledVector(n,-depth));
 return {matrix,n,x,family,size,small,hub:wireHub(a),exit:family==='air'?-2.36:size*(small?4:5.6)-depth}
}
// A 932 ribbon is 16 by 6 LDU (6.4 by 2.4 mm). Preserve its flat faces
// and round both edges. Carry the cross-section with the curve, then
// distribute the smallest possible twist between the two keyed plugs.
function ribbonMesh(line,from,to){
 const profile=[],rings=[],travel=[0],seg=8;
 for(let side of [1,-1])for(let j=0;j<=seg;j++){
  const a=Math.PI*(j/seg-.5),u=side*Math.cos(a),v=side*Math.sin(a);
  profile.push([side*2+1.2*u,1.2*v,u,v])
 }
 if(['spike','wedo2'].includes(from.family)){
  profile.length=0;
  // Sweep six rounded parallel conductors, retaining the transported frame.
  for(const sign of [1,-1])for(let i=0;i<=48;i++){
   const x=5-i*10/48,phase=i*Math.PI/4,h=.82-.115*Math.cos(phase);
   const v=.115*6*Math.PI/5*Math.sin(phase),len=Math.hypot(v,1);
   profile.push([sign*x,sign*h,sign*v/len,sign/len]);
  }
 }
 if(from.family==='air'){
  profile.length=0;
  for(let i=0;i<20;i++){const t=i*Math.PI/10,x=Math.cos(t),y=Math.sin(t);profile.push([2*x,2*y,x,y])}
 }
 const points=line.slice();
 if(points.length>=2){
  points[0]=points[0].clone().addScaledVector(from.n,from.exit-.04);
  if(to)points[points.length-1]=points.at(-1).clone().addScaledVector(to.n,to.exit-.04)
 }
 const pts=[],normals=[],tri=[],n=profile.length;
 let x=from.x.clone(),previous=from.n.clone();
 for(const [i,p] of points.entries()){
  const tangent=(points[i+1]||p).clone().sub(points[i-1]||p);
  if(!i)tangent.copy(from.n);
  else if(i===points.length-1&&to)tangent.copy(to.n).negate();
  if(tangent.lengthSq()<1e-10)tangent.copy(previous);
  tangent.normalize();
  x=x.clone().applyQuaternion(Q().setFromUnitVectors(previous,tangent)).normalize();
  rings.push({x,tangent});
  if(i)travel.push(travel.at(-1)+p.distanceTo(points[i-1]));
  previous=tangent
 }
 let turn=0;
 if(to){
  turn=Math.atan2(previous.dot(x.clone().cross(to.x)),x.dot(to.x));
  if(Math.abs(turn)>Math.PI/2)turn-=Math.sign(turn)*Math.PI
 }
 const start=travel[1],span=Math.max(1e-6,(travel.at(-2)||0)-start);
 for(const [i,p] of points.entries()){
  const {tangent,x}=rings[i],r=clamp((travel[i]-start)/span,0,1);
  const width=x.clone().applyAxisAngle(tangent,turn*r*r*(3-2*r)),height=tangent.clone().cross(width).normalize();
  for(let j=0;j<n;j++){
   const [u,v,nx,ny]=profile[j];
   pts.push(...p.clone().addScaledVector(width,from.size*u).addScaledVector(height,from.size*v).toArray());
   normals.push(...width.clone().multiplyScalar(nx).addScaledVector(height,ny).toArray());
   if(i){const a=(i-1)*n+j,b=(i-1)*n+(j+1)%n;tri.push(a,b,a+n,b,b+n,a+n)}
  }
 }
 const geo=new T.BufferGeometry();
 geo.setAttribute('position',new T.Float32BufferAttribute(pts,3));
 geo.setAttribute('normal',new T.Float32BufferAttribute(normals,3));geo.setIndex(tri);
 return geo
}
function wireBody(w,map,accent=false,cursor=null){
 const {line}=leadShape(w,map,cursor),g=new T.Group();g.userData.wire=w.u;
 const from=leadFrame(w.from,map),to=leadFrame(w.to,map);
 if(!from||line.length<2)return g;
 function mesh(geo,color,role,params={}){
  const mat=new T.MeshStandardMaterial({color,roughness:.55,metalness:.035,side:T.DoubleSide,...params});
  mat.userData.local=true;
  const obj=new T.Mesh(geo,mat);obj.userData.route=true;obj.userData.component=role;g.add(obj)
 }
 const color=accent?'#13a7dc':w.color;
 mesh(ribbonMesh(line,from,to),color,'ribbon');
 for(const end of [from,to]){
  if(!end)continue;
  if(end.family==='air')continue;
  if(['spike','wedo2','wedo1'].includes(end.family)){
   if(end.hub){
    const piece=(x,y,z,dx,dy,dz,tint)=>mesh(new T.BoxGeometry(dx,dy,dz).translate(x,y,z).applyMatrix4(end.matrix),tint,'plug');
    piece(0,0,1,14,7,9,color);piece(0,3.8,1,6,1.3,9,'#bfc4c6');
    piece(0,0,5,11,3.5,4,color);
    for(let i=0;i<6;i++)piece(-4.5+1.8*i,-3.5,-1,1,.28,4,'#c7a968');
    continue
   }
   // Moulded exit on integrated leads.
   const boot=new T.CylinderGeometry(5.2,5.7,8,24);
   boot.rotateX(Math.PI/2);boot.scale(1,.66,1);boot.translate(0,0,1.6);
   mesh(boot.applyMatrix4(end.matrix),color,'boot');continue
  }
  if(end.small){
   const plug=new T.BoxGeometry(8.8,4,5.6).translate(0,0,1.2);
   const grip=new T.BoxGeometry(5.2,.7,2.2).translate(0,2.22,1.8);
   mesh(plug.applyMatrix4(end.matrix),'#a7acb4','shell');
   mesh(grip.applyMatrix4(end.matrix),'#9097a1','insert');continue
  }
  const grey=end.family==='z';
  for(const part of cablePlug()){
   const geo=part.geo.clone().applyMatrix4(end.matrix);
   if(part.index===6){
    mesh(geo,grey?'#969da6':'#c3d1db','shell',grey?
     {roughness:.38}:{roughness:.24,opacity:.58,transparent:true,depthWrite:false})
   }else if(part.index===7)mesh(geo,'#cca254','contacts',{metalness:.36,roughness:.36});
   else mesh(geo,part.index===0?color:part.color,'insert')
  }
 }
 return g
}
function cableRows(m,step=-1){
 const rows=[];
 if(!m.wires?.length)return rows;
 const map=wireMap(m.items);
 for(const w of m.wires){
  if(step>=0&&step!==w.s||!map.has(w.from.u)||!map.has(w.to.u))continue;
  const id=leadTypes[leadSize(w,leadShape(w,map).mm,map,m)];
  if(id)rows.push({id,c:'0',s:w.s})
 }
 return rows
}



function wiredExample(){
 const m=sample('ev3');
 delete m.titleKey;m.title=rfT("engine.18bc0e5c2");
 m.page.land=true;m.page.flow='4';m.page.bom=false;
 const rows=m.items;[0,1,2,2,3,4,4].forEach((s,j)=>rows[j].s=s);
 m.steps=[rfT("engine.3022e7a65"),rfT("engine.8d38a2356"),rfT("engine.afbec870a"),rfT("engine.ec2bed322"),rfT("engine.d06002e90"),rfT("engine.96e09ee51"),rfT("engine.0cfda0f2d"),rfT("engine.e8ffd57e8")].map(makeStep);
 const hub=instance('95646','15',[0,80,40],Q().setFromAxisAngle(V([0,1,0]),Math.PI).toArray(),5);
 rows.push(hub);
 m.steps[0].sty={camera:'custom',az:-48,el:-35};
 m.steps[3].ownView=true;m.steps[3].sty={camera:'custom',az:48,el:-35};
 m.steps[5].ownView=true;m.steps[5].sty={camera:'custom',az:-39,el:21};
 m.steps[6].ownView=true;m.steps[6].sty={camera:'custom',az:-36,el:18};
 m.steps[7].ownView=true;m.steps[7].sty={camera:'custom',az:33,el:18};
 m.steps[2].pull=rows.slice(2,4).map(a=>({u:a.u,dir:[-1,0,0],mm:36}));
 m.steps[4].pull=rows.slice(5,7).map(a=>({u:a.u,dir:[1,0,0],mm:36}));
 for(const [k,id]of [0,4].entries()){
  const a=rows[id];a.port=k?'B':'C';
  const from=wireSockets(hub).find(z=>z.slot===a.port);
  const x=k?1:-1;
  const via=[[x*9,74,119],[x*25,53,134],[x*28,26,119]].map(p=>localBend(V(p),hub));
  m.wires.push({u:uid(),from,to:wireSockets(a)[0],via,color:'#363e47',s:6+k,length:350})
 }
 return validate(m)
}


// Correct inherited generic classifications without changing kit inventories.
// Compare occupied intervals along two directions before suggesting a check.
// A rotated part's bounding box often encloses an empty frame or a wheel hub.
// Sample real triangles in the overlap region. Open rays are inconclusive.
function checkSurface(a,model){
 const path=fittedBelt(a,model.items);
 if(path){
  const g=beltMeshData(path),xyz=g.attributes.position.applyMatrix4?.(new T.Matrix4().compose(V(a.p),Q(a.q),V([1,1,1]))).array,ix=g.index.array;
  g.dispose();return [{xyz,ix}]
 }
 const transform=new T.Matrix4().compose(V(a.p),Q(a.q),V([1,1,1])),skip=insertsOf(a,model.items);
 const chunks=[];
 for(const mesh of assets.get(a.id)?.children||[]){
  if(mesh.userData.builtIn==='radio'||skip.includes(mesh.userData.lid?'lid':mesh.userData.builtIn))continue;
  const g=mesh.geometry;let mat=transform;
  const key=mesh.userData.driveKey||'spin';
  if(a[key]&&mesh.userData.rotor){
   const {p,q}=rotorPose(a.id,a[key],key);mat=mat.clone().multiply(new T.Matrix4().compose(p,q,V([1,1,1])))
  }
  chunks.push({xyz:g.attributes.position.clone().applyMatrix4(mat).array,ix:g.index.array})
 }
 return chunks
}
function sampleDepths(chunks,d,lo,size){
 const x=(d+1)%3,y=(d+2)%3,nx=clamp(Math.ceil(size[x]/1.3),3,24),ny=clamp(Math.ceil(size[y]/1.3),3,24);
 const step=size[x]/nx,rise=size[y]/ny,l=lo[x]+step*.473,t=lo[y]+rise*.529;
 const cells=Array.from({length:nx*ny},()=>[]);
 for(const {xyz:v,ix} of chunks)for(let f=0;f<ix.length;f+=3){
  const i=ix[f]*3,j=ix[f+1]*3,k=ix[f+2]*3,ax=v[i+x],bx=v[j+x],cx=v[k+x];
  const i0=Math.max(0,Math.ceil((Math.min(ax,bx,cx)-l)/step)),i1=Math.min(nx-1,Math.floor((Math.max(ax,bx,cx)-l)/step));
  if(i0>i1)continue;
  const ay=v[i+y],by=v[j+y],cy=v[k+y];
  const j0=Math.max(0,Math.ceil((Math.min(ay,by,cy)-t)/rise)),j1=Math.min(ny-1,Math.floor((Math.max(ay,by,cy)-t)/rise));
  if(j0>j1)continue;
  const u=bx-ax,w=by-ay,p=cx-ax,q=cy-ay,det=u*q-w*p;if(Math.abs(det)<1e-10)continue;
  for(let yy=j0;yy<=j1;yy++)for(let xx=i0;xx<=i1;xx++){
   const rx=l+step*xx-ax,ry=t+rise*yy-ay;
   const b=(rx*q-ry*p)/det,c=(ry*u-rx*w)/det;
   if(b>=0&&c>=0&&b+c<=1)cells[yy*nx+xx].push((1-b-c)*v[i+d]+b*v[j+d]+c*v[k+d])
  }
 }
 return cells
}
function substantialOverlap(meshA,meshB,box){
 if(!meshA.length||!meshB.length)return false;
 const lo=box.min.toArray(),size=box.getSize(V()).toArray();
 const intervals=line=>line.sort((a,b)=>a-b).filter((z,i,r)=>!i||z-r[i-1]>.04);
 let votes=0;
 for(let d=0;d<3;d++){
  if(votes+3-d<2)return false;
  const left=sampleDepths(meshA,d,lo,size),right=sampleDepths(meshB,d,lo,size);
  let inside=0;
  for(let n=0;n<left.length;n++){
   if(!left[n].length||!right[n].length)continue;
   const a=intervals(left[n]),b=intervals(right[n]);if(a.length%2||b.length%2)continue;
   let i=0,j=0;
   while(i<a.length&&j<b.length){
    if(Math.min(a[i+1],b[j+1])-Math.max(a[i],b[j])>.65){inside++;break}
    if(a[i+1]<b[j+1])i+=2;else j+=2
   }
   if(inside>=3){votes++;break}
  }
  if(votes>=2)return true
 }
 return false
}
function findClashes(m){
 const pairs=[],copies=[],seen=new Set(),cache=new Map();
 const connected=new Set(m.links.flatMap(l=>[l.a+'|'+l.b,l.b+'|'+l.a]));
 const sorted=m.items.map(a=>({a,b:bound(a)})).sort((x,y)=>x.b.min.x-y.b.min.x);
 let tested=0,partial=false;
 const surface=a=>{if(!cache.has(a.u))cache.set(a.u,checkSurface(a,m));return cache.get(a.u)};
 scan:for(let i=0;i<sorted.length;i++){
  const {a,b:x}=sorted[i];if(seen.has(a.u))continue;
  for(let j=i+1;j<sorted.length;j++){
   const {a:b,b:y}=sorted[j];if(y.min.x>x.max.x)break;
   if(seen.has(b.u)||!x.intersectsBox(y))continue;
   if(a.id===b.id&&V(a.p).distanceTo(V(b.p))<.05&&Q(a.q).angleTo(Q(b.q))<.001){
    copies.push([a,b]);seen.add(b.u);continue
   }
   if(connected.has(a.u+'|'+b.u)||a.belt?.includes(b.u)||b.belt?.includes(a.u))continue;
   const box=x.clone().intersect(y);if(Math.min(...box.getSize(V()).toArray())<.65)continue;
   if(++tested>1500||pairs.length>=80){partial=true;break scan}
   if(!assets.has(a.id)||!assets.has(b.id)){partial=true;continue}
   if(substantialOverlap(surface(a),surface(b),box))pairs.push([a,b].sort((a,b)=>a.s-b.s))
  }
 }
 pairs.sort((a,b)=>a[1].s-b[1].s);
 return {pairs,copies,partial}
}


// id: [category, fixed sort index, color, color source, gear teeth (-1 if unknown),
//       length template candidate, SPIKE family]. No display language drives the physics.
const catalogSpec={"2736":["Оси и втулки",582,"71",null,0,1,0],"2780":["Штифты",194,"0",null,0,0,0],"2815":["Колёса",771,"0",null,0,0,0],"3003":["Кирпичики и пластины",204,"71",null,0,0,0],"3004":["Кирпичики и пластины",159,"71",null,0,0,0],"3065":["Кирпичики и пластины",160,"36",null,0,0,0],"3647":["Передачи",325,"71",null,8,0,0],"3649":["Передачи",420,"71",null,40,0,0],"3673":["Штифты",193,"71",null,0,0,0],"3700":["Кирпичики и пластины",162,"71",null,0,0,0],"3701":["Кирпичики и пластины",164,"71",null,0,0,0],"3702":["Кирпичики и пластины",166,"71",null,0,0,0],"3703":["Кирпичики и пластины",167,"71",null,0,0,0],"3705":["Оси и втулки",258,"0",null,0,1,0],"3706":["Оси и втулки",296,"0",null,0,1,0],"3707":["Оси и втулки",320,"0",null,0,1,0],"3708":["Оси и втулки",368,"0",null,0,1,0],"3710":["Кирпичики и пластины",481,"71",null,0,0,0],"3713":["Оси и втулки",777,"71",null,0,0,0],"3737":["Оси и втулки",343,"0",null,0,1,0],"3738":["Кирпичики и пластины",539,"0",null,0,0,0],"3749":["Штифты",506,"19",null,0,1,0],"3818":["Минифигурки",93,"14",null,0,0,0],"3819":["Минифигурки",75,"14",null,0,0,0],"3820":["Минифигурки",62,"14",null,0,0,0],"3894":["Кирпичики и пластины",165,"71",null,0,0,0],"3941":["Кирпичики и пластины",205,"15",null,0,0,0],"4019":["Передачи",390,"71",null,16,0,0],"4185":["Колёса",814,"71",null,0,0,0],"4282":["Кирпичики и пластины",548,"26",null,0,0,0],"4519":["Оси и втулки",229,"71",null,0,1,0],"4716":["Передачи",579,"71",null,0,0,0],"6035":["Электроника",878,"15",null,0,0,0],"6536":["Соединители",144,"71",null,0,0,0],"6558":["Штифты",238,"1",null,0,0,0],"6575":["Разное",73,"0",null,0,0,0],"6587":["Оси и втулки",248,"28",null,0,1,0],"6589":["Передачи",367,"19",null,12,0,0],"6628":["Штифты",772,"0",null,0,0,0],"6629":["Балки и рамы",693,"0",null,0,0,0],"6632":["Балки и рамы",243,"71",null,0,1,0],"10928":["Передачи",322,"72",null,8,0,0],"11954":["Панели",356,"322",null,0,0,0],"14720":["Балки и рамы",704,"71",null,0,0,0],"15458":["Панели",231,"0",null,0,0,0],"15535":["Кирпичики и пластины",631,"0",null,0,0,0],"18651":["Штифты",555,"0",null,0,1,0],"18674":["Кирпичики и пластины",523,"15",null,0,0,0],"22119":["Разное",123,"4",null,0,0,0],"23948":["Оси и втулки",354,"14",null,0,1,0],"24309":["Кирпичики и пластины",797,"14",null,0,0,0],"30648":["Колёса",731,"0",null,0,0,0],"32001":["Кирпичики и пластины",536,"71",null,0,0,0],"32009":["Балки и рамы",678,"0",null,0,0,0],"32013":["Соединители",479,"71",null,0,0,0],"32014":["Соединители",562,"14",null,0,0,0],"32034":["Соединители",509,"0",null,0,0,0],"32039":["Оси и втулки",619,"71",null,0,0,0],"32054":["Штифты",867,"4",null,0,0,0],"32062":["Оси и втулки",210,"4",null,0,1,0],"32068":["Соединители",145,"71",null,0,0,0],"32072":["Колёса",918,"0",null,-1,0,0],"32073":["Оси и втулки",283,"71",null,0,1,0],"32138":["Штифты",809,"71",null,0,0,0],"32140":["Балки и рамы",633,"0",null,0,0,0],"32184":["Соединители",146,"4",null,0,0,0],"32192":["Соединители",559,"15",null,0,0,0],"32209":["Оси и втулки",294,"72",null,0,1,0],"32250":["Балки и рамы",673,"72",null,0,0,0],"32269":["Передачи",396,"0",null,20,0,0],"32270":["Передачи",365,"0",null,12,0,0],"32271":["Балки и рамы",679,"0",null,0,0,0],"32278":["Балки и рамы",384,"0",null,0,1,0],"32291":["Соединители",184,"0",null,0,0,0],"32293":["Тяги и шарниры",130,"0",null,0,0,0],"32316":["Балки и рамы",277,"0",null,0,1,0],"32348":["Балки и рамы",691,"0",null,0,0,0],"32449":["Балки и рамы",264,"0",null,0,1,0],"32498":["Передачи",412,"0",null,36,0,0],"32523":["Балки и рамы",226,"0",null,0,1,0],"32524":["Балки и рамы",303,"322",null,0,1,0],"32525":["Балки и рамы",348,"26",null,0,1,0],"32526":["Балки и рамы",675,"72",null,0,0,0],"32556":["Штифты",237,"19",null,0,0,0],"33299":["Балки и рамы",813,"0",null,0,0,0],"39369":["Панели",357,"14",null,0,0,0],"39370":["Тяги и шарниры",40,"322",null,0,1,0],"39789":["Кирпичики и пластины",211,"14",null,0,0,0],"39790":["Балки и рамы",850,"322",null,0,0,0],"39793":["Соединители",149,"26",null,0,0,0],"39794":["Балки и рамы",845,"26",null,0,0,0],"40490":["Балки и рамы",332,"0",null,0,1,0],"41239":["Балки и рамы",376,"71",null,0,1,0],"41669":["Оси и втулки",888,"15",null,0,0,0],"41678":["Соединители",186,"4",null,0,0,0],"41749":["Кирпичики и пластины",799,"322",null,0,0,0],"41750":["Кирпичики и пластины",798,"322",null,0,0,0],"41751":["Разное",108,"322",null,0,0,0],"41752":["Передачи",973,"72",null,0,0,0],"41753":["Передачи",967,"72",null,0,0,0],"41897":["Колёса",740,"0",null,0,0,0],"42003":["Соединители",147,"4",null,0,0,0],"42610":["Колёса",563,"71",null,0,0,0],"43093":["Штифты",507,"1",null,0,1,0],"44126":["Кирпичики и пластины",800,"0",null,0,0,0],"44294":["Оси и втулки",309,"71",null,0,1,0],"44309":["Колёса",736,"0",null,0,0,0],"44809":["Соединители",185,"4",null,0,0,0],"45590":["Оси и втулки",815,"0",null,0,0,0],"46372":["Передачи",410,"71",null,28,0,0],"48168":["Передачи",908,"0",null,0,0,0],"48452":["Передачи",909,"72",null,0,0,0],"48989":["Соединители",148,"71",null,0,0,0],"49283":["Оси и втулки",819,"14",null,0,0,0],"50951":["Колёса",712,"0",null,0,0,0],"52629":["Колёса",898,"15",null,0,0,0],"53550":["Разное",86,"0",null,0,0,0],"53787":["Электроника",460,"15",null,0,0,0],"53788":["Электроника",67,"151",null,0,0,0],"53792":["Электроника",607,"15",null,0,0,0],"53793":["Электроника",588,"15",null,0,0,0],"54271":["Разное",132,"0",null,0,0,0],"54675":["Электроника",457,"322",null,0,0,1],"54696":["Электроника",465,"322",null,0,0,1],"54821":["Разное",122,"4",null,0,0,0],"55013":["Оси и втулки",328,"72",null,0,1,0],"55615":["Соединители",556,"71",null,0,0,0],"55804":["Электроника",871,"0",null,0,0,0],"55805":["Электроника",872,"0",null,0,0,0],"55806":["Электроника",873,"0",null,0,0,0],"55963":["Электроника",585,"15",null,0,0,0],"55969":["Электроника",594,"15",null,0,0,0],"55976":["Колёса",739,"0",null,0,0,0],"55981":["Колёса",565,"71",null,0,0,0],"56145":["Колёса",569,"0",null,0,0,0],"56903":["Колёса",564,"15",null,0,0,0],"56908":["Колёса",570,"71",null,0,0,0],"57518":["Колёса",838,"0",null,0,0,0],"57519":["Колёса",421,"0",null,0,0,0],"57539":["Разное",131,"179",null,0,0,0],"57585":["Колёса",936,"71",null,0,0,0],"59443":["Оси и втулки",817,"4",null,0,0,0],"60483":["Балки и рамы",180,"0",null,0,1,0],"60484":["Балки и рамы",668,"0",null,0,0,0],"60485":["Оси и втулки",335,"71",null,0,1,0],"61070":["Балки и рамы",812,"15",null,0,0,0],"61071":["Балки и рамы",810,"15",null,0,0,0],"61254":["Колёса",719,"0",null,0,0,0],"62462":["Соединители",811,"71",null,0,0,0],"62696":["Минифигурки",46,"308",null,0,0,0],"63869":["Соединители",233,"71",null,0,0,0],"64178":["Балки и рамы",842,"71",null,0,0,0],"64179":["Балки и рамы",840,"71",null,0,0,0],"64391":["Панели",558,"15",null,0,0,0],"64392":["Панели",567,"0",null,0,0,0],"64393":["Панели",561,"15",null,0,0,0],"64681":["Панели",560,"15",null,0,0,0],"64682":["Панели",568,"0",null,0,0,0],"64683":["Панели",554,"15",null,0,0,0],"64781":["Передачи",727,"0",null,0,0,0],"72156":["Электроника",870,"15",null,0,0,0],"85544":["Колёса",939,"4",null,0,0,0],"85546":["Передачи",924,"14",null,0,0,0],"85984":["Кирпичики и пластины",792,"14",null,0,0,0],"87080":["Панели",475,"0",null,0,0,0],"87082":["Штифты",866,"71",null,0,0,0],"87083":["Оси и втулки",267,"72",null,0,1,0],"87086":["Панели",505,"0",null,0,0,0],"87408":["Тяги и шарниры",53,"0",null,0,0,0],"92907":["Соединители",187,"71",null,0,0,0],"92911":["Тяги и шарниры",0,"72",null,0,0,0],"94925":["Передачи",388,"71",null,16,0,0],"95646":["Электроника",66,"15",null,0,0,0],"95648":["Электроника",587,"15",null,0,0,0],"95650":["Электроника",597,"15",null,0,0,0],"95652":["Электроника",606,"15",null,0,0,0],"95654":["Электроника",599,"15",null,0,0,0],"95656":["Электроника",784,"71",null,0,0,0],"95658":["Электроника",456,"15",null,0,0,0],"98347":["Разное",59,"15",null,0,0,0],"98385":["Минифигурки",72,"0",null,0,0,0],"99008":["Оси и втулки",268,"19",null,0,1,0],"99009":["Передачи",901,"71",null,0,0,0],"99010":["Передачи",900,"0",null,0,0,0],"99380":["Электроника",584,"15",null,0,0,0],"99455":["Электроника",464,"15",null,0,0,0],"99773":["Балки и рамы",705,"71",null,0,0,0],"99948":["Тяги и шарниры",1,"80",null,0,0,0],"VX-228-2500-1900":["Разное",2,"#d9d9d6","подбор",0,0,0],"VX-228-2500-420":["Разное",3,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1658":["Разное",4,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1909":["Разное",5,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1905":["Разное",6,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2024":["Разное",7,"#d9d9d6","подбор",0,0,0],"VX-228-2500-421":["Разное",8,"#d9d9d6","подбор",0,0,0],"BM-R-1005":["Разное",9,"",null,0,0,0],"VX-228-2500-2019":["Разное",10,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2710":["Разное",11,"#ffffff","STEP",0,0,0],"VX-228-2500-1560":["Разное",12,"#898d8d","STEP",0,0,0],"VX-228-2500-2002":["Разное",13,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1919":["Разное",14,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1918":["Разное",15,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1922":["Разное",16,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1906":["Разное",17,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1921":["Разное",18,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2029":["Разное",19,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2248":["Разное",20,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2711":["Разное",21,"#ffffff","STEP",0,0,0],"VX-228-2500-2712":["Разное",22,"#ffffff","STEP",0,0,0],"VX-228-2500-204":["Разное",23,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2028":["Разное",24,"#d9d9d6","подбор",0,0,0],"BM-3035":["Разное",25,"",null,0,0,0],"VX-228-2500-430":["Разное",26,"#af9b87","STEP",0,0,0],"VX-228-2500-1407":["Разное",27,"#d9d9d6","подбор",0,0,0],"VX-228-2500-436":["Разное",28,"#af9b87","STEP",0,0,0],"VX-228-2500-438":["Разное",29,"#25282a","STEP",0,0,0],"VX-228-2500-1302":["Разное",30,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1277":["Разное",31,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1287":["Разное",32,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1410":["Разное",33,"#d9d9d6","подбор",0,0,0],"VX-228-2500-442":["Разное",34,"#d9d9d6","подбор",0,0,0],"VX-228-2500-448":["Разное",35,"#af9b87","STEP",0,0,0],"BE-1008":["Электроника",36,"",null,0,0,0],"98568P02":["Разное",37,"4",null,0,0,0],"VX-228-2500-303":["Разное",38,"#d9d9d6","подбор",0,0,0],"VX-228-2500-231":["Разное",39,"#292d33","подбор",0,0,0],"VX-228-2500-1306":["Разное",41,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2023":["Разное",42,"#d9d9d6","подбор",0,0,0],"BE-3570":["Электроника",43,"",null,0,0,0],"VX-228-2500-1446":["Разное",44,"#d9d9d6","подбор",0,0,0],"6093A":["Минифигурки",45,"0",null,0,0,0],"BE-2626":["Электроника",47,"",null,0,0,0],"3626BP01":["Минифигурки",48,"14",null,0,0,0],"3626BP8C":["Минифигурки",49,"14",null,0,0,0],"3626CP73":["Минифигурки",50,"14",null,0,0,0],"VX-228-2500-288":["Разное",51,"#d9d9d6","подбор",0,0,0],"53992C01":["Разное",52,"0",null,0,0,0],"VX-228-2500-242":["Разное",54,"#cad1ee","STEP",0,0,0],"VX-228-2500-311":["Разное",55,"#d9d9d6","подбор",0,0,0],"VX-228-2500-313":["Разное",56,"#d9d9d6","подбор",0,0,0],"VX-228-2500-310":["Разное",57,"#d9d9d6","подбор",0,0,0],"VX-228-2500-312":["Разное",58,"#d9d9d6","подбор",0,0,0],"VX-228-2500-299":["Разное",60,"#d9d9d6","подбор",0,0,0],"4485B":["Минифигурки",61,"4",null,0,0,0],"VX-228-2500-354":["Разное",63,"#d9d9d6","подбор",0,0,0],"VX-228-2500-473":["Разное",64,"#d9d9d6","подбор",0,0,0],"BE-5148":["Электроника",65,"",null,0,0,0],"VX-228-2540":["Электроника",68,"#b8bdc2","STEP",0,0,0],"VX-228-6480":["Электроника",69,"#54585a","STEP",0,0,0],"VX-228-2500-240":["Разное",70,"#cad1ee","STEP",0,0,0],"VX-228-2500-1411":["Разное",71,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1303":["Разное",74,"#d9d9d6","подбор",0,0,0],"VX-228-2500-217":["Разное",76,"#d9d9d6","подбор",0,0,0],"BM-7622":["Разное",77,"",null,0,0,0],"VX-228-2500-1305":["Разное",78,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1908":["Разное",79,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1907":["Разное",80,"#d9d9d6","подбор",0,0,0],"VX-228-2500-321":["Разное",81,"#af9b87","STEP",0,0,0],"VX-228-2500-320":["Разное",82,"#af9b87","STEP",0,0,0],"BP-7026":["Разное",83,"(04)",null,0,0,0],"73200B-F1":["Минифигурки",84,"0",null,0,0,0],"BP-8840":["Разное",85,"",null,0,0,0],"VX-228-2500-301":["Разное",87,"#d9d9d6","подбор",0,0,0],"VX-228-2500-306":["Разное",88,"#d9d9d6","подбор",0,0,0],"VX-228-2500-300":["Разное",89,"#d9d9d6","подбор",0,0,0],"BP-8890":["Разное",90,"",null,0,0,0],"BP-8944":["Разное",91,"",null,0,0,0],"VX-228-2500-2012":["Разное",92,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1394":["Разное",94,"#cad1ee","STEP",0,0,0],"BP-3045":["Разное",95,"",null,0,0,0],"VX-228-2500-157":["Разное",96,"#292d33","подбор",0,0,0],"VX-228-2500-293":["Разное",97,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1700":["Разное",98,"#cad1ee","STEP",0,0,0],"VX-228-2500-468":["Разное",99,"#292d33","подбор",0,0,0],"VX-228-2500-475":["Разное",100,"#292d33","подбор",0,0,0],"VX-228-2500-470":["Разное",101,"#292d33","подбор",0,0,0],"VX-228-2500-474":["Разное",102,"#292d33","подбор",0,0,0],"BP-8915":["Разное",103,"",null,0,0,0],"VX-228-2500-1911":["Разное",104,"#d9d9d6","подбор",0,0,0],"VX-228-2500-241":["Разное",105,"#cad1ee","STEP",0,0,0],"VX-228-2500-477":["Разное",106,"#d9d9d6","подбор",0,0,0],"BM-3045":["Разное",107,"",null,0,0,0],"VX-228-2500-1447":["Разное",109,"#d9d9d6","подбор",0,0,0],"44375B":["Разное",110,"47",null,0,0,0],"973P2D":["Минифигурки",111,"15",null,0,0,0],"BL_973PB2346C01":["Минифигурки",112,"321",null,0,0,0],"BL_973PB2680C01":["Минифигурки",113,"212",null,0,0,0],"BP-8813":["Разное",114,"",null,0,0,0],"VX-228-2500-239":["Разное",115,"#cad1ee","STEP",0,0,0],"VX-228-2500-1859":["Разное",116,"#d9d9d6","подбор",0,0,0],"BB1142C01":["Электроника",117,"14",null,0,0,1],"VX-228-2500-230":["Разное",118,"#d9d9d6","подбор",0,0,0],"VX-228-2500-355":["Разное",119,"#d9d9d6","подбор",0,0,0],"BM-3071":["Разное",120,"",null,0,0,0],"VX-228-2500-112":["Разное",121,"#d9d9d6","подбор",0,0,0],"VX-228-2500-294":["Разное",124,"#d9d9d6","подбор",0,0,0],"BP-7621":["Разное",125,"(03)",null,0,0,0],"VX-228-2500-1660":["Тяги и шарниры",126,"#54585a","подбор",0,0,0],"VX-228-2500-1664":["Тяги и шарниры",127,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1665":["Тяги и шарниры",128,"#d9d9d6","подбор",0,0,0],"2739A":["Тяги и шарниры",129,"0",null,0,0,0],"VX-228-2500-289":["Разное",133,"#d9d9d6","подбор",0,0,0],"VX-228-2500-510":["Панели",134,"#d9d9d6","подбор",0,0,0],"VX-228-2500-511":["Панели",135,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2020":["Панели",136,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1727":["Панели",137,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1728":["Панели",138,"#d9d9d6","подбор",0,0,0],"VX-228-2500-513":["Панели",139,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1702":["Панели",140,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1704":["Панели",141,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1705":["Панели",142,"#d9d9d6","подбор",0,0,0],"BE-2632":["Электроника",143,"",null,0,0,0],"VX-228-2500-060":["Штифты",150,"#0055b7","подбор",0,0,0],"VX-228-2500-073":["Штифты",151,"#54585a","подбор",0,0,0],"VX-228-2500-2260":["Штифты",152,"#d22630","STEP",0,0,0],"VX-228-2500-061":["Штифты",153,"#0055b7","подбор",0,0,0],"VX-228-2500-098":["Штифты",154,"#54585a","подбор",0,0,0],"VX-228-2500-2261":["Штифты",155,"#97d700","STEP",0,0,0],"VX-228-2500-154":["Балки и рамы",156,"#d9d9d6","подбор",0,1,0],"VX-228-2500-391":["Балки и рамы",157,"#d9d9d6","подбор",0,1,0],"VX-228-2500-392":["Балки и рамы",158,"#d9d9d6","подбор",0,1,0],"32064C":["Кирпичики и пластины",161,"72",null,0,0,0],"VX-228-2500-328":["Оси и втулки",163,"#54585a","подбор",0,1,0],"VX-228-2500-1916":["Колёса",168,"#d9d9d6","подбор",0,0,0],"VX-228-2500-091":["Оси и втулки",169,"#54585a","подбор",0,1,0],"VX-228-2500-1926":["Колёса",170,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2014":["Панели",171,"#d9d9d6","подбор",0,0,0],"VX-228-2500-520":["Панели",172,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2007":["Панели",173,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2006":["Панели",174,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2004":["Панели",175,"#d9d9d6","подбор",-1,0,0],"VX-228-2500-524":["Панели",176,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1848":["Панели",177,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1849":["Панели",178,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1828":["Панели",179,"#d9d9d6","подбор",0,0,0],"VX-228-2500-117":["Оси и втулки",181,"#b8bdc1","подбор",0,1,0],"BP-7547":["Штифты",182,"",null,0,0,0],"BP-3990":["Оси и втулки",183,"(04)",null,0,1,0],"BP-7003":["Соединители",188,"(02)",null,0,0,0],"BP-7094":["Соединители",189,"(01)",null,0,0,0],"VX-228-2500-062":["Штифты",190,"#0055b7","подбор",0,0,0],"VX-228-2500-093":["Штифты",191,"#54585a","подбор",0,0,0],"BP-7015":["Штифты",192,"",null,0,0,0],"BP-7012":["Штифты",195,"(02)",null,0,0,0],"BP-7013":["Штифты",196,"(09)",null,0,0,0],"VX-228-2500-001":["Балки и рамы",197,"#d9d9d6","подбор",0,1,0],"VX-228-2500-400":["Балки и рамы",198,"#d9d9d6","подбор",0,1,0],"VX-228-2500-401":["Балки и рамы",199,"#d9d9d6","подбор",0,1,0],"VX-228-2500-408":["Балки и рамы",200,"#d9d9d6","подбор",0,1,0],"VX-228-2500-409":["Балки и рамы",201,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2219":["Оси и втулки",202,"#b8bdc1","подбор",0,1,0],"VX-228-2500-080":["Оси и втулки",203,"#54585a","подбор",0,1,0],"VX-228-2500-074":["Оси и втулки",206,"#54585a","подбор",0,1,0],"VX-228-2500-2234":["Оси и втулки",207,"#ffffff","STEP",0,1,0],"VX-228-2500-078":["Оси и втулки",208,"#54585a","подбор",0,1,0],"VX-228-2500-092":["Оси и втулки",209,"#54585a","подбор",0,1,0],"VX-228-2500-1917":["Колёса",212,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2017":["Панели",213,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2220":["Оси и втулки",214,"#b8bdc1","подбор",0,1,0],"VX-228-2500-2100":["Панели",215,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2101":["Панели",216,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2116":["Панели",217,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2015":["Панели",218,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2016":["Панели",219,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2124":["Панели",220,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2125":["Панели",221,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2134":["Панели",222,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2135":["Панели",223,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2009":["Панели",224,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2008":["Панели",225,"#d9d9d6","подбор",0,0,0],"BP-7523A":["Балки и рамы",227,"(01)",null,0,1,0],"VX-228-2500-119":["Оси и втулки",228,"#b8bdc1","подбор",0,1,0],"BP-3991":["Оси и втулки",230,"(01)",null,0,1,0],"BP-7549":["Штифты",232,"",null,0,0,0],"VX-228-2500-089":["Штифты",234,"#54585a","подбор",0,0,0],"32556B":["Штифты",235,"19",null,0,0,0],"BP-7014":["Штифты",236,"",null,0,0,0],"BP-7011":["Штифты",239,"(09)",null,0,0,0],"VX-228-2500-002":["Балки и рамы",240,"#d9d9d6","подбор",0,1,0],"VX-228-2500-141":["Балки и рамы",241,"#e10098","STEP",0,1,0],"VX-228-2500-1141":["Балки и рамы",242,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2221":["Оси и втулки",244,"#b8bdc1","подбор",0,1,0],"VX-228-2500-081":["Оси и втулки",245,"#54585a","подбор",0,1,0],"BP-7089":["Оси и втулки",246,"(19)",null,0,1,0],"BP-8975":["Балки и рамы",247,"",null,0,1,0],"VX-228-2500-075":["Оси и втулки",249,"#54585a","подбор",0,1,0],"VX-228-2500-2236":["Оси и втулки",250,"#ffffff","STEP",0,1,0],"VX-228-2500-094":["Оси и втулки",251,"#00b2b9","STEP",0,1,0],"VX-228-2500-2108":["Панели",252,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2109":["Панели",253,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2161":["Панели",254,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1384":["Колёса",255,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1383":["Колёса",256,"#cad1ee","STEP",0,0,0],"VX-228-2500-120":["Оси и втулки",257,"#b8bdc1","подбор",0,1,0],"BP-7628":["Оси и втулки",259,"(02)",null,0,1,0],"BP-7081":["Балки и рамы",260,"(02)",null,0,1,0],"VX-228-2500-003":["Балки и рамы",261,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1548":["Балки и рамы",262,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1689":["Балки и рамы",263,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2223":["Оси и втулки",265,"#b8bdc1","подбор",0,1,0],"VX-228-2500-082":["Оси и втулки",266,"#54585a","подбор",0,1,0],"BP-7090":["Оси и втулки",269,"(03)",null,0,1,0],"VX-228-2500-076":["Оси и втулки",270,"#54585a","подбор",0,1,0],"VX-228-2500-2238":["Оси и втулки",271,"#ffffff","STEP",0,1,0],"VX-228-2500-079":["Оси и втулки",272,"#54585a","подбор",0,1,0],"VX-228-2500-2003":["Панели",273,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2224":["Оси и втулки",274,"#b8bdc1","подбор",0,1,0],"VX-228-2500-1698":["Панели",275,"#d9d9d6","подбор",0,0,0],"BP-8981":["Балки и рамы",276,"",null,0,1,0],"BP-7524A":["Балки и рамы",278,"(01)",null,0,1,0],"VX-228-2500-121":["Оси и втулки",279,"#b8bdc1","подбор",0,1,0],"VX-228-2500-2120":["Панели",280,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2121":["Панели",281,"#d9d9d6","подбор",0,0,0],"BP-7668":["Панели",282,"(06)",null,0,0,0],"BP-3992":["Оси и втулки",284,"(02)",null,0,1,0],"BP-8873":["Панели",285,"",null,0,0,0],"VX-228-2500-004":["Балки и рамы",286,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1456":["Балки и рамы",287,"#d9d9d6","подбор",0,1,0],"BP-8817":["Балки и рамы",288,"",null,0,1,0],"VX-228-2500-2225":["Оси и втулки",289,"#b8bdc1","подбор",0,1,0],"VX-228-2500-083":["Оси и втулки",290,"#54585a","подбор",0,1,0],"BP-7792":["Балки и рамы",291,"",null,0,0,0],"BP-8976":["Балки и рамы",292,"",null,0,1,0],"VX-228-2500-077":["Оси и втулки",293,"#54585a","подбор",0,1,0],"VX-228-2500-122":["Оси и втулки",295,"#b8bdc1","подбор",0,1,0],"BP-7629":["Оси и втулки",297,"(02)",null,0,1,0],"VX-228-2500-005":["Балки и рамы",298,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1110":["Балки и рамы",299,"#d9d9d6","подбор",0,1,0],"VX-228-2500-323":["Балки и рамы",300,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2226":["Оси и втулки",301,"#b8bdc1","подбор",0,1,0],"BP-8980":["Балки и рамы",302,"",null,0,1,0],"BP-7525A":["Балки и рамы",304,"(01)",null,0,1,0],"VX-228-2500-123":["Оси и втулки",305,"#b8bdc1","подбор",0,1,0],"BP-8816":["Панели",306,"",null,0,0,0],"BP-7020":["Панели",307,"",null,0,0,0],"BP-7019":["Панели",308,"",null,0,0,0],"BP-3993":["Оси и втулки",310,"(01)",null,0,1,0],"BP-8875":["Панели",311,"",null,0,0,0],"BP-8989":["Балки и рамы",312,"",null,0,1,0],"VX-228-2500-006":["Балки и рамы",313,"#d9d9d6","подбор",0,1,0],"VX-228-2500-153":["Балки и рамы",314,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2227":["Оси и втулки",315,"#b8bdc1","подбор",0,1,0],"BP-8986":["Балки и рамы",316,"",null,0,1,0],"BP-7794":["Балки и рамы",317,"",null,0,0,0],"BP-8977":["Балки и рамы",318,"",null,0,1,0],"VX-228-2500-124":["Оси и втулки",319,"#b8bdc1","подбор",0,1,0],"BP-7630":["Оси и втулки",321,"(02)",null,0,1,0],"BP-7054":["Передачи",323,"(03)",null,8,0,0],"VX-228-2500-2180":["Передачи",324,"#898d8d","подбор",8,0,0],"VX-228-2500-007":["Балки и рамы",326,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2228":["Оси и втулки",327,"#b8bdc1","подбор",0,1,0],"BP-7091":["Оси и втулки",329,"(03)",null,0,1,0],"VX-228-2500-2010":["Панели",330,"#d9d9d6","подбор",0,0,0],"BP-8979":["Балки и рамы",331,"",null,0,1,0],"BP-7526A":["Балки и рамы",333,"(01)",null,0,1,0],"VX-228-2500-260":["Оси и втулки",334,"#b8bdc1","подбор",0,1,0],"BP-3994":["Оси и втулки",336,"(02)",null,0,1,0],"BP-8990":["Балки и рамы",337,"",null,0,1,0],"VX-228-2500-008":["Балки и рамы",338,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2229":["Оси и втулки",339,"#b8bdc1","подбор",0,1,0],"BP-7795":["Балки и рамы",340,"",null,0,1,0],"BP-8978":["Балки и рамы",341,"",null,0,1,0],"VX-228-2500-261":["Оси и втулки",342,"#b8bdc1","подбор",0,1,0],"BP-7631":["Оси и втулки",344,"(02)",null,0,1,0],"VX-228-2500-009":["Балки и рамы",345,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2230":["Оси и втулки",346,"#b8bdc1","подбор",0,1,0],"BP-9312":["Балки и рамы",347,"",null,0,1,0],"BP-7527A":["Балки и рамы",349,"(01)",null,0,1,0],"VX-228-2500-262":["Оси и втулки",350,"#b8bdc1","подбор",0,1,0],"BP-8874":["Панели",351,"",null,0,0,0],"BP-7018":["Панели",352,"",null,0,0,0],"BP-7017":["Панели",353,"",null,0,0,0],"BP-3995":["Оси и втулки",355,"",null,0,1,0],"BP-8991":["Балки и рамы",358,"",null,0,1,0],"VX-228-2500-010":["Балки и рамы",359,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2231":["Оси и втулки",360,"#b8bdc1","подбор",0,1,0],"BP-8987":["Балки и рамы",361,"",null,0,1,0],"BP-7796":["Балки и рамы",362,"",null,0,1,0],"BP-8993":["Балки и рамы",363,"",null,0,1,0],"VX-228-2500-263":["Оси и втулки",364,"#b8bdc1","подбор",0,1,0],"BP-7053":["Передачи",366,"(02)",null,12,0,0],"BP-7632":["Оси и втулки",369,"(02)",null,0,1,0],"VX-228-2500-213":["Передачи",370,"#898d8d","подбор",12,0,0],"VX-228-2500-250":["Передачи",371,"#0077c8","STEP",12,0,0],"VX-228-2500-463":["Передачи",372,"#898d8d","подбор",12,0,0],"VX-228-2500-011":["Балки и рамы",373,"#d9d9d6","подбор",0,1,0],"VX-228-2500-2232":["Оси и втулки",374,"#b8bdc1","подбор",0,1,0],"BP-9313":["Балки и рамы",375,"",null,0,1,0],"BP-7021":["Балки и рамы",377,"(01)",null,0,1,0],"VX-228-2500-012":["Балки и рамы",378,"#d9d9d6","подбор",0,1,0],"BP-7797":["Балки и рамы",379,"",null,0,1,0],"BP-8992":["Балки и рамы",380,"",null,0,1,0],"VX-228-2500-264":["Оси и втулки",381,"#b8bdc1","подбор",0,1,0],"VX-228-2500-013":["Балки и рамы",382,"#d9d9d6","подбор",0,1,0],"VX-228-2500-461":["Передачи",383,"#898d8d","подбор",15,0,0],"BP-7528":["Балки и рамы",385,"(01)",null,0,1,0],"BP-7798":["Балки и рамы",386,"",null,0,1,0],"VX-228-2500-265":["Оси и втулки",387,"#b8bdc1","подбор",0,1,0],"VX-228-2500-2181":["Передачи",389,"#898d8d","подбор",16,0,0],"VX-228-2500-014":["Балки и рамы",391,"#d9d9d6","подбор",0,1,0],"VX-228-2500-266":["Оси и втулки",392,"#b8bdc1","подбор",0,1,0],"VX-228-2500-244":["Передачи",393,"#898d8d","подбор",18,0,0],"VX-228-2500-015":["Балки и рамы",394,"#d9d9d6","подбор",0,1,0],"VX-228-2500-267":["Оси и втулки",395,"#b8bdc1","подбор",0,1,0],"BP-7048":["Передачи",397,"(07)",null,20,0,0],"32198A":["Передачи",398,"19",null,20,0,0],"VX-228-2500-016":["Балки и рамы",399,"#d9d9d6","подбор",0,1,0],"VX-228-2500-268":["Оси и втулки",400,"#b8bdc1","подбор",0,1,0],"VX-228-2500-246":["Передачи",401,"#898d8d","подбор",23,0,0],"VX-228-2500-269":["Оси и втулки",402,"#b8bdc1","подбор",0,1,0],"3650C":["Передачи",403,"71",null,24,0,0],"VX-228-2500-227":["Передачи",404,"#0077c8","STEP",24,0,0],"VX-228-2500-251":["Передачи",405,"#0077c8","STEP",24,0,0],"VX-228-2500-2182":["Передачи",406,"#898d8d","подбор",24,0,0],"VX-228-2500-2191":["Передачи",407,"#898d8d","подбор",24,0,0],"BP-7047":["Передачи",408,"(03)",null,24,0,0],"3648B":["Передачи",409,"72",null,24,0,0],"VX-228-2500-462":["Передачи",411,"#898d8d","подбор",36,0,0],"BP-7046":["Передачи",413,"(02)",null,36,0,0],"VX-228-2500-214":["Передачи",414,"#898d8d","подбор",36,0,0],"VX-228-2500-451":["Передачи",415,"#898d8d","подбор",36,0,0],"VX-228-2500-252":["Передачи",416,"#0077c7","STEP",36,0,0],"VX-228-2500-218":["Передачи",417,"#898d8d","подбор",36,0,0],"VX-228-2500-202":["Передачи",418,"#54585a","подбор",36,0,0],"BP-7045":["Передачи",419,"(01)",null,40,0,0],"VX-228-2500-228":["Передачи",422,"#898d8d","подбор",48,0,0],"VX-228-2500-253":["Передачи",423,"#0077c8","STEP",48,0,0],"VX-228-2500-229":["Передачи",424,"#898d8d","подбор",48,0,0],"39367PB01":["Колёса",425,"0",null,0,0,0],"BP-7229":["Колёса",426,"",null,0,0,0],"BP-7228":["Колёса",427,"",null,0,0,0],"VX-228-2500-215":["Передачи",428,"#898d8d","подбор",60,0,0],"VX-228-2500-247":["Передачи",429,"#898d8d","подбор",60,0,0],"VX-228-2500-254":["Передачи",430,"#0077c8","STEP",60,0,0],"BP-8893":["Колёса",431,"",null,0,0,0],"VX-228-2500-319":["Колёса",432,"#d9d9d6","подбор",0,0,0],"VX-228-2500-318":["Колёса",433,"#d9d9d6","подбор",0,0,0],"VX-228-2500-285":["Панели",434,"#d9d9d6","подбор",0,0,0],"VX-228-2500-286":["Панели",435,"#d9d9d6","подбор",0,0,0],"BP-8891":["Передачи",436,"",null,-1,0,0],"BP-8888":["Передачи",437,"",null,-1,0,0],"VX-228-2500-2021":["Панели",438,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2022":["Панели",439,"#d9d9d6","подбор",0,0,0],"VX-228-2500-287":["Панели",440,"#d9d9d6","подбор",0,0,0],"BP-7623":["Колёса",441,"(02)",null,0,0,0],"BP-8892":["Колёса",442,"",null,0,0,0],"BP-6924":["Панели",443,"",null,0,0,0],"VX-228-2500-2013":["Панели",444,"#d9d9d6","подбор",0,0,0],"BP-8894":["Колёса",445,"",null,0,0,0],"BP-6929":["Панели",446,"",null,0,0,0],"VX-228-2500-297":["Колёса",447,"#d9d9d6","подбор",0,0,0],"VX-228-2500-086":["Штифты",448,"#54585a","подбор",0,0,0],"VX-228-2500-090":["Штифты",449,"#54585a","подбор",0,0,0],"VX-228-2500-084":["Штифты",450,"#54585a","подбор",0,0,0],"VX-228-2500-2258":["Штифты",451,"#e10098","STEP",0,0,0],"VX-228-2500-087":["Штифты",452,"#54585a","подбор",0,0,0],"VX-228-2500-085":["Штифты",453,"#54585a","подбор",0,0,0],"VX-228-2500-097":["Штифты",454,"#54585a","подбор",0,0,0],"BP-6923":["Панели",455,"",null,0,0,0],"BE-1624":["Электроника",458,"",null,0,0,0],"BE-5166":["Электроника",459,"",null,0,0,0],"VX-228-2560":["Электроника",461,"#54585a","STEP",0,0,0],"BE-9262":["Электроника",462,"",null,0,0,0],"BE-3571":["Электроника",463,"",null,0,0,0],"VX-228-2500-130":["Соединители",466,"#6c6e68","подбор",0,0,0],"VX-228-2500-129":["Соединители",467,"#6c6e68","подбор",0,0,0],"VX-228-2500-2288":["Соединители",468,"#d22630","STEP",0,0,0],"VX-228-2500-279":["Соединители",469,"#6c6e68","подбор",0,0,0],"VX-228-2500-1254":["Соединители",470,"#6c6e68","подбор",0,0,0],"VX-228-2500-1255":["Соединители",471,"#6c6e68","подбор",0,0,0],"BE-1601":["Электроника",472,"",null,0,0,0],"VX-228-2500-270":["Соединители",473,"#6c6e68","подбор",0,0,0],"VX-228-2500-272":["Соединители",474,"#6c6e68","подбор",0,0,0],"BE-9225":["Электроника",476,"",null,0,0,0],"VX-228-2500-1251":["Соединители",477,"#6c6e68","подбор",0,0,0],"VX-228-2500-1250":["Соединители",478,"#6c6e68","подбор",0,0,0],"3023B":["Кирпичики и пластины",480,"71",null,0,0,0],"VX-228-2500-133":["Соединители",482,"#6c6e68","подбор",0,0,0],"VX-228-2500-135":["Соединители",483,"#6c6e68","подбор",0,0,0],"VX-228-2500-128":["Соединители",484,"#6c6e68","подбор",0,0,0],"VX-228-2500-283":["Соединители",485,"#6c6e68","подбор",0,0,0],"VX-228-2500-131":["Соединители",486,"#6c6e68","подбор",0,0,0],"VX-228-2500-132":["Соединители",487,"#6c6e68","подбор",0,0,0],"VX-228-2500-2296":["Соединители",488,"#004c97","STEP",0,0,0],"VX-228-2500-136":["Соединители",489,"#6c6e68","подбор",0,0,0],"VX-228-2500-134":["Соединители",490,"#6c6e68","подбор",0,0,0],"VX-228-2500-2295":["Соединители",491,"#ffcd00","STEP",0,0,0],"VX-228-2500-137":["Соединители",492,"#6c6e68","подбор",0,0,0],"VX-228-2500-372":["Соединители",493,"#6c6e68","подбор",0,0,0],"VX-228-2500-371":["Соединители",494,"#6c6e68","подбор",0,0,0],"VX-228-2500-368":["Соединители",495,"#6c6e68","подбор",0,0,0],"BM-R-1009":["Соединители",496,"",null,0,0,0],"BM-R-1003":["Соединители",497,"",null,0,0,0],"BM-R-1001":["Соединители",498,"",null,0,0,0],"VX-228-2500-274":["Соединители",499,"#6c6e68","подбор",0,0,0],"VX-228-2500-271":["Соединители",500,"#6c6e68","подбор",0,0,0],"VX-228-2500-277":["Соединители",501,"#6c6e68","подбор",0,0,0],"VX-228-2500-220":["Соединители",502,"#6c6e68","подбор",0,0,0],"BE-2257":["Электроника",503,"",null,0,0,0],"BE-9254":["Электроника",504,"",null,0,0,0],"VX-228-2500-1253":["Соединители",508,"#6c6e68","подбор",0,0,0],"VX-228-2500-1258":["Соединители",510,"#6c6e68","подбор",0,0,0],"BP-7016":["Штифты",511,"",null,0,0,0],"VX-228-2500-017":["Балки и рамы",512,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1485":["Балки и рамы",513,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1486":["Балки и рамы",514,"#d9d9d6","подбор",0,1,0],"VX-228-2500-406":["Балки и рамы",515,"#d9d9d6","подбор",0,1,0],"VX-228-2500-407":["Балки и рамы",516,"#d9d9d6","подбор",0,1,0],"VX-228-2500-140":["Балки и рамы",517,"#25282a","STEP",0,1,0],"VX-228-2500-1140":["Балки и рамы",518,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1925":["Балки и рамы",519,"#d9d9d6","подбор",0,1,0],"VX-228-2500-412":["Балки и рамы",520,"#d9d9d6","подбор",0,1,0],"VX-228-2500-413":["Балки и рамы",521,"#d9d9d6","подбор",0,1,0],"4032A":["Кирпичики и пластины",522,"322",null,0,0,0],"VX-228-2500-018":["Балки и рамы",524,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1189":["Балки и рамы",525,"#d9d9d6","подбор",0,1,0],"VX-228-2500-145":["Балки и рамы",526,"#d9d9d6","подбор",0,1,0],"VX-228-2500-019":["Балки и рамы",527,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1240":["Балки и рамы",528,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1199":["Балки и рамы",529,"#d9d9d6","подбор",0,1,0],"3709B":["Кирпичики и пластины",530,"71",null,0,0,0],"BP-8985":["Балки и рамы",531,"",null,0,1,0],"VX-228-2500-020":["Балки и рамы",532,"#d9d9d6","подбор",0,1,0],"VX-228-2500-322":["Балки и рамы",533,"#d9d9d6","подбор",0,1,0],"VX-228-2500-021":["Балки и рамы",534,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1556":["Балки и рамы",535,"#d9d9d6","подбор",0,1,0],"VX-228-2500-022":["Балки и рамы",537,"#d9d9d6","подбор",0,1,0],"VX-228-2500-023":["Балки и рамы",538,"#d9d9d6","подбор",0,1,0],"BP-8974":["Балки и рамы",540,"",null,0,1,0],"VX-228-2500-024":["Балки и рамы",541,"#d9d9d6","подбор",0,1,0],"VX-228-2500-025":["Балки и рамы",542,"#d9d9d6","подбор",0,1,0],"VX-228-2500-206":["Балки и рамы",543,"#d9d9d6","подбор",0,1,0],"VX-228-2500-026":["Балки и рамы",544,"#d9d9d6","подбор",0,1,0],"VX-228-2500-027":["Балки и рамы",545,"#d9d9d6","подбор",0,1,0],"BP-8988":["Балки и рамы",546,"",null,0,1,0],"VX-228-2500-028":["Балки и рамы",547,"#d9d9d6","подбор",0,1,0],"VX-228-2500-029":["Балки и рамы",549,"#d9d9d6","подбор",0,1,0],"VX-228-2500-030":["Балки и рамы",550,"#d9d9d6","подбор",0,1,0],"BM-R-1008":["Соединители",551,"",null,0,0,0],"BM-R-1004":["Соединители",552,"",null,0,0,0],"BP-7550":["Штифты",553,"",null,0,0,0],"VX-228-2500-1268":["Балки и рамы",557,"#d9d9d6","подбор",0,1,0],"VX-228-2500-192":["Соединители",566,"#54585a","подбор",0,0,0],"BP-8000":["Колёса",571,"(02)",null,0,0,0],"BP-7007":["Соединители",572,"(02)",null,0,0,0],"BP-7029":["Соединители",573,"(02)",null,0,0,0],"BP-7030":["Соединители",574,"(02)",null,0,0,0],"VX-228-2500-126":["Соединители",575,"#6c6e68","подбор",0,0,0],"BP-7028":["Соединители",576,"",null,0,0,0],"VX-228-2500-127":["Соединители",577,"#6c6e68","подбор",0,0,0],"BP-7027":["Соединители",578,"(02)",null,0,0,0],"BP-7050":["Передачи",580,"(01)",null,-1,0,0],"VX-228-2500-219":["Передачи",581,"#898d8d","подбор",-1,0,0],"VX-228-3014":["Электроника",583,"#bfbfbf","STEP",0,0,0],"VX-228-3010":["Электроника",586,"#bfbfbf","STEP",0,0,0],"BE-1149":["Электроника",589,"",null,0,0,0],"VX-228-2677":["Электроника",590,"#c0c0c0","STEP",0,0,0],"VX-228-3011":["Электроника",591,"#bfbfbf","STEP",0,0,0],"VX-228-7106":["Электроника",592,"#54585a","STEP",0,0,0],"37316C01":["Электроника",593,"0",null,0,0,1],"37312C01":["Электроника",595,"0",null,0,0,1],"VX-228-3012":["Электроника",596,"#bfbfbf","STEP",0,0,0],"37308C01":["Электроника",598,"0",null,0,0,1],"MS1042":["Электроника",600,"15",null,0,0,0],"MS1034":["Электроника",601,"15",null,0,0,0],"BE-5147":["Электроника",602,"",null,0,0,0],"BE-1534":["Электроника",603,"",null,0,0,0],"VX-228-7082":["Электроника",604,"#54585a","STEP",0,0,0],"BE-3569":["Электроника",605,"",null,0,0,0],"VX-228-2500-114":["Оси и втулки",608,"#b8bdc1","подбор",0,0,0],"VX-228-2500-1472":["Передачи",609,"#898d8d","подбор",-1,0,0],"VX-228-2500-1473":["Передачи",610,"#898d8d","подбор",0,0,0],"VX-228-2500-1454":["Передачи",611,"#898d8d","подбор",-1,0,0],"BE-1157":["Электроника",612,"",null,0,0,0],"BE-3588":["Электроника",613,"",null,0,0,0],"BE-1536":["Электроника",614,"",null,0,0,0],"98138P0K":["Кирпичики и пластины",615,"15",null,0,0,0],"98138PX6":["Кирпичики и пластины",616,"0",null,0,0,0],"3069B":["Кирпичики и пластины",617,"72",null,0,0,0],"BP-7023":["Оси и втулки",618,"(01)",null,0,0,0],"VX-228-2500-2011":["Соединители",620,"#6c6e68","подбор",0,0,0],"VX-228-2500-1436":["Панели",621,"#d9d9d6","подбор",0,0,0],"BP-6915":["Панели",622,"(02)",null,0,0,0],"VX-228-2500-1445":["Панели",623,"#d9d9d6","подбор",0,0,0],"BP-6916":["Панели",624,"(02)",null,0,0,0],"VX-228-2500-259":["Соединители",625,"#6c6e68","подбор",0,0,0],"BP-7004":["Соединители",626,"(01)",null,0,0,0],"VX-228-2500-507":["Панели",627,"#d9d9d6","подбор",0,0,0],"BE-1537":["Электроника",628,"",null,0,0,0],"BP-7005":["Соединители",629,"(02)",null,0,0,0],"VX-228-2500-509":["Панели",630,"#d9d9d6","подбор",0,0,0],"14769PB209":["Кирпичики и пластины",632,"15",null,0,0,0],"BP-7079":["Балки и рамы",634,"(04)",null,0,0,0],"VX-228-2500-1951":["Колёса",635,"#292d33","подбор",0,0,0],"VX-228-2500-304":["Панели",636,"#d9d9d6","подбор",0,0,0],"VX-228-2500-305":["Панели",637,"#d9d9d6","подбор",0,0,0],"VX-228-2500-031":["Панели",638,"#d9d9d6","подбор",0,0,0],"BP-6911":["Панели",639,"(02)",null,0,0,0],"VX-228-2500-1357":["Панели",640,"#d9d9d6","подбор",0,0,0],"VX-228-2500-032":["Панели",641,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1245":["Панели",642,"#d9d9d6","подбор",0,0,0],"BP-6906":["Панели",643,"(02)",null,0,0,0],"BP-6912":["Панели",644,"(02)",null,0,0,0],"VX-228-2500-034":["Панели",645,"#d9d9d6","подбор",0,0,0],"BP-6902":["Панели",646,"(02)",null,0,0,0],"BP-6907":["Панели",647,"(02)",null,0,0,0],"VX-228-2500-035":["Панели",648,"#d9d9d6","подбор",0,0,0],"BP-6917":["Панели",649,"(02)",null,0,0,0],"VX-228-2500-036":["Панели",650,"#d9d9d6","подбор",0,0,0],"BP-6908":["Панели",651,"(02)",null,0,0,0],"VX-228-2500-1600":["Панели",652,"#d9d9d6","подбор",0,1,0],"VX-228-2500-037":["Панели",653,"#d9d9d6","подбор",0,0,0],"VX-228-2500-038":["Панели",654,"#d9d9d6","подбор",0,0,0],"BP-7001":["Соединители",655,"(02)",null,0,0,0],"BP-7002":["Соединители",656,"(01)",null,0,0,0],"BP-6927":["Панели",657,"(02)",null,0,0,0],"BP-6925":["Панели",658,"(02)",null,0,0,0],"BE-1553":["Электроника",659,"",null,0,0,0],"BP-8982":["Балки и рамы",660,"",null,0,1,0],"VX-228-2500-147":["Балки и рамы",661,"#d9d9d6","подбор",0,1,0],"VX-228-2500-148":["Балки и рамы",662,"#d9d9d6","подбор",0,1,0],"VX-228-2500-149":["Балки и рамы",663,"#d9d9d6","подбор",0,1,0],"VX-228-2500-156":["Балки и рамы",664,"#d9d9d6","подбор",0,1,0],"VX-228-2500-146":["Балки и рамы",665,"#d9d9d6","подбор",0,1,0],"VX-228-2500-161":["Балки и рамы",666,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1159":["Балки и рамы",667,"#d9d9d6","подбор",0,1,0],"BP-7077":["Балки и рамы",669,"(02)",null,0,0,0],"VX-228-2500-144":["Балки и рамы",670,"#d9d9d6","подбор",0,1,0],"VX-228-2500-150":["Балки и рамы",671,"#d9d9d6","подбор",0,1,0],"BP-8815":["Балки и рамы",672,"",null,0,0,0],"BP-8814":["Балки и рамы",674,"",null,0,0,0],"BP-7078":["Балки и рамы",676,"(03)",null,0,0,0],"BP-7073":["Балки и рамы",677,"",null,0,0,0],"BP-7074":["Балки и рамы",680,"(01)",null,0,0,0],"VX-228-2500-1952":["Колёса",681,"#292d33","подбор",0,0,0],"VX-228-2500-1957":["Колёса",682,"#292d33","подбор",0,0,0],"VX-228-2500-040":["Панели",683,"#d9d9d6","подбор",0,0,0],"VX-228-2500-042":["Панели",684,"#d9d9d6","подбор",0,0,0],"VX-228-2500-2018":["Панели",685,"#d9d9d6","подбор",0,0,0],"VX-228-2500-043":["Панели",686,"#d9d9d6","подбор",0,0,0],"VX-228-2500-044":["Панели",687,"#d9d9d6","подбор",0,0,0],"VX-228-2500-045":["Панели",688,"#d9d9d6","подбор",0,0,0],"VX-228-2500-046":["Панели",689,"#d9d9d6","подбор",0,0,0],"VX-228-2500-151":["Балки и рамы",690,"#d9d9d6","подбор",0,1,0],"BP-7076":["Балки и рамы",692,"",null,0,0,0],"BP-7075":["Балки и рамы",694,"(02)",null,0,0,0],"VX-228-2500-2001":["Балки и рамы",695,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1958":["Колёса",696,"#292d33","подбор",0,0,0],"BP-6918":["Панели",697,"(02)",null,0,0,0],"BP-8819":["Панели",698,"",null,0,0,0],"BP-7639":["Панели",699,"(01)",null,0,0,0],"BP-6903":["Панели",700,"(02)",null,0,0,0],"BP-7638":["Панели",701,"(01)",null,0,0,0],"BP-7049":["Передачи",702,"(02)",null,-1,0,0],"VX-228-2500-1601":["Балки и рамы",703,"#d9d9d6","подбор",0,1,0],"VX-228-2500-152":["Балки и рамы",706,"#d9d9d6","подбор",0,1,0],"VX-228-2500-1956":["Колёса",707,"#292d33","подбор",0,0,0],"VX-228-2500-2000":["Панели",708,"#d9d9d6","подбор",0,0,0],"VX-228-2500-203":["Панели",709,"#d9d9d6","подбор",0,0,0],"VX-228-2500-051":["Панели",710,"#d9d9d6","подбор",0,0,0],"BP-6926":["Панели",711,"(02)",null,0,0,0],"VX-228-2500-478":["Балки и рамы",713,"#d9d9d6","подбор",0,1,0],"BP-8994":["Балки и рамы",714,"",null,0,1,0],"VX-228-2500-1955":["Колёса",715,"#292d33","подбор",0,0,0],"VX-228-2500-1954":["Колёса",716,"#292d33","подбор",0,0,0],"VX-228-2500-1117":["Панели",717,"#d9d9d6","подбор",0,0,0],"BP-6913":["Панели",718,"(02)",null,0,0,0],"BP-6909":["Панели",720,"(02)",null,0,0,0],"BP-6904":["Панели",721,"(02)",null,0,0,0],"BP-6910":["Панели",722,"(02)",null,0,0,0],"BP-6921":["Панели",723,"(02)",null,0,0,0],"BP-6905":["Панели",724,"(02)",null,0,0,0],"VX-228-2500-059":["Панели",725,"#d9d9d6","подбор",0,0,0],"VX-228-2500-205":["Панели",726,"#d9d9d6","подбор",0,0,0],"BP-6914":["Панели",728,"(02)",null,0,0,0],"BP-6922":["Панели",729,"(02)",null,0,0,0],"VX-228-2500-1381":["Панели",730,"#d9d9d6","подбор",0,0,0],"BP-6919":["Панели",732,"(02)",null,0,0,0],"BP-6920":["Панели",733,"(02)",null,0,0,0],"BP-7637":["Панели",734,"(01)",null,0,0,0],"BP-6928":["Панели",735,"(02)",null,0,0,0],"VX-228-2500-1270":["Панели",737,"#d9d9d6","подбор",0,0,0],"BP-8965":["Панели",738,"",null,0,0,0],"BP-7772":["Панели",741,"(06)",null,0,0,0],"VX-228-2500-209":["Колёса",742,"#292d33","подбор",0,0,0],"VX-228-2500-210":["Колёса",743,"#292d33","подбор",0,0,0],"VX-228-2500-175":["Соединители",744,"#54585a","подбор",0,0,0],"BP-8850":["Колёса",745,"",null,0,0,0],"BP-7120":["Колёса",746,"(02)",null,0,0,0],"VX-228-2500-212":["Колёса",747,"#292d33","подбор",0,0,0],"BP-8100":["Колёса",748,"(02)",null,0,0,0],"BP-8919":["Колёса",749,"",null,0,0,0],"VX-228-2500-178":["Соединители",750,"#54585a","подбор",0,0,0],"VX-228-2500-207":["Колёса",751,"#292d33","подбор",0,0,0],"BP-7080":["Балки и рамы",752,"(01)",null,0,1,0],"BP-7022":["Балки и рамы",753,"(02)",null,0,1,0],"VX-228-2500-290":["Панели",754,"#d9d9d6","подбор",0,0,0],"VX-228-2500-291":["Панели",755,"#d9d9d6","подбор",0,0,0],"VX-228-2500-292":["Панели",756,"#d9d9d6","подбор",0,0,0],"BP-8878":["Панели",757,"",null,0,0,0],"VX-228-2500-170":["Соединители",758,"#54585a","подбор",0,0,0],"VX-228-2500-317":["Панели",759,"#d9d9d6","подбор",0,0,0],"VX-228-2500-315":["Панели",760,"#d9d9d6","подбор",0,0,0],"VX-228-2500-316":["Панели",761,"#d9d9d6","подбор",0,0,0],"VX-228-2500-309":["Панели",762,"#d9d9d6","подбор",0,0,0],"VX-228-2500-308":["Панели",763,"#d9d9d6","подбор",0,0,0],"VX-228-2500-307":["Панели",764,"#d9d9d6","подбор",0,0,0],"VX-228-2500-302":["Панели",765,"#d9d9d6","подбор",0,0,0],"VX-228-2500-171":["Соединители",766,"#54585a","подбор",0,0,0],"BP-7600":["Балки и рамы",767,"(02)",null,0,0,0],"VX-228-2500-216":["Передачи",768,"#cad1ee","STEP",-1,0,0],"VX-228-2500-172":["Соединители",769,"#54585a","подбор",0,0,0],"VX-228-2500-1109":["Соединители",770,"#54585a","подбор",0,0,0],"BP-8995":["Балки и рамы",773,"",null,0,1,0],"VX-228-2500-198":["Панели",774,"#d9d9d6","подбор",0,0,0],"VX-228-2500-194":["Оси и втулки",775,"#54585a","подбор",0,0,0],"VX-228-2500-125":["Оси и втулки",776,"#54585a","подбор",0,1,0],"VX-228-2500-191":["Оси и втулки",778,"#54585a","подбор",0,0,0],"32123A":["Оси и втулки",779,"14",null,0,0,0],"BP-7024":["Оси и втулки",780,"(12)",null,0,0,0],"VX-228-2500-200":["Оси и втулки",781,"#54585a","подбор",0,0,0],"VX-228-2500-197":["Оси и втулки",782,"#54585a","подбор",0,0,0],"VX-228-2604":["Электроника",783,"#54585a","STEP",0,0,0],"55422C01":["Электроника",785,"14",null,0,0,1],"VX-228-7045":["Электроника",786,"#54585a","STEP",0,0,0],"BE-2260":["Электроника",787,"",null,0,0,0],"BE-5161":["Электроника",788,"",null,0,0,0],"BE-3582":["Электроника",789,"",null,0,0,0],"BE-2116":["Электроника",790,"",null,0,0,0],"BE-3579":["Электроника",791,"",null,0,0,0],"BE-9523":["Электроника",793,"",null,0,0,0],"BP-7006":["Штифты",794,"(01)",null,0,0,0],"BP-7553":["Штифты",795,"",null,0,0,0],"BE-3581":["Электроника",796,"",null,0,0,0],"VX-228-2500-232":["Передачи",801,"#898d8d","подбор",0,0,0],"VX-228-2500-472":["Балки и рамы",802,"#d9d9d6","подбор",0,1,0],"VX-228-2500-233":["Передачи",803,"#898d8d","подбор",0,0,0],"VX-228-2500-471":["Балки и рамы",804,"#d9d9d6","подбор",0,1,0],"VX-228-2500-235":["Передачи",805,"#898d8d","подбор",0,0,0],"VX-228-2500-236":["Передачи",806,"#898d8d","подбор",0,0,0],"VX-228-2500-237":["Передачи",807,"#898d8d","подбор",0,0,0],"VX-228-2500-298":["Балки и рамы",808,"#d9d9d6","подбор",0,1,0],"6538B":["Оси и втулки",816,"0",null,0,0,0],"BP-7099":["Оси и втулки",818,"(02)",null,0,0,0],"BE-1416":["Электроника",820,"",null,0,0,0],"BE-3720":["Электроника",821,"",null,0,0,0],"BE-5168":["Электроника",822,"",null,0,0,0],"VX-228-2621":["Электроника",823,"#787f85","STEP",0,0,0],"BE-9529":["Электроника",824,"",null,0,0,0],"BE-9528":["Электроника",825,"",null,0,0,0],"BE-1146":["Электроника",826,"",null,0,0,0],"VX-228-2500-168":["Оси и втулки",827,"#cad1ee","STEP",0,1,0],"BP-7010":["Штифты",828,"(07)",null,0,0,0],"BP-7548":["Штифты",829,"",null,0,0,0],"BE-1152":["Электроника",830,"",null,0,0,0],"BE-9520":["Электроника",831,"",null,0,0,0],"BP-7096":["Штифты",832,"(01)",null,0,0,0],"BE-1165":["Электроника",833,"",null,0,0,0],"BP-7009":["Штифты",834,"(04)",null,0,0,0],"VX-228-2500-1960-132":["Колёса",835,"#25282a","STEP",0,0,0],"BE-1148":["Электроника",836,"",null,0,0,0],"VX-228-2500-1413":["Передачи",837,"#898d8d","подбор",0,0,0],"BE-1158":["Электроника",839,"",null,0,0,0],"BP-3976":["Балки и рамы",841,"(01)",null,0,0,0],"BP-7620":["Балки и рамы",843,"(01)",null,0,1,0],"VX-228-2500-1960":["Колёса",844,"#ffffff","STEP",0,0,0],"BP-8818":["Балки и рамы",846,"",null,0,0,0],"VX-228-2500-1961-134":["Колёса",847,"#25282a","STEP",0,0,0],"VX-228-2500-163":["Передачи",848,"#898d8d","подбор",0,0,0],"VX-228-2500-1961":["Колёса",849,"#ffffff","STEP",0,0,0],"BP-8943":["Колёса",851,"",null,0,0,0],"VX-228-2500-164":["Передачи",852,"#898d8d","подбор",0,0,0],"VX-228-2500-165":["Передачи",853,"#898d8d","подбор",0,0,0],"BP-7095":["Передачи",854,"",null,0,0,0],"VX-228-2500-166":["Передачи",855,"#898d8d","подбор",0,0,0],"VX-228-2500-099":["Штифты",856,"#54585a","подбор",0,0,0],"BP-3960":["Колёса",857,"(02)",null,0,0,0],"BP-3961":["Колёса",858,"(02)",null,0,0,0],"VX-228-2500-296":["Колёса",859,"#292d33","подбор",0,0,0],"VX-228-2500-295":["Колёса",860,"#292d33","подбор",0,0,0],"BP-8984":["Штифты",861,"",null,0,0,0],"BP-8983":["Штифты",862,"",null,0,0,0],"BP-7093":["Штифты",863,"(01)",null,0,0,0],"VX-228-2500-1853":["Штифты",864,"#54585a","подбор",0,0,0],"VX-228-2500-158":["Соединители",865,"#6c6e68","подбор",0,0,0],"VX-228-2500-143":["Оси и втулки",868,"#b8bdc1","подбор",0,1,0],"BE-1147":["Электроника",869,"",null,0,0,0],"VX-228-2780":["Электроника",874,"",null,0,0,0],"BE-5158":["Электроника",875,"",null,0,0,0],"BP-7788":["Электроника",876,"",null,0,0,0],"VX-228-2530":["Электроника",877,"#545858","STEP",0,0,0],"VX-228-3530":["Электроника",879,"#0055c5","STEP",0,0,0],"VX-228-2500-063":["Соединители",880,"#54585a","подбор",0,0,0],"VX-228-2500-2268":["Соединители",881,"#ffcd00","STEP",0,0,0],"VX-228-2500-109":["Соединители",882,"#54585a","подбор",0,0,0],"VX-228-2500-064":["Соединители",883,"#54585a","подбор",0,0,0],"VX-228-2500-2269":["Соединители",884,"#004c97","STEP",0,0,0],"BE-1153":["Электроника",885,"",null,0,0,0],"BP-8904":["Электроника",886,"",null,0,0,0],"VX-228-2500-065":["Соединители",887,"#54585a","подбор",0,0,0],"VX-228-2500-066":["Соединители",889,"#54585a","подбор",0,0,0],"VX-228-2500-2271":["Соединители",890,"#ff671f","STEP",0,0,0],"BE-1133":["Электроника",891,"",null,0,0,0],"VX-228-2500-067":["Соединители",892,"#54585a","подбор",0,0,0],"VX-228-2500-069":["Соединители",893,"#54585a","подбор",0,0,0],"VX-228-2500-070":["Соединители",894,"#54585a","подбор",0,0,0],"VX-228-2500-072":["Соединители",895,"#54585a","подбор",0,0,0],"VX-228-2500-1934":["Соединители",896,"#cad1ee","STEP",0,0,0],"VX-228-2500-1061":["Соединители",897,"#54585a","подбор",0,0,0],"BP-9126":["Колёса",899,"(06)",null,0,0,0],"VX-228-2500-195":["Передачи",902,"#898d8d","подбор",0,0,0],"BP-7666":["Передачи",903,"(02)",null,0,0,0],"BP-7667":["Передачи",904,"(01)",null,0,0,0],"VX-228-2500-193":["Передачи",905,"#898d8d","подбор",0,0,0],"BP-7619":["Передачи",906,"(02)",null,0,0,0],"BP-7618":["Передачи",907,"(01)",null,0,0,0],"VX-228-2500-199":["Передачи",910,"#898d8d","подбор",0,0,0],"VX-228-2500-196":["Передачи",911,"#898d8d","подбор",0,0,0],"BP-7758":["Оси и втулки",912,"(01)",null,0,0,0],"BE-1756":["Электроника",913,"",null,0,0,0],"BE-5171":["Электроника",914,"",null,0,0,0],"BE-1743":["Электроника",915,"",null,0,0,0],"VX-228-2500-1225":["Передачи",916,"#292d33","подбор",0,0,0],"BE-1759":["Электроника",917,"",null,0,0,0],"VX-228-2500-1402":["Колёса",919,"#cad1ee","STEP",0,0,0],"BP-3957":["Колёса",920,"(04)",null,0,0,0],"VX-228-2500-221":["Передачи",921,"#292d33","подбор",0,0,0],"BP-3035":["Передачи",922,"(02)",null,0,0,0],"VX-228-2500-1950":["Колёса",923,"#d9d9d6","подбор",0,0,0],"VX-228-2500-222":["Передачи",925,"#292d33","подбор",0,0,0],"VX-228-2500-208":["Колёса",926,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1208":["Колёса",927,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1953":["Колёса",928,"#d9d9d6","подбор",0,0,0],"VX-228-2500-223":["Передачи",929,"#292d33","подбор",0,0,0],"BP-8841":["Колёса",930,"",null,0,0,0],"BP-7694":["Колёса",931,"(01)",null,0,0,0],"VX-228-2500-224":["Передачи",932,"#292d33","подбор",0,0,0],"VX-228-2500-211":["Колёса",933,"#d9d9d6","подбор",0,0,0],"VX-228-2500-1211":["Колёса",934,"#d9d9d6","подбор",0,0,0],"BP-7085":["Колёса",935,"",null,0,0,0],"VX-228-2500-160":["Соединители",937,"#54585a","подбор",0,0,0],"VX-228-2500-159":["Соединители",938,"#54585a","подбор",0,0,0],"BE-6311":["Электроника",940,"",null,0,0,0],"VX-228-2500-314":["Соединители",941,"#6c6e68","подбор",0,0,0],"VX-228-2500-1470":["Соединители",942,"#6c6e68","подбор",0,0,0],"BE-6313":["Электроника",943,"",null,0,0,0],"VX-228-2500-324":["Соединители",944,"#6c6e68","подбор",0,0,0],"VX-228-2500-1469":["Соединители",945,"#6c6e68","подбор",0,0,0],"VX-228-2500-1924":["Передачи",946,"#898d8d","подбор",-1,1,0],"BE-6317":["Электроника",947,"",null,0,0,0],"BP-7799":["Соединители",948,"(14)",null,0,0,0],"BP-7626":["Передачи",949,"",null,0,0,0],"BP-7051":["Передачи",950,"(02)",null,-1,0,0],"BM-7201":["Соединители",951,"",null,0,0,0],"BM-7202":["Соединители",952,"",null,0,0,0],"BM-3060":["Соединители",953,"",null,0,0,0],"BM-7203":["Соединители",954,"",null,0,0,0],"BP-7052":["Передачи",955,"(07)",null,-1,0,0],"BM-7204":["Соединители",956,"",null,0,0,0],"BM-3061":["Соединители",957,"",null,0,0,0],"BP-7640":["Передачи",958,"(01)",null,-1,0,0],"BM-7205":["Соединители",959,"",null,0,0,0],"BM-3062":["Соединители",960,"",null,0,0,0],"BP-7627":["Передачи",961,"(07)",null,-1,0,0],"BM-7207":["Соединители",962,"",null,0,0,0],"BM-3065":["Соединители",963,"",null,0,0,0],"BM-3066":["Соединители",964,"",null,0,0,0],"BM-3069":["Соединители",965,"",null,0,0,0],"VX-228-2500-243":["Соединители",966,"#898d8d","STEP",0,0,0],"VX-228-2500-225":["Соединители",968,"#25282a","STEP",0,0,0],"BM-3058":["Соединители",969,"",null,0,0,0],"VX-228-2500-245":["Передачи",970,"#898d8d","подбор",-1,0,0],"VX-228-2500-347":["Передачи",971,"#898d8d","подбор",-1,0,0],"BM-3059":["Соединители",972,"",null,0,0,0],"VX-228-2500-226":["Соединители",974,"#25282a","STEP",0,0,0],"BE-1245":["Электроника",975,"",null,0,0,0],"BE-6208":["Электроника",976,"",null,0,0,0],"BE-1531":["Электроника",977,"",null,0,0,0],"BE-1322":["Электроника",978,"",null,0,0,0],"BE-2222":["Электроника",979,"",null,0,0,0],"BE-2209":["Электроника",980,"",null,0,0,0],"BE-2218":["Электроника",981,"",null,0,0,0],"BE-1154":["Электроника",982,"",null,0,0,0],"BE-9255":["Электроника",983,"",null,0,0,0],"BE-2701":["Электроника",984,"",null,0,0,0],"BE-2705":["Электроника",985,"",null,0,0,0]};
for(const d of RF.list){
 const id='part.'+d.id, tile='tile.'+d.id;
 const [cat,rank,color,source,gear,measure,spike]=catalogSpec[d.id]||[d.cat,2000,d.default,null,0,0,0];
 d.tags=d.name+' '+(d.tags||'');
 if(d.id==='6628'||d.id==='2736')d.tags+=' шаровой штифт палец шар для тяги шарнир шаровое крепление шарик 2739а 2739a 32293 '+RFStrings['ui.8ea466d31'].join(' ');
 if(d.id==='2739A'||d.id==='32293')d.tags+=' рулевая тяга шарнир 6628 2736';
 if(d.id.endsWith('-1660'))d.tags+=' шаровой шар шарнир шаровое крепление шарик';
 Object.assign(d,{cat,shelfRank:rank,gear:!!gear,teeth:Math.max(0,gear),measure:!!measure,spike:!!spike});
 if(d.b==='v'){d.default=color;d.colorSource=source}
 Object.defineProperties(d,{
  name:{enumerable:true,configurable:true,get(){return rfT(id)}},
  short:{enumerable:true,configurable:true,get(){return rfT(RFStrings[tile]?tile:id)}}
 })
}

// Elastic parts remain ordinary inventory items. Only ordered support IDs are
// persisted. Paths, bounds and stretch are rebuilt from the current transforms.
// Dimensions in mm: neutral radius, half-thickness, half-width, flat section.
// Measured on the bundled geometry. There is no rated load in these assets.
const elasticTypes=new Map([
 ['85544',[15.2,.6,.6]],['85546',[16.5,.76,.76]],['BP-3045',[18.5,.7,.7]],
 ...[...[['1225',15,1,1,true],['221',15,1,1],['222',20,1,1],['223',25,1,1],['224',30,1,1]],
 ['468',29.3,1,1.575,true],['470',56.4,.75,3.15,true],['474',28.8,.5,3.15,true],['475',29.3,1,3.15,true]]
 .map(([id,...dim])=>['VX-228-2500-'+id,dim])
]);
// Axis, local centre offset along it, radius of bed, half-width, lip radius.
const beltSeats=new Map([
 ['4185',[2,0,11.2,.8,12]],['42610',[2,0,4,.8,5.6]],['56903',[2,0,4.8,1.1,8.4]],
 ['55981',[2,0,4.8,1.1,8.4]],['56145',[2,0,12.4,3.8,15.2]],['56908',[2,0,18.8,3.75,21.6]],
 ['BP-7095',[0,0,13.22,1.65,15]],['BP-7694',[0,0,21.5,10,21.5]],['BP-8841',[0,0,22.5,8,22.5]],
 ...[['1413',3.18,5.5],['163',5,7.3],['164',10,12.35],['165',15,17.55],['166',20,22.55]]
 .map(([id,r,lip])=>['VX-228-2500-'+id,[2,0,r,2,lip]])
]);
const beltCache=new WeakMap();
function seatOf(a){
 const d=a&&beltSeats.get(a.id);if(!d)return;
 const n=direction(a,V().setComponent(d[0],1).toArray());
 return {n,c:V(a.p).addScaledVector(n,d[1]),r:d[2],width:d[3],lip:d[4]}
}
function beltPath(id,supports){
 const dim=elasticTypes.get(id);
 if(!dim||!supports.length||supports.length>32||new Set(supports.map(a=>a?.u)).size!==supports.length||
    supports.some(a=>!a||!beltSeats.has(a.id)||meta(a.id).b!==meta(id).b))return {error:'target'};
 const [base,thick,half,flat]=dim,seats=supports.map(seatOf);
 const {n,c}=seats[0],q=new T.Quaternion().setFromUnitVectors(V([0,0,1]),n),inv=q.clone().invert();
 const circles=[],edges=[],line=[],TAU=2*Math.PI;
 let wide=false,length=0;
 for(const s of seats){
  const v=s.c.clone().sub(c).applyQuaternion(inv);
  if(Math.abs(s.n.dot(n))<.9995||Math.abs(v.z)>.38)return {error:'plane'};
  const over=half>s.width+.06;wide||=over;
  const r=(over?s.lip:s.r)+thick;
  if(circles.some(a=>Math.hypot(a.x-v.x,a.y-v.y)<a.lip+s.lip-.04))return {error:'overlap'};
  circles.push({x:v.x,y:v.y,r,lip:s.lip})
 }
 const N=circles.length;
 let sign=0;for(let i=0;i<N;i++){const a=circles[i],b=circles[(i+1)%N];sign+=a.x*b.y-a.y*b.x}
 if(sign<0)circles.reverse();
 // The outward unit normal M of an external tangent satisfies
 // M·(B-A)=radius(A)-radius(B). Every pulley must lie inside that half-plane.
 if(N>1)for(let i=0;i<N;i++){
  const a=circles[i],b=circles[(i+1)%N],x=b.x-a.x,y=b.y-a.y,d=Math.hypot(x,y);
  const k=(a.r-b.r)/d;
  if(Math.abs(k)>=1)return {error:'overlap'};
  const t=Math.sqrt(1-k*k),nx=(x*k+y*t)/d,ny=(y*k-x*t)/d;
  if(circles.some(s=>(s.x-a.x)*nx+(s.y-a.y)*ny+s.r>a.r+.015))return {error:'order'};
  edges.push(Math.atan2(ny,nx));length+=d*t
 }
 for(let i=0;i<N;i++){
  const a=circles[i],theta=N===1?0:edges[(i+N-1)%N],turn=N===1?TAU:(edges[i]-theta+TAU)%TAU;
  if(N>2&&(turn>Math.PI+.001||turn<1e-5))return {error:'order'};
  length+=turn*a.r;
  const count=Math.max(2,Math.ceil(turn*16));
  for(let k=0;k<count+(N>1?1:0);k++){
   const angle=theta+turn*k/count,nx=Math.cos(angle),ny=Math.sin(angle);
   line.push([a.x+a.r*nx,a.y+a.r*ny,nx,ny])
  }
 }
 const rest=TAU*base,p=c.toArray(),quaternion=q.toArray();
 const box=new T.Box3();
 for(const [x,y] of line)box.expandByPoint(V([x,y,0]).applyQuaternion(q).add(c));
 // A flat belt has corners. Project its radial and axial extents separately.
 const extent=t=>.0001+(flat?Math.abs(t)*half+Math.sqrt(Math.max(0,1-t*t))*thick:Math.max(thick,half));
 box.expandByVector(V(n.toArray().map(extent)));
 return {line,thick,half,flat,wide,box,p,q:quaternion,length,rest,stretch:100*(length/rest-1)}
}
function beltMeshData(path){
 const g=new T.BufferGeometry(),vertices=[],normal=[],index=[],{thick,half,line,flat}=path;
 const section=[];
 if(flat){
  // Duplicate corners for the four hard edges. Share positions when exporting.
  const square=[[1,-1],[1,1],[-1,1],[-1,-1]];
  for(let k=0;k<4;k++){
   let a=square[k],b=square[(k+1)%4];
   for(let v of [a,b])section.push([...v,(a[0]+b[0])/2,(a[1]+b[1])/2])
  }
 }else for(let i=0;i<12;i++){
  const angle=i*Math.PI/6,x=Math.cos(angle),y=Math.sin(angle);section.push([x,y,x,y])
 }
 const n=section.length;
 line.forEach(([x,y,nx,ny],i)=>{
  section.forEach(([r,z,u,v],k)=>{
   vertices.push(x+nx*r*thick,y+ny*r*thick,z*half);normal.push(nx*u,ny*u,v);
   if(flat&&k%2)return;
   const a=i*n,b=(i+1)%line.length*n,j=(k+1)%n;
   index.push(a+k,b+k,b+j,a+k,b+j,a+j)
  })
 });
 g.setAttribute('position',new T.Float32BufferAttribute(vertices,3));
 g.setAttribute('normal',new T.Float32BufferAttribute(normal,3));g.setIndex(index);
 return g
}
function solveBelt(a,map){
 if(!a.belt)return;
 const p=beltPath(a.id,a.belt.map(u=>map.get(u)));
 beltCache.set(a,p);
 if(!p.error){a.p=pretty(p.p);a.q=p.q}
 return p
}
function syncBelts(m,source=null){
 const map=wireMap(m.items);
 if(source)for(const r of source.items){
  if(elasticTypes.has(r.id)&&Array.isArray(r.belt)&&r.belt.length&&r.belt.length<=32&&r.belt.every(u=>typeof u==='string'&&map.has(u)))map.get(r.u).belt=r.belt.slice()
 }
 const lost=[];
 for(const a of m.items)if(a.belt){
  const path=solveBelt(a,map);
  if(path.error==='target'){lost.push(a);delete a.belt;beltCache.delete(a)}
 }
 return lost
}
function fittedBelt(a,items){
 if(!a.belt)return;
 const path=beltCache.get(a)||beltPath(a.id,a.belt.map(u=>items.find(x=>x.u===u)));
 return path?.line?path:null
}
function beltObject(a,path){
 const group=new T.Group(),src=assets.get(a.id)?.children[0]?.material;
 const mat=src||new T.MeshStandardMaterial({color:0x303136,side:T.DoubleSide});
 const mesh=new T.Mesh(beltMeshData(path),mat);
 mesh.userData.route=true;group.add(mesh);return group
}
function beltExample(){
 const m=fresh('','VEX IQ · 30 / 20 / 10 mm','v');
 m.robot.controller='IQ2';
 function place(id,x,y,z,s,color,angle=0){
  const key='VX-228-2500-'+id;
  const item=instance(key,color||meta(key).default,[x,y,z],Q().setFromAxisAngle(V([1,0,0]),angle).toArray(),s);
  m.items.push(item);return item
 }
 m.steps=Array.from({length:4},()=>({...makeStep(),view:{p:[44,42,164],t:[0,0,-5]}}));
 place('042',0,0,-7.715,0,'#d9d9d6');
 const sheaves=[];
 for(const [x,y,id,c] of [[-25.4,-12.7,'165','#0055c5'],[25.4,-12.7,'164','#ce0037'],[0,12.7,'163','#898d8d']]){
  place('091',x,y,-10.89,1,'',Math.PI);
  sheaves.push(place(id,x,y,0,2,c))
 }
 place('224',0,0,0,3).belt=sheaves.map(a=>a.u);
 rebuildLinks(m);syncBelts(m);return m
}

