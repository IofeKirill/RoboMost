/* RoboForma · offline renderer. The editor loads this only on request. */
(()=>{
'use strict';
const t=k=>rfT('render.'+k),caption=k=>esc(t(k));
const sheet=document.createElement('style');
sheet.textContent=`
#dialog.rfStudio{width:min(1220px,96vw);height:min(830px,94vh);max-height:96vh;max-width:98vw;overflow:auto}
.rfStudio #modal,.rfStudio .rfBox{width:100%;height:100%;margin:0;padding:0;display:flex;flex-direction:column;min-height:0}
.rfBox .rfHead,.rfBox .rfFoot,.rfOverlay,.rfTabs,.rfInline,.rfBtns,.rfCard,.rfQueueTools,.rfTab,.rfQueueState{display:flex;align-items:center;gap:10px}
.rfBox .rfHead{padding:10px 16px;gap:16px;border-bottom:1px solid var(--line);flex:none}
.rfHead .rfTabs{gap:4px;padding:3px;background:var(--base);border-radius:8px;flex-shrink:0}
.rfTabs button{font-weight:600;min-height:33px;padding:5px 16px}
.rfTabs button[aria-pressed=true]{background:var(--sel);color:var(--a)}
#rpCount{font-size:11px;color:var(--at);background:var(--a);border-radius:9px;padding:1px 6px}
.rfHead small{min-width:0;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;color:var(--muted)}
.rfColumns{display:grid;grid-template-columns:minmax(0,1fr) clamp(315px,29vw,363px);flex:1;min-height:0}
.rfPreview{background:var(--base);display:flex;flex-direction:column;min-width:0;min-height:0;padding:18px 20px 10px;gap:8px}
.rfFrame{flex:auto;min-height:0;position:relative;display:flex;justify-content:center;align-items:center}
.rfFrame canvas{position:absolute;background:transparent;box-shadow:0 6px 16px #0001;touch-action:none;cursor:grab}
.rfFrame canvas:active{cursor:grabbing}
.rfFrame canvas.checker,.rfShot{background:conic-gradient(#959a9e 25%,#b5b9bd 0 50%,#959a9e 0 75%,#b5b9bd 0) 0 0/24px 24px}
.rfStudio .rfOverlay{font-size:12px;line-height:1.35;color:var(--muted);justify-content:space-between}
.rfStudio .rfOverlay button{font-size:12px;white-space:normal;flex:none;max-width:42%}
.rfStudio .rfOptions{display:flex;flex-direction:column;gap:12px;padding:16px 18px;font-size:13px;min-width:0;min-height:0;overflow:auto;margin:0;border:0;border-left:1px solid var(--line)}
.rfBox .rfOptions>*,.rfSet>*{flex:none}
.rfBox .grid2{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1fr);gap:10px;align-items:end}
.rfOptions label,.rfOptions summary{font-size:13px;line-height:1.4;min-width:0}
.rfOptions label{display:block;color:var(--muted)}
.rfOptions label>select,.rfOptions input:not([type=checkbox]){width:100%;max-width:100%;display:block;font-size:13px;min-height:31px;color:var(--text);margin-top:4px}
.rfOptions input[type=checkbox]{vertical-align:middle;margin:0 5px 2px 0}
.rfBox .rfOptions input[type=range]{accent-color:var(--a);min-height:17px;margin:6px 0 1px;padding:0}
.rfBox input[type=color]{padding:2px;cursor:pointer}
.rfOptions output{font-variant-numeric:tabular-nums;float:right;color:var(--text)}
.rfOptions hr{margin:0}
.rfInline label,.rfInline select,.rfInline input{flex:1;min-width:0}
.rfInline{align-items:flex-end;gap:6px}
.rfInline button,.rfOptions summary,.rfQueueTools button,.rfBox button{font-size:13px}
.rfOptions details{border-top:1px solid var(--line);padding-top:10px}
.rfOptions summary{font-weight:600;cursor:pointer;color:var(--text)}
.rfOptions summary::marker{color:var(--a)}
.rfOptions .rfSet{display:grid;gap:11px;padding-top:12px}
.rfOptions small,.rfQueueTools small,.rfBox .rfHint{color:var(--muted);font-size:12px;line-height:1.35;display:block}
.rfOptions small:empty{display:none}
.rfDevice{background:var(--ctrl);border-radius:7px;padding:9px 11px}
.rfDevice .rfInline{align-items:center}
.rfBox .rfDevice small{margin-top:5px;max-width:100%;overflow:hidden;white-space:normal}
.rfBox .rfDevice select{min-width:104px;max-width:58%;color:var(--text);background:var(--panel)}
.rfBox button.mini{flex-shrink:0}
.rfStudio .rfFoot{padding:12px 16px;border-top:1px solid var(--line);flex-wrap:wrap;flex:none}
.rfFoot button{min-height:34px;padding-inline:14px}
.rfBox progress{accent-color:var(--a);height:7px}
.rfFoot progress{width:min(13vw,160px)}
.rfFoot [role=status]{font-size:13px;color:var(--muted);max-width:35vw}
.rfBox .warn,.rfFoot [role=status].warn{color:var(--danger)}
.rfFoot b{font-variant-numeric:tabular-nums;font-size:13px}
.rfQueue{display:flex;flex-direction:column;flex:1;min-height:0}
.rfQueueTools{flex-wrap:wrap;padding:16px 20px;border-bottom:1px solid var(--line)}
.rfQueueBody{min-height:0;overflow:auto;flex:1;padding:16px;background:var(--base)}
.rfCard{padding:12px;background:var(--panel);border:1px solid var(--line);border-radius:9px;gap:18px;margin-bottom:10px}
.rfCard.current{border-color:var(--a)}
.rfCard .rfShot{height:94px;width:134px;object-fit:contain;flex:none;border-radius:6px}
.rfMeta{flex:1;min-width:0;display:grid;gap:5px;font-size:13px}
.rfMeta b{white-space:nowrap;text-overflow:ellipsis;overflow:hidden}
.rfMeta progress{width:100%}
.rfMeta small{font-size:12px;color:var(--muted)}
.rfBtns{gap:6px;max-width:39%;flex-wrap:wrap;justify-content:flex-end}
.rfBox .rfEmpty{text-align:center;margin:15vh auto;max-width:360px;color:var(--muted);line-height:1.6}
.rfBox #rpAdvanced{display:grid;gap:11px}
.rfBox #rpMore{width:100%;color:var(--a)}
.rfBox .rfFoot .rfCloseOpt{font-size:12px;color:var(--muted);display:flex;align-items:center;gap:5px}
@media(max-height:760px){.rfBox .rfOptions{gap:9px;padding:12px 15px}.rfBox .rfFoot,.rfBox .rfHead{padding-block:7px}}
@media(max-width:980px){.rfBox .rfFoot .rfCloseOpt{max-width:128px}.rfBox .rfFoot{gap:6px}.rfFoot button{padding-inline:9px}}
@media(max-width:730px){.rfColumns{grid-template-columns:1fr;grid-template-rows:40% 60%}.rfBox .rfHead{padding:6px;gap:6px}.rfBox .rfHead small{display:none}.rfCard{flex-wrap:wrap}.rfBtns{max-width:100%}.rfTabs button{padding:4px 7px}.rfBox .rfFoot .rfCloseOpt{display:none}.rfOverlay span{display:none}.rfOverlay{justify-content:center}.rfPreview{padding:9px}.rfBox .rfFoot{padding:6px}.rfFoot [role=status]{max-width:60vw}}
`;
document.head.append(sheet);
function finishPixels(ctx){
 const {width:w,height:h}=ctx.canvas,img=ctx.getImageData(0,0,w,h),a=img.data,b=new Uint8ClampedArray(a.length);
 function pass(input,out,step,edge){
  for(let i=0;i<input.length;i+=4){
   const alpha=input[i+3];
   out[i+3]=alpha;if(!alpha)continue;
   const r=input[i],g=input[i+1],bl=input[i+2];
   const offset=(i/step|0)%edge;
   let R=r,G=g,B=bl,N=1;
   for(let j=Math.max(-2,-offset);j<=Math.min(2,edge-1-offset);j++){
    if(!j)continue;
    const k=i+j*step;
    if(input[k+3]!==alpha)continue;
    const dr=input[k]-r,dg=input[k+1]-g,db=input[k+2]-bl;
    const d=dr*dr+dg*dg+db*db;
    const weight=(j===1||j===-1?.82:.4)*Math.max(0,1-d/1780)**2;
    R+=weight*input[k];G+=weight*input[k+1];B+=weight*input[k+2];N+=weight
   }
   out[i]=R/N;out[i+1]=G/N;out[i+2]=B/N
  }
 }
 pass(a,b,4,w);pass(b,a,4*w,h);ctx.putImageData(img,0,0)
}
// Stable in part space, including moving shafts. Positions are in millimetres.
// A rotation and an offset derived from the persistent instance ID keep two
// copies distinct and avoid a single pattern across a row of parts.
function surfaceFinish(mesh,owner,material){
 const id=owner.name||'',token=String(owner.userData.uid||owner.userData.wire||id);
 let seed=2166136261;
 for(let i=0;i<token.length;i++)seed=Math.imul(seed^token.charCodeAt(i),16777619);
 const random=()=>((seed=Math.imul(seed,1664525)+1013904223>>>0)/4294967296);
 const inv=mesh.matrixWorld.clone().invert();
 const rotate=new T.Matrix4().makeRotationFromEuler(new T.Euler(random()*6.28,random()*6.28,random()*6.28));
 const transform=rotate.multiply(inv).elements;
 const row=i=>[transform[i],transform[i+4],transform[i+8]];
 const shift=[0,1,2].map(i=>transform[i+12]+64*random());
 const rgb=material.color.toArray(),hex=material.color.getHexString();
 const component=mesh.userData.component;
 const rubber=!!owner.userData.wire||!!mesh.userData.route&&!component&&!!owner.userData.uid||
   meta(id)?.ports?.some(p=>/^Tire/.test(p.t))||
   /^(?:85544|BP-3045|BP-7600|VX-228-2500-(?:143|157|168|22[1-4]))$/.test(id);
 // Display and printed surfaces in the bundled models. Match identifiers and
 // colours instead of translated names. Do not weather an entire controller.
 const display=(/^BE-(?:51(?:47|48|58|61|66|68|71))$/.test(id)&&Math.max(...rgb)<.085)||
   (id==='95646'&&hex==='c2dab8')||(id==='53788'&&['9ba19d','6d6e5c','4b9f4a','708e7d'].includes(hex))||
   (/^VX-228-(2540|6480)$/.test(id)&&['1a1d21','33383e','aebda3','92db88'].includes(hex));
 const protectedFace=display||material.map||material.userData.img||material.opacity<.995||
   component==='contacts'||material.metalness>.48||['99948','BM-3045'].includes(id);
 const kind=protectedFace?'protected':rubber?'rubber':'plastic';
 const age=(.78+.22*random())*(protectedFace?0:rubber?.43:1);
 const scarring=protectedFace||rubber?0:.73+.27*random();
 const light=rgb[0]*.2126+rgb[1]*.7152+rgb[2]*.0722;
 const peak=Math.max(...rgb),chroma=peak-Math.min(...rgb);
 // Bleached pigment loses saturation and reflects a little more diffuse light.
 // Neutral whites stay bright. Black rubber only picks up a soft grey patina.
 const lift=rubber?.047:.018+.09*light+.095*chroma;
 const delta=rgb.map(c=>age*((light-c)*(rubber?.11:.32)+(1-c)*lift));
 return {kind,delta,scarring,shift,sX:row(0),sY:row(1),sZ:row(2)}
}
// Shared by both workers. Trace sparse, tapered hairlines in small irregular
// groups on a wrapping 64 mm square. Mip levels integrate subpixel coverage.
function makeScratchMap(){
 let seed=938351385;
 const rnd=()=>((seed=Math.imul(seed,1664525)+1013904223>>>0)/4294967296);
 const n=1024,tile=new Uint8Array(n*n);
 for(let i=0;i<350;i++){
  const x=rnd()*n,y=rnd()*n,theta=rnd()*Math.PI,copies=1+(rnd()<.19?1+(rnd()*3|0):0);
  for(let j=0;j<copies;j++){
   const a=theta+j*(rnd()-.5)*.11,u=Math.cos(a),v=Math.sin(a);
   const length=8+Math.pow(rnd(),2)*79,width=.73+rnd()*.94,opacity=(.29+.70*rnd())*(j?.74:1);
   const spacing=(2+5*rnd())*j,curve=(rnd()-.5)*length*.095;
   const steps=Math.ceil(length*1.35);
   for(let p=0;p<=steps;p++){
    const t=p/steps,h=4*t*(1-t),bend=spacing+curve*h;
    const px=x+u*length*t-v*bend,py=y+v*length*t+u*bend;
    const r=width*(.36+.64*h),strength=255*opacity*Math.sqrt(h);
    for(let b=Math.floor(py)-1;b<=py+1.7;b++)for(let a=Math.floor(px)-1;a<=px+1.7;a++){
     const d=((a-px)**2+(b-py)**2)/(r*r);
     if(d<1){const k=(b&1023)*n+(a&1023);tile[k]=Math.max(tile[k],strength*(1-d))}
    }
   }
  }
 }
 const levels=[tile];
 for(let side=n;side>1;side>>=1){
  const cur=levels[levels.length-1],next=new Uint8Array(side*side/4);
  for(let y=0,k=0;y<side;y+=2)for(let x=0;x<side;x+=2){
   const a=y*side+x;next[k++]=(cur[a]+cur[a+1]+cur[a+side]+cur[a+side+1]+2)>>2
  }
  levels.push(next)
 }
 return levels
}
function capture(g){
 g.updateMatrixWorld(true);
 let n=0,f=0,hasUV=false;const list=[];
 g.traverseVisible(o=>{if(o.isMesh){
  const geom=o.geometry;
  n+=geom.attributes.position.count;f+=(geom.index?.count||geom.attributes.position.count)/3;
  if(geom.attributes.uv&&o.material.map)hasUV=true;
  list.push(o)
 }});
 if(!f)throw Error(t('empty'));
 if(n*32+f*62>320000000)throw Error(t('large'));
 const pos=new Float32Array(n*3),nrm=new Float32Array(n*3),uv=new Float32Array(hasUV?n*2:0),faces=new Uint32Array(f),tri=new Uint32Array(f*3),mat=[],tex=[],images=new Map(),normal=new T.Matrix3(),v=V(),bounds=new T.Box3();
 let offset=0,index=0;
 for(const o of list){
  const geo=o.geometry,{position,normal:ns,uv:coord}=geo.attributes,m=o.material,bitmap=m.map?.image;
  normal.getNormalMatrix(o.matrixWorld);
  const c=m.color.toArray();
  let par=o;while(par.parent&&!par.userData.uid&&!par.userData.wire)par=par.parent;
  const rubber=par.userData.wire||o.userData.route||meta(par.name)?.ports?.some(p=>/^Tire/.test(p.t));
  const spec={c,alpha:m.opacity,metal:m.metalness>.48,gloss:rubber?.32:m.metalness>.48?.99:.79,map:-1};
  Object.assign(spec,surfaceFinish(o,par,m));
  if(bitmap&&coord){
   if(!images.has(bitmap)){
    const cv=document.createElement('canvas'),s=Math.min(1,1536/Math.max(bitmap.width,bitmap.height));
    cv.width=Math.max(1,Math.round(bitmap.width*s));cv.height=Math.max(1,Math.round(bitmap.height*s));
    const ctx=cv.getContext('2d');ctx.drawImage(bitmap,0,0,cv.width,cv.height);
    images.set(bitmap,tex.push({w:cv.width,h:cv.height,d:ctx.getImageData(0,0,cv.width,cv.height).data})-1)
   }
   spec.map=images.get(bitmap)
  }
  for(let j=0;j<position.count;j++){
   v.fromBufferAttribute(position,j).applyMatrix4(o.matrixWorld);bounds.expandByPoint(v);v.toArray(pos,(offset+j)*3);
   if(ns)v.fromBufferAttribute(ns,j).applyMatrix3(normal).normalize().toArray(nrm,(offset+j)*3);
   if(spec.map>=0){uv[2*(offset+j)]=coord.getX(j);uv[2*(offset+j)+1]=coord.getY(j)}
  }
  const count=geo.index?.count||position.count;
  faces.fill(mat.length,index/3,(index+count)/3);mat.push(spec);
  for(let j=0;j<count;j++)tri[index++]=offset+(geo.index?geo.index.getX(j):j);
  offset+=position.count
 }
 const memory=pos.byteLength+nrm.byteLength+uv.byteLength+f*62+tex.reduce((s,x)=>s+x.d.byteLength,0);
 return {scene:{pos,nrm,uv,tri,mat,faces,tex},box:bounds,memory}
}
// Low-relief RF monogram on identified solid, flat stud tops only. The
// face-height and centre tests exclude hollow studs and occupied sockets.
function addMarks(a,model){
 const ports=meta(a.id).ports.filter(p=>p.t==='Stud');
 if(!ports.length)return;
 const strokes=[[-.95,0,.19,1.56],[-.65,.69,.70,.18],[-.65,.04,.70,.18],[-.28,.37,.18,.77],[-.45,-.33,.18,.86,.54],[.18,0,.19,1.56],[.58,.69,.81,.18],[.52,.04,.68,.18]];
 const targets=[...model.children].filter(m=>m.isMesh);
 const outline=new T.Raycaster();
 for(const pt of ports){
  const n=V(pt.n).normalize(),c=V(pt.p),rayOrigin=c.clone().addScaledVector(n,2.4);
  model.updateMatrixWorld(true);
  outline.set(model.localToWorld(rayOrigin),n.clone().applyQuaternion(model.quaternion).negate());
  const hit=outline.intersectObjects(targets,false)[0];
  if(!hit||hit.distance>1.3||hit.distance<.10)continue;
  const g=new T.Group();
  g.position.copy(c).addScaledVector(n,2.4-hit.distance+.028);
  g.quaternion.setFromUnitVectors(V([0,1,0]),n);
  const material=hit.object.material.clone();material.userData.local=true;material.map=null;material.color.multiplyScalar(.84);
  for(const [x,y,w,h,ang=0] of strokes){
   const b=new T.Mesh(new T.BoxGeometry(w,.086,h),material);
   b.position.set(x,0,-y);b.rotation.y=ang;b.userData.route=true;g.add(b)
  }
  model.add(g)
 }
}
function cameraFor(cache,c,W,H,previewCam){
 const aspect=W/H,yaw=c.yaw*RAD,pitch=clamp(c.pitch,-89.999,89.999)*RAD,ortho=c.projection==='ortho';
 const back=V([Math.sin(yaw)*Math.cos(pitch),Math.sin(pitch),Math.cos(yaw)*Math.cos(pitch)]);
 const right=V([Math.cos(yaw),0,-Math.sin(yaw)]),up=back.clone().cross(right);
 const center=cache.box.getCenter(V()),scale=cache.box.getSize(V()).length()||1;
 const f=Math.tan(c.fov*RAD/2),key=[yaw,pitch,aspect,f,ortho].join('/');
 if(cache.fit!==key){
  let dist=0;const xyz=cache.scene.pos;
  for(let i=0;i<xyz.length;i+=3){
   const x=xyz[i]-center.x,y=xyz[i+1]-center.y,z=xyz[i+2]-center.z;
   const projected=Math.max(Math.abs(x*right.x+z*right.z)/aspect,Math.abs(x*up.x+y*up.y+z*up.z));
   dist=Math.max(dist,ortho?1.16*projected:x*back.x+y*back.y+z*back.z+1.16*projected/f)
  }
  cache.fit=key;cache.dist=dist||scale
 }
 const depth=ortho?scale*1.6:cache.dist/c.zoom,focus=ortho?cache.dist/c.zoom:f;
 const shifted=center.clone().addScaledVector(right,c.panX).addScaledVector(up,c.panY);
 const eye=shifted.clone().addScaledVector(back,depth);
 if(previewCam){
  const cam=previewCam;
  if(ortho){cam.top=focus;cam.bottom=-focus;cam.left=-focus*aspect;cam.right=focus*aspect}
  else{cam.aspect=aspect;cam.fov=c.fov}
  cam.position.copy(eye);cam.up.copy(up);cam.lookAt(shifted);cam.near=Math.max(.005,depth*.001);cam.far=depth+scale*4;cam.updateProjectionMatrix();cam.updateMatrixWorld()
 }
 // The light rig is fixed to world axes, or carried by both camera rotations.
 const az=c.az*RAD,el=c.el*RAD;
 const toWorld=vector=>{
  if(!c.follow)return vector.toArray();
  return right.clone().multiplyScalar(vector.x).addScaledVector(up,vector.y).addScaledVector(back,vector.z).toArray()
 };
 const keyLight=toWorld(V([Math.sin(az)*Math.cos(el),Math.sin(el),Math.cos(az)*Math.cos(el)]));
 const rim=toWorld(V([-Math.sin(az),.68,-Math.cos(az)]).normalize());
 const n=c.quality==='manual'?c.samples:{fast:1,normal:4,fine:9}[c.quality];
 const count=previewCam?1:n,taps=previewCam?3:count===1?7:count>6?5:4;
 const sub=[];
 for(let i=0;i<count;i++){
  const q=Math.sqrt(count);
  if(Number.isInteger(q))sub.push((i%q+.5)/q,(Math.floor(i/q)+.5)/q);
  else sub.push((i+.5)/count,(.5+(i-(count-1)*.5)*.61803398875+count)%1)
 }
 return {W,H,ortho,depth,back:back.toArray(),up:up.toArray(),right:right.toArray(),eye:eye.toArray(),focus,center:center.toArray(),scale,ymin:cache.box.min.y-.016,
  key:keyLight,rim,light:c.light,bg:c.back,color:[...new T.Color(c.bgColor).toArray(),1],shadow:c.shadow&&c.back!=='clear',gain:c.gain/100,
  ns:count,sub,aoN:count===1&&!previewCam?8:taps,keyN:taps,floorN:count===1&&!previewCam?9:taps+1,reflect:count>1,
  format:c.format,deep:!previewCam&&c.format==='png16',device:previewCam?'cpu':c.device,fade:c.fade/100,scuff:c.scuff/100}
}
function thumb(canvas){
 const cv=document.createElement('canvas'),s=Math.min(250/canvas.width,180/canvas.height,1);
 cv.width=Math.max(1,Math.round(canvas.width*s));cv.height=Math.max(1,Math.round(canvas.height*s));
 cv.getContext('2d').drawImage(canvas,0,0,cv.width,cv.height);return cv.toDataURL()
}
const jobs=[];
let active=null,paused=false,seq=0,display=null,gpuInfo=null;
function workerOf(fn){
 const url=URL.createObjectURL(new Blob([fn===encodeWorker?'':makeScratchMap.toString()+'\n','('+fn.toString()+')()'],{type:'text/javascript'}));
 try{return new Worker(url)}finally{URL.revokeObjectURL(url)}
}
function probe(){
 if(gpuInfo)return Promise.resolve(gpuInfo);
 return new Promise(resolve=>{
  let w,tm;
  function done(result){clearTimeout(tm);w?.terminate();resolve(gpuInfo=result)}
  try{
   w=workerOf(graphicsWorker);
   tm=setTimeout(()=>done({error:'unsupported'}),8000);
   w.onmessage=e=>done(e.data.cap||{error:'unsupported'});
   w.onerror=()=>done({error:'unsupported'});
   w.postMessage({probe:true})
  }catch{done({error:'unsupported'})}
 })
}
// The draft and the queue have independent sessions. Job cancellation invalidates
// outstanding tile IDs and stops assignment. A hot pool can reuse its BVH.
function pool(draft){
 let workers=[],asset=null,device='',request=null,serial=0,idle;
 function destroy(){
  clearTimeout(idle);request=null;
  workers.forEach(w=>w.terminate());workers=[];asset=null
 }
 function next(w){
  if(!w.idle||!request||(!draft&&paused))return;
  const tile=request.tiles.pop();
  if(tile){w.idle=false;w.postMessage(tile)}
 }
 function trouble(reason){
  const old=request;destroy();old?.failed(reason)
 }
 function detach(){
  request=null;clearTimeout(idle);idle=setTimeout(destroy,draft?10000:18000)
 }
 function render(cache,frame,tile,done,failed){
  clearTimeout(idle);
  const {W,H}=frame,gpu=frame.device==='gpu';
  const unit=gpu?Math.min(768,Math.max(160,Math.floor(1130/Math.sqrt(frame.ns)))):48;
  const id=++serial,tiles=[];
  for(let y=0;y<H;y+=unit)for(let x=0;x<W;x+=unit)tiles.push({x,y,w:Math.min(unit,W-x),h:Math.min(unit,H-y),id});
  const score=t=>(t.x+t.w/2-W/2)**2+(t.y+t.h/2-H/2)**2;
  tiles.sort((a,b)=>score(b)-score(a));
  const refresh=cache.scene!==asset||frame.device!==device;
  if(refresh)destroy();
  request={tiles,id,tile,done,failed,left:tiles.length,count:tiles.length};
  try{
   if(refresh){
    device=frame.device;asset=cache.scene;
    const count=gpu?1:Math.max(1,Math.min(draft?3:7,(navigator.hardwareConcurrency||4)-1,Math.floor((draft?125e6:295e6)/cache.memory)));
    for(let i=0;i<count;i++){
     const w=workerOf(gpu?graphicsWorker:studioWorker);
     w.onmessage=({data})=>{
      if(!workers.includes(w))return;
      if(data.error)return trouble(data.error);
      const q=request;
      if(q&&data.id===q.id){
       try{
        q.tile(data,1-(--q.left)/q.count);
        if(!q.left){detach();q.done()}
       }catch{return trouble('failed')}
      }
      w.idle=true;next(w)
     };
     w.onerror=()=>{if(workers.includes(w))trouble(gpu?'gpuLost':'failed')};
     workers.push(w);w.postMessage({scene:asset})
    }
   }
   for(const w of workers){w.postMessage({frame});next(w)}
  }catch{trouble(gpu?'gpuLost':'failed')}
 }
 return {render,detach,destroy,resume:()=>workers.forEach(next)}
}
const finalPool=pool(false);
function hasPending(){return jobs.some(j=>['running','waiting','encoding'].includes(j.state))}
function update(progress=false){
 const button=$('rfPhoto'),n=jobs.filter(j=>['running','waiting','encoding'].includes(j.state)).length;
 if(n)button.dataset.jobs=String(n);else if(jobs.some(j=>j.state==='done'&&!j.saved))button.dataset.jobs='✓';else delete button.dataset.jobs;
 display?.update(progress)
}
function release(j){
 if(j.url)URL.revokeObjectURL(j.url);
 j.url=j.blob=null
}
function failJob(j,k){
 if(active!==j)return;
 j.error=k||'failed';j.state='failed';j.pixels=null;j.encoder?.terminate();j.encoder=null;
 active=null;update();setTimeout(advance,0)
}
function pause(){
 if(paused){
  paused=false;if(active?.suspended){active.start+=performance.now()-active.suspended;active.suspended=0}
  finalPool.resume();advance()
 }else{
  paused=true;if(active)active.suspended=performance.now()
 }
 update()
}
function cancel(j){
 if(j===active){
  finalPool.destroy();j.encoder?.terminate();j.encoder=null;j.pixels=null;active=null
 }
 j.state='stopped';update();setTimeout(advance,0)
}
function encode(j){
 if(j!==active)return;
 j.state='encoding';j.progress=.99;update();
 try{
  const w=j.encoder=workerOf(encodeWorker),{W,H,format,device}=j.frame;
  w.onerror=()=>failJob(j,'failed');
  w.onmessage=({data})=>{
   if(active!==j||w!==j.encoder)return;
   if(!data.blob)return failJob(j,'failed');
   w.terminate();j.encoder=null;
   j.url=URL.createObjectURL(j.blob=data.blob);j.progress=1;j.state='done';
   j.seconds=Math.max(.1,(performance.now()-j.start)/1000);
   active=null;update();setTimeout(advance,0)
  };
  w.postMessage({pixels:j.pixels,W,H,format,denoise:device!=='gpu'},[j.pixels.buffer]);j.pixels=null
 }catch{failJob(j,'failed')}
}
function advance(){
 if(active||paused)return;
 const j=jobs.find(q=>q.state==='waiting');if(!j)return;
 active=j;j.start=performance.now();j.state='running';j.progress=0;j.suspended=0;j.last=0;update();
 const {W,H,deep}=j.frame;
 try{
  j.pixels=deep?new Uint16Array(W*H*4):new Uint8ClampedArray(W*H*4);
  finalPool.render(j.cache,j.frame,(tile,p)=>{
   if(active!==j)return;
   const {w,x,y,h,data,raw}=tile,src=deep?raw:data;
   for(let row=0;row<h;row++)j.pixels.set(src.subarray(row*w*4,(row+1)*w*4),((row+y)*W+x)*4);
   display?.tile(j,tile);
   j.progress=p*.985;
   const now=performance.now();
   if(now-j.last>=170){j.last=now;update(true)}
  },()=>encode(j),reason=>failJob(j,reason))
 }catch{failJob(j,'failed')}
}
function remaining(j){
 if(!j.progress||j.progress<.025||j.state!=='running')return '';
 const seconds=Math.max(1,Math.round(((j.suspended||performance.now())-j.start)*.001*(1/j.progress-1)));
 return ' · ≈ '+Math.floor(seconds/60)+':'+String(seconds%60).padStart(2,'0')
}
async function download(j){
 if(!j.blob)return;
 if(await saveBytes(j.name,j.blob)!==false)j.saved=true;update()
}
async function archive(){
 const dict={},batch=jobs.filter(j=>j.blob);
 if(!batch.length)return;
 for(const j of batch)dict[j.name]=new Uint8Array(await j.blob.arrayBuffer());
 if(await saveBytes('RoboForma_Render.zip',makeZip(dict))!==false)batch.forEach(j=>j.saved=true);update()
}
function purge(j){
 if(j===active)cancel(j);
 release(j);jobs.splice(jobs.indexOf(j),1);update()
}
function retry(j,cpu=false){
 if(j===active||j.state==='waiting')return;
 release(j);j.state='waiting';j.progress=0;j.saved=false;j.error='';
 if(cpu)j.frame={...j.frame,device:'cpu'};
 jobs.push(...jobs.splice(jobs.indexOf(j),1));update();advance()
}
const savedKeys=['back','light','frame','size','quality','shadow','gain','format','projection','samples','az','el','follow','bgColor','marks','fade','scuff','device','advanced','close','lock','width','height','fov'];
const defaults={back:'studio',light:'soft',frame:'4:3',size:'1280',quality:'normal',shadow:true,gain:100,format:'png',projection:'perspective',samples:4,az:-33,el:28,follow:true,bgColor:'#e7edf5',marks:false,fade:0,scuff:0,device:'cpu',advanced:false,close:false,lock:true,width:1280,height:960,fov:26};
const banks={look:['projection','yaw','pitch','panX','panY','zoom','fov'],lamps:['light','az','el','follow','gain','back','bgColor','shadow']};
function open(){
 const d=$('dialog'),host=$('modal'),box=document.createElement('div'),id=k=>box.querySelector('#rp'+k);
 const rows=visible(),selected=mode==='edit'?rows.filter(a=>selection.has(a.u)):[],dir=camera.position.clone().sub(controls.target).normalize();
 if(!rows.length&&!jobs.length)return notify(t('empty'));
 const first=mode==='edit'?'visible':'step';
 const c={...defaults,...prefs.photo,source:first,angle:'current',yaw:0,pitch:0,panX:0,panY:0,zoom:1};
 if(typeof prefs.photo?.width!=='number'){
  const [a,b]=c.frame.split(':').map(Number),ratio=Number(c.size)/Math.max(a,b);
  c.width=Math.round(a*ratio);c.height=Math.round(b*ratio)
 }
 const bank=readStorage('rf-studio-presets');
 for(const k of Object.keys(banks))if(!Array.isArray(bank[k]))bank[k]=[];
 const ids={gain:'Gain',shadow:'Shadow'};
 const field=k=>id(ids[k]||k);
 function pick(k,list,literal=false){
  if(!list.includes(c[k]))c[k]=list[0];
  const values=list.map(x=>[x,literal&&x!=='manual'?x:t(x)]);
  return '<label>'+caption(k)+'<select id="rp'+k+'" data-rp="'+k+'">'+opts(values,c[k])+'</select></label>'
 }
 const flag=k=>'<label><input id="rp'+(ids[k]||k)+'" type="checkbox" data-rp="'+k+'" '+(c[k]?'checked':'')+'> '+caption(k==='shadow'?'ground':k)+'</label>';
 const number=(k,min,max,step=1)=>'<label>'+caption(k)+'<input type="number" id="rp'+k+'" data-rp="'+k+'" value="'+esc(c[k])+'" min="'+min+'" max="'+max+'" step="'+step+'"></label>';
 const slide=(k,min,max)=>'<label><output id="rpV'+k+'">'+esc(c[k])+'%</output>'+caption(k==='gain'?'exposure':k)+'<input type="range" min="'+min+'" max="'+max+'" step="1" value="'+esc(c[k])+'" id="rp'+(ids[k]||k)+'" data-rp="'+k+'"></label>';
 const pair=(a,b)=>'<div class="grid2">'+a+b+'</div>';
 const section=(k,body,expand=false)=>'<details '+(expand?'open':'')+'><summary>'+caption(k)+'</summary><div class="rfSet">'+body+'</div></details>';
 const action=(key,name,cl='flat')=>'<button type="button" class="'+cl+'" id="rp'+key+'">'+caption(name)+'</button>';
 const preset=k=>'<div class="rfInline"><select aria-label="'+caption(k)+'" id="rpBank'+k+'"></select>'+action('New'+k,'keep')+'<button type="button" class="flat mini" id="rpDel'+k+'" title="'+caption('remove')+'" aria-label="'+caption('remove')+'">'+ic('trash')+'</button></div>'+
  '<div class="rfInline" id="rpName'+k+'" hidden><input maxlength="45" placeholder="'+caption('presetName')+'">'+action('Ok'+k,'apply')+'</div>';
 box.className='rfBox';
 box.innerHTML='<div class="rfHead"><div class="rfTabs">'+action('View','title','')+'<button id="rpQueue">'+caption('queue')+' <span id="rpCount"></span></button></div><small>'+esc(fieldText(project,'title'))+'</small><div class="spacer"></div>'+ib('cancel','close',rfT('ui.4ae50d307'))+'</div>'+
 '<div class="rfColumns" id="rpColumns"><div class="rfPreview"><div class="rfFrame" id="rpFrame"><canvas id="rpCanvas"></canvas></div><div class="rfOverlay"><span>'+caption('drag')+'</span>'+action('Fit','fit')+'</div></div>'+
 '<fieldset class="rfOptions" id="rpOptions">'+
 pair(pick('source',selected.length&&selected.length<rows.length?[first,'selected']:[first]),pick('angle',['current','iso','front','top','side','custom']))+
 pair(pick('quality',['fast','normal','fine','manual']),pick('format',['png','png16','webp']))+
 '<div id="rpSamplesRow">'+number('samples',1,32)+'<small>'+caption('sampleHint')+'</small></div>'+
 pair(pick('frame',['16:9','4:3','1:1','3:4','9:16','manual'],true),pick('size',['960','1080','1280','1920','2560','3840','manual'],true))+
 '<div class="rfInline">'+number('width',64,4096)+number('height',64,4096)+'<button class="flat mini" id="rpSwap" aria-label="'+caption('swap')+'" title="'+caption('swap')+'">'+ic('rotate')+'</button></div>'+
 flag('lock')+'<hr>'+pair(pick('back',['studio','graphite','white','customColor','clear']),pick('light',['soft','warm','edge']))+
 '<label id="rpColorRow">'+caption('customColor')+'<input id="rpbgColor" type="color" data-rp="bgColor" value="'+esc(c.bgColor)+'"></label>'+
 flag('shadow')+slide('gain',50,170)+
 '<div class="rfDevice"><div class="rfInline"><label for="rpdevice">'+caption('device')+'</label><select data-rp="device" id="rpdevice">'+opts([['cpu',t('cpu')],['gpu',t('gpu')]],'cpu')+'</select></div><small id="rpAdapter">'+caption('probing')+'</small></div>'+
 action('More','more')+'<div id="rpAdvanced">'+
 section('look',preset('look')+pick('projection',['perspective','ortho'])+pair(number('yaw',-360,360,.01),number('pitch',-90,90,.01))+pair(number('panX',-10000,10000,.001),number('panY',-10000,10000,.001))+pair(number('zoom',.1,10,.01),number('fov',8,95)),true)+
 section('lamps',preset('lamps')+pair(number('az',-180,180,1),number('el',-89,89))+flag('follow'),true)+
 section('materials',flag('marks')+slide('fade',0,100)+slide('scuff',0,100),true)+'</div></fieldset></div>'+
 '<div class="rfFoot" id="rpFoot"><b id="rpDims"></b><span role="status" id="rpStatus"></span><progress hidden id="rpProgress"></progress><div class="spacer"></div><div id="rpCloseOpt" class="rfCloseOpt">'+flag('close')+'</div>'+
 action('Add','enqueue')+action('Stop','cancel')+action('Go','go','solid')+action('Save','saveFile','solid')+'</div>'+
 '<div id="rpList" class="rfQueue" hidden><div class="rfQueueTools">'+action('Pause','pause')+action('Clean','clean')+'<div class="spacer"></div>'+action('Zip','zip','solid')+'</div><div class="rfQueueBody" id="rpItems"></div><div class="rfQueueTools"><small>'+caption('session')+'</small></div></div>';
 d.classList.add('rfStudio');d.style.width='';host.replaceChildren(box);modalAction=null;d.showModal();
 const screen=id('Canvas'),ctx=screen.getContext('2d',{willReadFrequently:true}),options=id('Options'),status=id('Status'),bar=id('Progress'),go=id('Go'),save=id('Save'),stop=id('Stop'),fit=id('Fit'),stage=id('Frame');
 const group=new T.Group(),world=new T.Scene(),lens=new T.PerspectiveCamera(),parallel=new T.OrthographicCamera();
 lighting(world);world.add(group);
 const draft=pool(true);
 let timer,raf,handle,closed=false,queue=false,current=null,cache=null,submitting=false,probeReady=false;
 const round=(n,p=2)=>Number(n.toFixed(p));
 const duration=q=>q.state==='done'?' · '+Math.ceil(q.seconds)+' '+t('seconds'):'';
 const progressText=q=>q.state==='running'?(paused?t('paused'):rfT('render.rendering',Math.floor(q.progress*100))+remaining(q)):(q.error?t(q.error):t(q.state))+duration(q);
 function note(k,warn=false){status.classList.toggle('warn',warn);status.textContent=k}
 function rememberOptions(){
  prefs.photo=Object.fromEntries(savedKeys.map(k=>[k,c[k]]));remember()
 }
 function resize(){
  const ratio=Math.min(stage.clientWidth/c.width,stage.clientHeight/c.height);
  screen.style.width=Math.floor(c.width*ratio)+'px';screen.style.height=Math.floor(c.height*ratio)+'px';
  id('Dims').textContent=c.width+' × '+c.height+' · '+t(c.format)
 }
 function optionsUI(){
  id('Advanced').hidden=!c.advanced;id('More').textContent=t(c.advanced?'less':'more');
  id('SamplesRow').hidden=c.quality!=='manual';id('ColorRow').hidden=c.back!=='customColor';
  field('shadow').disabled=c.back==='clear';field('fov').disabled=c.projection==='ortho';
  for(const k of ['gain','scuff','fade'])id('V'+k).textContent=c[k]+'%';
  field('device').disabled=!probeReady;
  if(probeReady){
   const reason=gpuInfo.error||(c.format==='png16'&&!gpuInfo.precision?'precision':'');
   field('device').options[1].disabled=!!reason;
   if(reason)c.device='cpu';
   field('device').value=c.device;
   id('Adapter').textContent=reason?t(reason):gpuInfo.model;
   id('Adapter').title=id('Adapter').textContent
  }
  resize()
 }
 function sync(exclude=''){
  for(const el of options.querySelectorAll('[data-rp]')){
   const k=el.dataset.rp;if(exclude===k)continue;
   if(el.type==='checkbox')el.checked=!!c[k];else el.value=c[k]
  }
  optionsUI()
 }
 function turn(){
  const v=c.angle==='current'?dir:V(presets[c.angle]||presets.iso).normalize();
  c.yaw=round(Math.atan2(v.x,v.z)/RAD);c.pitch=round(Math.asin(clamp(v.y,-1,1))/RAD);
  c.zoom=1;c.panX=c.panY=0
 }
 function reset(){
  draft.destroy();freeParts(group);cache=null;
  const src=c.source==='selected'?selected:rows,lookup=wireMap(src);
  const wires=visibleWires(project,src,mode==='edit'?-1:stepIdx);
  for(const a of src){const g=partObject(a,false,false,rows);if(c.marks)addMarks(a,g);group.add(g)}
  for(const w of wires)group.add(wireBody(w,lookup));
  const signature=JSON.stringify([src,wires,c.marks,c.source==='selected'?rows:null,project.custom]);
  cache=jobs.find(j=>j.cache.signature===signature)?.cache||capture(group);
  cache.signature=signature;go.disabled=id('Add').disabled=false
 }
 function trouble(k){
  if(closed)return;
  note(t(k==='large'||k==='empty'?k:'failed'),true);
  if(!cache)go.disabled=id('Add').disabled=true
 }
 function stopDraft(){
  clearTimeout(timer);cancelAnimationFrame(raf);draft.detach()
 }
 function paint(){
  if(!cache||closed||queue||current)return;
  stopDraft();
  screen.classList.toggle('checker',c.back==='clear');
  note(t('loading'));resize();
  raf=requestAnimationFrame(()=>{
   if(!cache||closed||queue||current)return;
   try{
    const shape=long=>[Math.max(1,Math.round(c.width*long/Math.max(c.width,c.height))),Math.max(1,Math.round(c.height*long/Math.max(c.width,c.height)))];
    const [W,H]=shape(webGL?750:390),cam=c.projection==='ortho'?parallel:lens;
    cameraFor(cache,c,W,H,cam);
    screen.width=W;screen.height=H;
    if(c.back!=='clear'){ctx.fillStyle=c.back==='graphite'?'#414655':c.back==='white'?'#fff':c.back==='customColor'?c.bgColor:'#dadfe5';ctx.fillRect(0,0,W,H)}
    thumbRenderer.setSize(W,H,false);thumbRenderer.render(world,cam);ctx.drawImage(thumbRenderer.domElement,0,0);
    if(!handle)timer=setTimeout(()=>{
     try{
      const [x,y]=shape(webGL?656:490),frame=cameraFor(cache,c,x,y,cam);
      const full=new ImageData(x,y);
      draft.render(cache,frame,a=>{for(let r=0;r<a.h;r++)full.data.set(a.data.subarray(r*a.w*4,(r+1)*a.w*4),((a.y+r)*x+a.x)*4)},()=>{
       if(closed||queue||current)return;
       screen.width=x;screen.height=y;ctx.putImageData(full,0,0);finishPixels(ctx);
       note(t('ready'))
      },trouble)
     }catch{trouble('failed')}
    },150)
   }catch{trouble('failed')}
  })
 }
 function restart(){
  stopDraft();
  try{reset();paint()}catch(e){trouble(e.message===t('large')?'large':'empty')}
 }
 function snapSize(){
  if(c.frame!=='manual'){
   const [a,b]=c.frame.split(':').map(Number),long=c.size==='manual'?Math.max(c.width,c.height):+c.size;
   c.width=Math.round(long*a/Math.max(a,b));c.height=Math.round(long*b/Math.max(a,b))
  }else if(c.size!=='manual'){
   const r=+c.size/Math.max(c.width,c.height);c.width=clamp(Math.round(c.width*r),64,4096);c.height=clamp(Math.round(c.height*r),64,4096)
  }
 }
 function edit(e){
  const el=e.target,k=el.dataset.rp;
  if(!k||current)return;
  const ratio=c.width/c.height,number=el.type==='number';
  if(number&&e.type==='change'&&el.value!==''&&+el.value===c[k])return;
  if(number&&(!el.value||!el.validity.valid)&&e.type==='input')return;
  if(number&&el.value===''){el.value=c[k];return}
  c[k]=el.type==='checkbox'?el.checked:number?clamp(+el.value,+el.min,+el.max):el.type==='range'?+el.value:el.value;
  if(['width','height','samples'].includes(k))c[k]=Math.round(c[k]);
  if(k==='width'||k==='height'){
   if(c.lock){
    if(k==='width')c.height=clamp(Math.round(c.width/ratio),64,4096);else c.width=clamp(Math.round(c.height*ratio),64,4096)
   }
   c.frame=c.size='manual'
  }
  if(k==='frame'||k==='size')snapSize();
  if(k==='light'){
   [c.az,c.el]=(c.follow?{soft:[-33,28],warm:[36,26],edge:[-57,31]}:{soft:[-50,51],warm:[53,48],edge:[-78,42]})[c.light]
  }
  if(k==='follow'&&cache){
   const f=cameraFor(cache,{...c,follow:!c.follow},c.width,c.height);
   const v=V(f.key),light=c.follow?V([v.dot(V(f.right)),v.dot(V(f.up)),v.dot(V(f.back))]):v;
   c.az=Math.round(Math.atan2(light.x,light.z)/RAD);
   c.el=clamp(Math.round(Math.asin(clamp(light.y,-1,1))/RAD),-89,89)
  }
  if(k==='angle')turn();
  for(const group of Object.keys(banks))if(banks[group].includes(k)||k==='angle'&&group==='look'){id('Bank'+group).value='';id('Del'+group).disabled=true}
  if(['yaw','pitch'].includes(k))c.angle='custom';
  sync(e.type==='input'&&number?k:'');
  if(['source','marks'].includes(k))return restart();
  if(['lock','close','device','format','samples','quality'].includes(k))return;
  paint()
 }
 options.oninput=edit;field('close').oninput=edit;field('close').checked=c.close;
 options.onchange=e=>{if(e.target.type==='number')edit(e)};
 field('angle').querySelector('[value=custom]').disabled=true;
 id('More').onclick=()=>{
  c.advanced=!c.advanced;optionsUI();
  options.scrollTo({top:c.advanced?id('More').offsetTop-options.offsetTop-8:0,behavior:'instant'})
 };
 id('Swap').onclick=()=>{
  [c.width,c.height]=[c.height,c.width];
  if(c.frame!=='manual')c.frame=c.frame.split(':').reverse().join(':');
  sync();paint()
 };
 for(const [k,keys] of Object.entries(banks)){
  const sel=id('Bank'+k),row=id('Name'+k),input=row.querySelector('input'),del=id('Del'+k);
  function refreshBank(value=''){
   sel.innerHTML=opts([['',t(k+'List')],...bank[k].map((x,i)=>[String(i),x.name])],value);
   del.disabled=!value
  }
  function storeBank(val){
   try{localStorage.setItem('rf-studio-presets',JSON.stringify(bank));refreshBank(val)}
   catch{note(t('storage'),true)}
  }
  refreshBank();
  sel.onchange=()=>{
   const saved=bank[k][+sel.value];del.disabled=!sel.value;if(!sel.value||!saved)return;
   for(const a of keys)if(typeof saved.values?.[a]===typeof c[a])c[a]=saved.values[a];
   if(k==='look')c.angle='custom';
   sync();paint()
  };
  id('New'+k).onclick=()=>{row.hidden=!row.hidden;if(!row.hidden){input.value='';input.focus()}};
  id('Ok'+k).onclick=()=>{
   const name=input.value.trim();if(!name){input.focus();return}
   const x={name,values:Object.fromEntries(keys.map(a=>[a,c[a]]))},idx=bank[k].findIndex(x=>x.name===name);
   if(idx<0)bank[k].push(x);else bank[k][idx]=x;
   row.hidden=true;storeBank(String(idx<0?bank[k].length-1:idx))
  };
  input.onkeydown=e=>{if(e.key==='Enter'){e.preventDefault();id('Ok'+k).click()}};
  del.onclick=()=>{if(sel.value){bank[k].splice(+sel.value,1);storeBank('')}}
 }
 function view(on){
  queue=on;id('Columns').hidden=id('Foot').hidden=on;id('List').hidden=!on;
  id('View').setAttribute('aria-pressed',String(!on));id('Queue').setAttribute('aria-pressed',String(on));
  if(on){stopDraft();update()}else{if(!current)paint();else showJob();resize()}
 }
 function showJob(){
  const q=current;
  if(!q||closed)return;
  state();
  if(q.state==='failed'||q.state==='stopped'||!jobs.includes(q)){
   current=null;state();paint();
   note(q.error?t(q.error):t('stopped'),!!q.error);return
  }
  if(q.blob&&screen.dataset.job!==q.name){
   screen.dataset.job=q.name;const pic=new Image();
   pic.onload=()=>{
    if(current!==q||closed)return;
    screen.width=pic.width;screen.height=pic.height;ctx.drawImage(pic,0,0)
   };
   pic.src=q.url
  }
  note(progressText(q));bar.value=q.progress
 }
 function state(){
  const busy=current&&!current.blob;
  options.disabled=fit.disabled=!!current;
  id('CloseOpt').hidden=id('Add').hidden=!!current;
  go.hidden=!!busy;go.textContent=t(current?'edit':'go');
  go.className=current?'flat':'solid';
  stop.hidden=bar.hidden=!busy;save.hidden=!current?.blob;
  if(!current)screen.dataset.job=''
 }
 function enqueue(direct){
  if(current||!cache||submitting)return;
  if(!probeReady&&c.device==='gpu'){note(t('probing'));return}
  if(c.width*c.height>16777216){note(t('large'),true);return}
  const cacheSet=new Set([cache,...jobs.map(j=>j.cache)]);
  if([...cacheSet].reduce((n,v)=>n+v.memory,0)>620e6||jobs.length>=100){note(t('queueLimit'),true);return}
  submitting=true;
  try{
   rememberOptions();
   const frame=cameraFor(cache,c,c.width,c.height),num=++seq,ext=c.format==='webp'?'webp':'png';
   const q={num,cache,frame,thumb:thumb(screen),name:fileStem()+'_'+String(num).padStart(3,'0')+'_'+frame.W+'x'+frame.H+'.'+ext,state:'waiting',progress:0};
   const immediate=direct&&!active&&!paused&&!hasPending();
   jobs.push(q);
   if(immediate&&!c.close){
    current=q;stopDraft();draft.destroy();
    const snapshot=document.createElement('canvas');snapshot.width=screen.width;snapshot.height=screen.height;snapshot.getContext('2d').drawImage(screen,0,0);
    screen.width=c.width;screen.height=c.height;ctx.drawImage(snapshot,0,0,c.width,c.height);
    state()
   }
   update();advance();
   if(c.close){d.close();return}
   if(!immediate){
    if(direct)view(true);else note(t('added')+' · '+num)
   }
  }finally{submitting=false}
 }
 function command(name,key,icon=null,disabled=false){
  return '<button type="button" class="flat '+(icon?'mini':'')+'" data-command="'+name+'" '+(disabled?'disabled ':'')+'title="'+caption(key)+'" aria-label="'+caption(key)+'">'+(icon?ic(icon):caption(key))+'</button>'
 }
 function card(q){
  const k=q.state,wait=k==='waiting',live=k==='running'||k==='encoding',held=jobs.filter(j=>j.state==='waiting');
  let buttons=wait?command('up','up','up',q===held[0])+command('down','down','down',q===held.at(-1)):'';
  if(wait||live)buttons+=command('cancel',wait?'cancelTask':'cancel');
  if(q.blob)buttons+=command('download','saveFile');
  if(!live&&!wait)buttons+=command('retry','repeat','rotate');
  if(k==='failed'&&q.frame.device==='gpu')buttons+=command('cpu','retryCPU');
  buttons+=command('remove','remove','trash');
  return '<div class="rfCard '+(live?'current':'')+'" data-num="'+q.num+'"><img class="rfShot" alt="" src="'+(q.url||q.thumb)+'">'+
   '<div class="rfMeta"><b title="'+esc(q.name)+'">'+esc(q.name)+'</b><small>'+q.frame.W+' × '+q.frame.H+' · '+q.frame.device.toUpperCase()+' · '+t(q.frame.format)+' · '+q.frame.ns+'×'+'</small>'+
   '<span class="'+(q.error?'warn':'')+'">'+esc(progressText(q))+'</span>'+(live?'<progress value="'+q.progress+'"></progress>':'')+'</div><div class="rfBtns">'+buttons+'</div></div>'
 }
 id('Items').onclick=e=>{
  const b=e.target.closest('button');if(!b)return;
  const q=jobs.find(j=>j.num===+b.closest('.rfCard').dataset.num);
  if(!q)return;
  const action=b.dataset.command;
  if(action==='retry'||action==='cpu')return retry(q,action==='cpu');
  if(action==='download')return download(q);
  if(action==='cancel')return cancel(q);
  if(action==='remove')return purge(q);
  if(q.state!=='waiting')return;
  const pending=jobs.filter(j=>j.state==='waiting'),other=pending[pending.indexOf(q)+(action==='up'?-1:1)];
  if(other){const a=jobs.indexOf(q),b=jobs.indexOf(other);[jobs[a],jobs[b]]=[jobs[b],jobs[a]];update()}
 };
 function refresh(progress){
  if(closed)return;
  id('Count').hidden=!jobs.length;id('Count').textContent=String(jobs.length);
  if(current)showJob();
  if(!queue)return;
  if(progress&&active){
   const el=id('Items').querySelector('[data-num="'+active.num+'"] .rfMeta');
   if(el?.querySelector('progress')){el.querySelector('span').textContent=progressText(active);el.querySelector('progress').value=active.progress;return}
  }
  id('Pause').textContent=t(paused?'resume':'pause');
  id('Zip').disabled=!jobs.some(j=>j.blob);
  id('Clean').disabled=!jobs.some(j=>j.saved||j.state==='stopped');
  id('Items').innerHTML=jobs.map(card).join('')||'<p class="rfEmpty">'+caption('noJobs')+'</p>'
 }
 id('Queue').onclick=()=>view(true);id('View').onclick=()=>view(false);
 id('Pause').onclick=pause;
 id('Clean').onclick=()=>{for(const q of jobs.slice())if(q.saved||q.state==='stopped')purge(q)};
 id('Zip').onclick=async()=>{id('Zip').disabled=true;try{await archive()}catch{notify(t('failed'))}finally{refresh()}};
 go.onclick=()=>{
  if(current?.blob){current=null;state();paint();return}
  enqueue(true)
 };
 id('Add').onclick=()=>enqueue(false);
 stop.onclick=()=>{if(current)cancel(current)};
 save.onclick=()=>{if(current)download(current)};
 fit.onclick=()=>{c.zoom=1;c.panX=c.panY=0;sync();paint()};
 screen.oncontextmenu=e=>e.preventDefault();
 screen.onpointerdown=e=>{
  if(current||!cache)return;
  e.preventDefault();screen.setPointerCapture(e.pointerId);
  handle={id:e.pointerId,x:e.clientX,y:e.clientY,pan:e.shiftKey||e.button!==0}
 };
 screen.onpointermove=e=>{
  if(!handle||e.pointerId!==handle.id||current)return;
  const dx=e.clientX-handle.x,dy=e.clientY-handle.y;handle.x=e.clientX;handle.y=e.clientY;
  if(handle.pan){
   let k=2*cache.dist/c.zoom*(c.projection==='ortho'?1:Math.tan(c.fov*RAD/2))/screen.clientHeight;
   c.panX=round(c.panX-dx*k,3);c.panY=round(c.panY+dy*k,3)
  }else{
   c.yaw=round(((c.yaw-dx*.52+540)%360+360)%360-180);c.pitch=round(clamp(c.pitch+dy*.52,-90,90));c.angle='custom'
  }
  sync();paint()
 };
 screen.onpointerup=screen.onlostpointercapture=screen.onpointercancel=e=>{if(handle&&handle.id===e.pointerId){handle=null;paint()}};
 screen.onwheel=e=>{e.preventDefault();if(current)return;c.zoom=round(clamp(c.zoom*Math.exp(-e.deltaY*.0012),.1,10));sync();paint()};
 const observer=new ResizeObserver(resize);observer.observe(stage);
 function dispose(){
  if(rows.length)rememberOptions();
  closed=true;stopDraft();draft.destroy();observer.disconnect();freeParts(group);cache=null;
  if(display?.node===box){display=null;d.classList.remove('rfStudio')}
  box.remove()
 }
 d.addEventListener('close',dispose,{once:true});
 display={node:box,update:refresh,tile(q,a){
  if(q===current&&!queue&&!closed)ctx.putImageData(new ImageData(a.data,a.w,a.h),a.x,a.y)
 }};
 id('View').disabled=!rows.length;turn();sync();state();
 view(!rows.length||hasPending()||jobs.some(j=>!j.saved&&j.blob));
 if(rows.length)restart();
 refresh();
 probe().then(()=>{if(!closed){probeReady=true;optionsUI()}})
}
window.RFStudio={api:2,open,hasJobs:()=>jobs.length>0,hasPending,unsaved:()=>hasPending()||jobs.some(j=>j.blob&&!j.saved)};
// Final denoise and compression also run outside the editor's event loop.
function encodeWorker(){
 const put=n=>new Uint8Array([n>>>24,n>>>16,n>>>8,n]);
 function chunk(tag,data){
  const name=new TextEncoder().encode(tag);
  let hash=0xffffffff;
  for(const a of [name,data])for(let i=0;i<a.length;i++)hash=crcTable[(hash^a[i])&255]^(hash>>>8);
  return [put(data.length),name,data,put(~hash)]
 }
 const crcTable=Uint32Array.from({length:256},(_,c)=>{for(let k=0;k<8;k++)c=(c>>>1)^((c&1)?0xedb88320:0);return c});
 async function png16(W,H,data){
  // RGBA, big endian. Filter 1 (Sub) keeps long smooth stretches compact.
  const row=1+W*8,b=new Uint8Array(row*H);
  for(let y=0;y<H;y++){
   let k=y*row;b[k++]=1;
   for(let p=y*W*4,j=0;j<W*4;j++,p++){
    const prev=j<4?0:data[p-4];
    b[k++]=(data[p]>>>8)-(prev>>>8);b[k++]=data[p]-prev
   }
  }
  const zipped=await new Response(new Blob([b]).stream().pipeThrough(new CompressionStream('deflate'))).arrayBuffer();
  return new Blob([new Uint8Array([137,80,78,71,13,10,26,10]),
   ...chunk('IHDR',new Uint8Array([...put(W),...put(H),16,6,0,0,0])),
   ...chunk('sRGB',new Uint8Array([0])),...chunk('IDAT',new Uint8Array(zipped)),...chunk('IEND',new Uint8Array(0))],{type:'image/png'})
 }
 function filter(a,w,h){const b=new a.constructor(a.length),limit=a.BYTES_PER_ELEMENT===2?1780*257*257:1780;
 function pass(input,out,step,edge){
  for(let i=0;i<input.length;i+=4){
   const alpha=input[i+3];
   out[i+3]=alpha;if(!alpha)continue;
   const r=input[i],g=input[i+1],bl=input[i+2];
   const offset=(i/step|0)%edge;
   let R=r,G=g,B=bl,N=1;
   for(let j=Math.max(-2,-offset);j<=Math.min(2,edge-1-offset);j++){
    if(!j)continue;
    const k=i+j*step;
    if(input[k+3]!==alpha)continue;
    const dr=input[k]-r,dg=input[k+1]-g,db=input[k+2]-bl;
    const d=dr*dr+dg*dg+db*db;
    const weight=(j===1||j===-1?.82:.4)*Math.max(0,1-d/limit)**2;
    R+=weight*input[k];G+=weight*input[k+1];B+=weight*input[k+2];N+=weight
   }
   out[i]=R/N;out[i+1]=G/N;out[i+2]=B/N
  }
 }
 pass(a,b,4,w);pass(b,a,4*w,h);
}

 self.onmessage=async({data:{pixels,W,H,format,denoise}})=>{
  try{
   if(denoise)filter(pixels,W,H);
   let blob;
   if(format==='png16')blob=await png16(W,H,pixels);
   else{
    const cv=new OffscreenCanvas(W,H),ctx=cv.getContext('2d');
    ctx.putImageData(new ImageData(pixels,W,H),0,0);
    blob=await cv.convertToBlob({type:format==='webp'?'image/webp':'image/png',quality:.96})
   }
   self.postMessage({blob})
  }catch{self.postMessage({error:'failed'})}
 }
}
// Final GPU frames are drawn in a worker. Probe the same context that will
// actually shade geometry. A software adapter is never labelled as a GPU.
function graphicsWorker(){
 'use strict';
 let gl,cap,scene,vao,draws,tex,shadow,depth,target,accum,Z,paint,ground,combine,frame,deep,side=768;
 const send=m=>self.postMessage(m);
 function init(){
  const c=new OffscreenCanvas(2,2);
  gl=c.getContext('webgl2',{alpha:true,antialias:false,powerPreference:'high-performance'});
  if(!gl)throw Error('unsupported');
  const ext=gl.getExtension('WEBGL_debug_renderer_info'),model=ext&&gl.getParameter(ext.UNMASKED_RENDERER_WEBGL);
  if(!model||/swiftshader|llvmpipe|softpipe|software|basic render|lavapipe|warp\b/i.test(model))throw Error(model?'software':'unsupported');
  c.addEventListener('webglcontextlost',()=>send({error:'gpuLost'}));
  cap={model,precision:!!gl.getExtension('EXT_color_buffer_float'),size:gl.getParameter(gl.MAX_TEXTURE_SIZE)};
  if(cap.size<2048)throw Error('unsupported')
 }
 const common=`#version 300 es
 precision highp float;precision highp int;precision highp sampler2D;
 uniform vec3 eye,R,U,B,L,K,mid,SR,SU;
 uniform vec2 screen,shift,extent;
 uniform float focus,nearZ,farZ,span,ortho;
 vec4 projectCam(vec3 p){
  vec3 v=p-eye;float d=-dot(v,B);float w=ortho>0.5?1.:d;
  vec2 q=vec2(dot(v,R),dot(v,U))*screen.y/(focus*screen);
  float z=ortho>0.5?(2.*d-nearZ-farZ)/(farZ-nearZ):((farZ+nearZ)*d-2.*farZ*nearZ)/(farZ-nearZ);
  return vec4(q,z,w);
 }
 vec3 lightCam(vec3 p){vec3 v=(p-mid)/span;return vec3(dot(v,SR),dot(v,SU),-dot(v,L))*1.90;}
 `;
 const vert=common+`
 layout(location=0) in vec3 pos;
 layout(location=1) in vec3 normal;
 layout(location=2) in vec2 st;
 out vec3 world,norm;out vec2 uv;
 uniform int mode;
 void main(){
  world=pos;norm=normal;uv=st;
  vec4 q=projectCam(pos);
  if(mode==0)q=vec4(lightCam(pos),1.);
  if(mode==2)q.xy=((q.xy+q.w)*screen-2.*shift*q.w)/extent-q.w;
  gl_Position=q;
 }`;
 const quad=common+`
 out vec2 tc;
 void main(){tc=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(tc*2.-1.,0.,1.);}`;
 const fs=common+`
 uniform vec3 pigment,tint,flatBG;
 uniform float shine,alpha,fade,scuff,gain,bottom,softness;
 uniform int backdrop,shadowOn,edge,hasMap,filterN;
 uniform sampler2D envZ,camZ,decal,scratch;
 uniform vec3 bleach,offsetMM,sX,sY,sZ;
 uniform float damage,pixelSize;
 out vec4 pixel;
 const float tau=6.2831853;
 float sat(float a){return clamp(a,0.,1.);}
 vec3 gammaCorrect(vec3 c){return max(12.92*min(c,vec3(.0031308)),1.055*pow(max(c,vec3(0.)),vec3(.41666667))-.055);}
 vec2 frameUV(){return (gl_FragCoord.xy+shift)/screen;}
 vec3 backdropColor(vec2 uv){
  if(backdrop==2)return vec3(1.);
  if(backdrop==3)return flatBG;
  if(backdrop==4)return vec3(0.);
  vec2 q=uv-vec2(.5,.62);float r=dot(q*q,vec2(1.75,.7));
  if(backdrop==1)return vec3(.83,.96,1.2)*(.038+.076*max(0.,1.-r*1.6)-.027*(1.-uv.y));
  return vec3(.938,.974,1.045)*(.82-.18*(1.-uv.y)-.19*r);
 }
 float visibility(vec3 p,float NL){
  vec3 s=lightCam(p)*.5+.5;
  if(any(lessThan(s,vec3(0.)))||any(greaterThan(s,vec3(1.))))return 1.;
  float bias=.00026+.00039*(1.-NL);
  float blur=softness*(.0011+min(.016,max(0.,s.z-texture(envZ,s.xy).r)*.18));
  float a=0.;
  for(int i=0;i<32;i++){
   if(i>=filterN)break;
   float t=(float(i)+.5)/float(filterN),ang=float(i)*2.39996;
   vec2 v=vec2(cos(ang),sin(ang))*sqrt(t)*blur;
   a+=step(s.z-bias-length(v)*(1.-NL)*1.6,texture(envZ,s.xy+v).r);
  }
  return a/float(filterN);
 }
 float ambient(vec3 p,vec3 n){
  vec4 c=projectCam(p);
  vec2 uv=c.xy/c.w*.5+.5;
  float reach=clamp(.065*span,2.,23.);
  float plane=ortho>.5?focus:focus*c.w;
  float ao=0.;
  for(int i=0;i<20;i++){
   if(i>=min(filterN,20))break;
   float a=2.39996*float(i),r=(.5+float(i))/float(min(filterN,20));
   vec2 st=uv+vec2(cos(a),sin(a))*(reach*.5*r*r/plane)*screen.y/screen;
   if(any(lessThan(st,vec2(0.)))||any(greaterThan(st,vec2(1.))))continue;
   float z=texture(camZ,st).r;
   if(z>=1.)continue;
   float d=ortho>.5?mix(nearZ,farZ,z):nearZ*farZ/(farZ-z*(farZ-nearZ));
   vec2 xy=(st*2.-1.)*screen/screen.y*focus*(ortho>.5?1.:d);
   vec3 v=eye-B*d+xy.x*R+xy.y*U-p;
   float dist=length(v);
   ao+=sat((dot(v,n)-span*.0006)/max(dist,.0001))*sat(1.-dist/reach);
  }
  return sat(ao*2.35/float(min(filterN,20)));
 }
 `;
 function program(vertex,frag){
  const prog=gl.createProgram();
  for(let [type,src] of [[gl.VERTEX_SHADER,vertex],[gl.FRAGMENT_SHADER,frag]]){
   const shader=gl.createShader(type);gl.shaderSource(shader,src);gl.compileShader(shader);
   if(!gl.getShaderParameter(shader,gl.COMPILE_STATUS))throw Error(gl.getShaderInfoLog(shader));
   gl.attachShader(prog,shader);gl.deleteShader(shader)
  }
  gl.linkProgram(prog);if(!gl.getProgramParameter(prog,gl.LINK_STATUS))throw Error(gl.getProgramInfoLog(prog));
  const table={};
  for(let i=0;i<gl.getProgramParameter(prog,gl.ACTIVE_UNIFORMS);i++){
   const {name,type}=gl.getActiveUniform(prog,i),loc=gl.getUniformLocation(prog,name);
   table[name]=v=>{if(type===gl.FLOAT_VEC3)gl.uniform3fv(loc,v);else if(type===gl.FLOAT_VEC2)gl.uniform2fv(loc,v);else if(type===gl.FLOAT)gl.uniform1f(loc,v);else gl.uniform1i(loc,v)}
  }
  return function(values){gl.useProgram(prog);for(const k in values)if(table[k])table[k](values[k])}
 }
 function compile(){
  Z=program(vert,common+'void main(){}');
  paint=program(vert,fs+`
   in vec3 world,norm;in vec2 uv;
   void main(){
    vec3 n=normalize(length(norm)>.01?norm:cross(dFdx(world),dFdy(world)));
    vec3 v=ortho>.5?B:normalize(eye-world);
    if(dot(n,v)<0.)n=-n;
    vec3 col=pigment;
    if(hasMap==1)col*=texture(decal,uv).rgb;
    float streak=0.;
    if(scuff>0. && damage>0.){
     mat3 local=transpose(mat3(sX,sY,sZ));
     vec3 p=(local*world+offsetMM)/64.;
     vec3 w=local*n;w*=w;w*=w;w/=dot(w,vec3(1.));
     float distanceMM=ortho>.5?1.:length(eye-world);
     float level=floor(log2(max(1.,pixelSize*distanceMM*16.))+.5);
     vec3 lines=vec3(textureLod(scratch,p.yz,level).r,textureLod(scratch,p.zx,level).r,textureLod(scratch,p.xy,level).r);
     streak=scuff*damage*dot(w,lines);
    }
    float nd=sat(dot(n,L)),lit=visibility(world,nd),occ=ambient(world,n),ao=1.-.83*occ;
    float rim=sat(dot(n,K)),fr=.035+.69*pow(1.-sat(dot(v,n)),5.);
    float scatter=streak*(.019+.061*nd+.115*fr+.037*rim);
    col+=bleach*fade+(vec3(1.)-col)*scatter;
    float g=shine*(1.-.58*streak);
    float fill=(.48+n.y*.12)*(edge==1?.59:1.);
    vec3 body=col*((fill+.49*sat(dot(n,K)))*vec3(.9,.98,1.1)*ao+tint*nd*lit*(edge==1?1.08:.81))*(1.-.25*occ);
    vec3 r=reflect(-v,n);
    float f=max(g>.95?.45:0.,fr);
    float spec=(.16+.1*r.y+lit*4.85*pow(sat(dot(r,L)),g*34.+4.)+3.6*pow(sat(dot(r,K)),g*24.+5.))*g;
    vec3 lin=max(vec3(0.),(body*(1.-f*.44)+f*spec*ao)*gain);
    lin=mix(lin,.72+.28*(1.-exp(-3.57*(lin-.72))),step(.72,lin));
    pixel=vec4(gammaCorrect(lin),alpha);
   }`);
  ground=program(quad,fs+`
   void main(){
    vec2 uv=frameUV();vec3 col=backdropColor(uv);
    if(backdrop==4){pixel=vec4(0.);return;}
    if(shadowOn==1){
     vec2 o=(uv*2.-1.)*screen/screen.y*focus;
     vec3 axis=o.x*R+o.y*U,d=ortho>.5?-B:axis-B,e=ortho>.5?eye+axis:eye;
     if(d.y<-.0002&&e.y>bottom){
      vec3 pos=e+d*((bottom-e.y)/d.y);
      col*=(.51+.49*visibility(pos,1.))*(1.-.91*ambient(pos,vec3(0.,1.,0.)));
     }
    }
    pixel=vec4(gammaCorrect(col),1.);
   }`);
  combine=program(quad,common+'in vec2 tc;uniform sampler2D img;out vec4 pixel;void main(){pixel=texelFetch(img,ivec2(gl_FragCoord.xy),0);}')
 }
 function texture(w,h,fmt,type,bytes=null){
  const t=gl.createTexture();gl.bindTexture(gl.TEXTURE_2D,t);
  for(const name of [gl.TEXTURE_MIN_FILTER,gl.TEXTURE_MAG_FILTER])gl.texParameteri(gl.TEXTURE_2D,name,bytes?gl.LINEAR:gl.NEAREST);
  for(const name of [gl.TEXTURE_WRAP_S,gl.TEXTURE_WRAP_T])gl.texParameteri(gl.TEXTURE_2D,name,gl.CLAMP_TO_EDGE);
  gl.texImage2D(gl.TEXTURE_2D,0,fmt,w,h,0,fmt===gl.DEPTH_COMPONENT24?gl.DEPTH_COMPONENT:gl.RGBA,type,bytes);
  return t
 }
 function buffer(w,h,color=false){
  const fb=gl.createFramebuffer();gl.bindFramebuffer(gl.FRAMEBUFFER,fb);
  const tex=color?texture(w,h,deep?gl.RGBA16F:gl.RGBA8,deep?gl.HALF_FLOAT:gl.UNSIGNED_BYTE):texture(w,h,gl.DEPTH_COMPONENT24,gl.UNSIGNED_INT);
  gl.framebufferTexture2D(gl.FRAMEBUFFER,color?gl.COLOR_ATTACHMENT0:gl.DEPTH_ATTACHMENT,gl.TEXTURE_2D,tex,0);
  if(color){
   const rb=gl.createRenderbuffer();gl.bindRenderbuffer(gl.RENDERBUFFER,rb);gl.renderbufferStorage(gl.RENDERBUFFER,gl.DEPTH_COMPONENT24,w,h);
   gl.framebufferRenderbuffer(gl.FRAMEBUFFER,gl.DEPTH_ATTACHMENT,gl.RENDERBUFFER,rb)
  }else{gl.drawBuffers([gl.NONE]);gl.readBuffer(gl.NONE)}
  if(gl.checkFramebufferStatus(gl.FRAMEBUFFER)!==gl.FRAMEBUFFER_COMPLETE)throw Error('buffer');
  return {tex,bind(){gl.bindFramebuffer(gl.FRAMEBUFFER,fb);gl.viewport(0,0,w,h)}}
 }
 function bind(tex,i){gl.activeTexture(gl.TEXTURE0+i);gl.bindTexture(gl.TEXTURE_2D,tex)}
 function build(s){
  compile();scene=s;vao=gl.createVertexArray();gl.bindVertexArray(vao);
  const put=(kind,data)=>{const b=gl.createBuffer();gl.bindBuffer(kind,b);gl.bufferData(kind,data,gl.STATIC_DRAW)};
  [s.pos,s.nrm,s.uv].forEach((a,i)=>{if(!a.length)return;put(gl.ARRAY_BUFFER,a);gl.enableVertexAttribArray(i);gl.vertexAttribPointer(i,i===2?2:3,gl.FLOAT,false,0,0)});
  put(gl.ELEMENT_ARRAY_BUFFER,s.tri);
  tex=s.tex.map(t=>texture(t.w,t.h,gl.SRGB8_ALPHA8,gl.UNSIGNED_BYTE,t.d));
  tex.push(texture(1,1,gl.RGBA8,gl.UNSIGNED_BYTE,new Uint8Array([255,255,255,255])));
  draws=[];
  for(let i=0;i<s.faces.length;){
   const id=s.faces[i],b=i;while(i<s.faces.length&&s.faces[i]===id)i++;
   draws.push({offset:12*b,count:3*(i-b),m:s.mat[id]})
  }
  draws.sort((a,b)=>b.m.alpha-a.m.alpha);
  shadow=buffer(2048,2048);depth=buffer(1536,1536);
  deep=cap.precision;target=buffer(side,side,true);accum=buffer(side,side,true);
  gl.disable(gl.DITHER);gl.enable(gl.DEPTH_TEST)
 }
 let scratches;
 function attachWear(){
  gl.activeTexture(gl.TEXTURE4);
  if(!scratches){
   scratches=gl.createTexture();bind(scratches,4);
   gl.pixelStorei(gl.UNPACK_ALIGNMENT,1);
   const levels=makeScratchMap();
   for(let i=0;i<levels.length;i++){
    const n=1024>>i;
    gl.texImage2D(gl.TEXTURE_2D,i,gl.R8,n,n,0,gl.RED,gl.UNSIGNED_BYTE,levels[i])
   }
   gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_NEAREST);
   gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.LINEAR);
   gl.pixelStorei(gl.UNPACK_ALIGNMENT,4);
  }else bind(scratches,4)
 }
 function setup(f){
  if(f.scuff>0)attachWear();else bind(tex[tex.length-1],4);
  if(f.deep&&!deep)throw Error('precision');
  const L=f.key,r=Math.hypot(L[0],L[2])<.00001?[1,0,0]:[L[2],0,-L[0]],v=Math.hypot(...r)||1,sr=r.map(x=>x/v);
  const su=[-L[1]*sr[2],L[2]*sr[0]-L[0]*sr[2],L[1]*sr[0]];
  frame={eye:f.eye,R:f.right,U:f.up,B:f.back,focus:f.focus,L,K:f.rim,SR:sr,SU:su,screen:[f.W,f.H],mid:f.center,span:f.scale,ortho:+f.ortho,nearZ:Math.max(.01,f.depth-f.scale*.75),farZ:f.depth+f.scale*1.6,
   bottom:f.ymin,shadowOn:+f.shadow,backdrop:['studio','graphite','white','customColor','clear'].indexOf(f.bg),flatBG:f.color.slice(0,3),
   gain:f.gain,scuff:f.scuff,fade:f.fade,tint:f.light==='warm'?[1.12,.93,.73]:[1.02,1,.97],edge:+(f.light==='edge'),softness:f.light==='edge'?.56:1,
   filterN:Math.min(32,8+f.ns*2),envZ:0,camZ:1,decal:2,scratch:4,pixelSize:2*f.focus/(f.H*Math.sqrt(f.ns)),extent:[side,side],mode:2};
  gl.disable(gl.BLEND);gl.enable(gl.DEPTH_TEST);gl.bindVertexArray(vao);
  for(let mode=0;mode<2;mode++){
   (mode?depth:shadow).bind();gl.clear(gl.DEPTH_BUFFER_BIT);Z({...frame,mode});
   gl.drawElements(gl.TRIANGLES,scene.tri.length,gl.UNSIGNED_INT,0)
  }
  bind(shadow.tex,0);bind(depth.tex,1);
 }
 function draw(d){
  const {w,h,x,y}=d;
  const offs=[x,f.H-y-h];
  gl.enable(gl.SCISSOR_TEST);gl.scissor(0,0,w,h);
  accum.bind();gl.clearColor(0,0,0,0);gl.clear(gl.COLOR_BUFFER_BIT);
  for(let pass=0;pass<f.ns;pass++){
   const shift=[offs[0]+f.sub[2*pass]-.5,offs[1]+.5-f.sub[2*pass+1]];
   target.bind();gl.clear(gl.DEPTH_BUFFER_BIT);gl.disable(gl.DEPTH_TEST);gl.disable(gl.BLEND);
   ground({...frame,shift});gl.drawArrays(gl.TRIANGLES,0,3);
   gl.enable(gl.DEPTH_TEST);paint({...frame,shift});
   gl.blendFuncSeparate(gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA,gl.ONE,gl.ONE_MINUS_SRC_ALPHA);
   for(const {m,count,offset} of draws){
    if(m.alpha<.995)gl.enable(gl.BLEND);
    bind(m.map<0?tex[tex.length-1]:tex[m.map],2);
    paint({pigment:m.c,alpha:m.alpha,shine:m.gloss,hasMap:+(m.map>=0),bleach:m.delta,
           damage:m.scarring,offsetMM:m.shift,sX:m.sX,sY:m.sY,sZ:m.sZ});
    gl.drawElements(gl.TRIANGLES,count,gl.UNSIGNED_INT,offset)
   }
   accum.bind();gl.disable(gl.DEPTH_TEST);gl.enable(gl.BLEND);
   gl.blendColor(0,0,0,1/(pass+1));gl.blendFunc(gl.CONSTANT_ALPHA,gl.ONE_MINUS_CONSTANT_ALPHA);
   bind(target.tex,3);combine({img:3});gl.drawArrays(gl.TRIANGLES,0,3)
  }
  gl.disable(gl.SCISSOR_TEST);gl.disable(gl.BLEND);
  const bytes=new Uint8ClampedArray(w*h*4),data=deep?new Float32Array(bytes.length):new Uint8Array(bytes.length);
  gl.readPixels(0,0,w,h,gl.RGBA,deep?gl.FLOAT:gl.UNSIGNED_BYTE,data);
  if(gl.isContextLost()||gl.getError()!==gl.NO_ERROR)throw Error('GPU readback');
  const raw=f.deep?new Uint16Array(bytes.length):null;
  for(let j=0;j<h;j++)for(let i=0;i<w;i++){
   let p=(j*w+i)*4,k=((h-j-1)*w+i)*4,a=data[k+3];
   if(!a)continue;
   for(let q=0;q<4;q++){
    let val=Math.min(1,Math.max(0,q===3?(deep?a:a/255):data[k+q]/a));
    bytes[p+q]=val*255;if(raw)raw[p+q]=val*65535+.49
   }
  }
  self.postMessage({id:d.id,x,y,w,h,data:bytes,raw},raw?[bytes.buffer,raw.buffer]:[bytes.buffer])
 }
 let f;
 self.onmessage=e=>{
  try{
   const d=e.data;
   if(!gl)init();
   if(d.probe){send({cap});return}
   if(d.scene){build(d.scene);send({ready:true});return}
   if(d.frame){f=d.frame;setup(f);return}
   draw(d)
  }catch(err){
   if(e.data.probe)send({cap:{error:err.message==='software'?'software':'unsupported'}});
   else{console.error(err.message);send({error:'gpuLost'})}
  }
 }
}
function studioWorker(){
 'use strict';
 let pos,nrm,uv,tri,mat,faces,tex,order,tree,head,sc;
 const stack=new Int32Array(96),PI=Math.PI,TAU=PI*2,abs=Math.abs,min=Math.min,max=Math.max,sqrt=Math.sqrt;
 let face=-1,tu=0,tv=0;
 function build(s){
  ({pos,nrm,uv,tri,mat,faces,tex}=s);
  const n=faces.length;order=new Uint32Array(n);tree=new Float32Array(8*(n*2+2));head=0;
  let mids=new Float32Array(n*3);
  for(let i=0;i<n;i++){
   order[i]=i;
   let a=tri[3*i]*3,b=tri[3*i+1]*3,c=tri[3*i+2]*3;
   for(let j=0;j<3;j++)mids[3*i+j]=(pos[a+j]+pos[b+j]+pos[c+j])/3
  }
  // Binned surface-area heuristic over centroid bounds. Overlapping triangles
  // are especially costly for thin gears, perforated beams and shadow rays.
  const bins=10,hist=new Float64Array(7*bins),costs=new Float64Array(bins);
  function split(lo,hi,depth=0){
   const id=head;head+=8;
   let lx=Infinity,ly=Infinity,lz=Infinity,hx=-Infinity,hy=-Infinity,hz=-Infinity;
   let X=Infinity,Y=Infinity,Z=Infinity,U=-Infinity,V=-Infinity,W=-Infinity;
   for(let i=lo;i<hi;i++){
    let j=order[i]*3;
    X=min(X,mids[j]);Y=min(Y,mids[j+1]);Z=min(Z,mids[j+2]);
    U=max(U,mids[j]);V=max(V,mids[j+1]);W=max(W,mids[j+2]);
    for(let k=j;k<j+3;k++){
     const a=tri[k]*3,x=pos[a],y=pos[a+1],z=pos[a+2];
     lx=min(lx,x);ly=min(ly,y);lz=min(lz,z);hx=max(hx,x);hy=max(hy,y);hz=max(hz,z)
    }
   }
   tree[id]=lx-.0001;tree[id+1]=ly-.0001;tree[id+2]=lz-.0001;
   tree[id+3]=hx+.0001;tree[id+4]=hy+.0001;tree[id+5]=hz+.0001;
   const count=hi-lo;
   if(count<=4||depth>56){tree[id+6]=lo;tree[id+7]=hi;return id}
   const x=U-X,y=V-Y,z=W-Z;
   let axis=x>y?(x>z?0:2):(y>z?1:2),p=([X,Y,Z][axis]+[U,V,W][axis])*.5,best=Infinity;
   if(count>=18)for(let ax=0;ax<3;ax++){
    const start=[X,Y,Z][ax],span=[x,y,z][ax];if(span<.0001)continue;
    const k=bins/span;
    for(let j=0;j<hist.length;j+=7){
     hist[j]=hist[j+1]=hist[j+2]=Infinity;hist[j+3]=hist[j+4]=hist[j+5]=-Infinity;hist[j+6]=0
    }
    for(let i=lo;i<hi;i++){
     let f=order[i]*3,b=min(bins-1,((mids[f+ax]-start)*k)|0)*7;
     hist[b+6]++;
     for(let j=f;j<f+3;j++){
      const v=tri[j]*3;
      for(let d=0;d<3;d++){hist[b+d]=min(hist[b+d],pos[v+d]);hist[b+3+d]=max(hist[b+3+d],pos[v+d])}
     }
    }
    for(let step=-1;step<=1;step+=2){
     let a=Infinity,b=Infinity,c=Infinity,d=-Infinity,e=-Infinity,g=-Infinity,total=0;
     for(let j=step<0?bins-1:0;j>=0&&j<bins;j+=step){
      const o=j*7;
      a=min(a,hist[o]);b=min(b,hist[o+1]);c=min(c,hist[o+2]);
      d=max(d,hist[o+3]);e=max(e,hist[o+4]);g=max(g,hist[o+5]);total+=hist[o+6];
      const cost=((d-a)*(e-b)+(e-b+d-a)*(g-c))*total;
      if(step<0)costs[j]=cost;
      else if(total>0&&total<count&&cost+costs[j+1]<best){
       best=cost+costs[j+1];axis=ax;p=start+(j+1)/k
      }
     }
    }
   }
   let m=lo;
   for(let i=lo;i<hi;i++)if(mids[3*order[i]+axis]<p){const a=order[m];order[m++]=order[i];order[i]=a}
   if(m===lo||m===hi)m=(lo+hi)>>1;
   tree[id+6]=-1-axis;split(lo,m,depth+1);tree[id+7]=split(m,hi,depth+1);return id
  }
  split(0,n);mids=null;tree=tree.slice(0,head)
 }
 function trace(ox,oy,oz,dx,dy,dz,limit,any=false){
  const ix=1/(dx||1e-22),iy=1/(dy||1e-22),iz=1/(dz||1e-22);
  let sp=1;stack[0]=0;face=-1;
  while(sp){
   const t=stack[--sp];
   const xa=(tree[t]-ox)*ix,xb=(tree[t+3]-ox)*ix,ya=(tree[t+1]-oy)*iy,yb=(tree[t+4]-oy)*iy,za=(tree[t+2]-oz)*iz,zb=(tree[t+5]-oz)*iz;
   const x1=ix<0?xb:xa,x2=ix<0?xa:xb,y1=iy<0?yb:ya,y2=iy<0?ya:yb,z1=iz<0?zb:za,z2=iz<0?za:zb;
   if(x1>y2||y1>x2||z1>x2||z1>y2||x1>z2||y1>z2||x2<0||y2<0||z2<0||x1>limit||y1>limit||z1>limit)continue;
   const start=tree[t+6],end=tree[t+7];
   if(start<0){
    if((start===-1?dx:start===-2?dy:dz)>0){stack[sp++]=end;stack[sp++]=t+8}
    else {stack[sp++]=t+8;stack[sp++]=end}
    continue
   }
   for(let k=start;k<end;k++){
    const f=order[k],a=tri[f*3]*3,b=tri[f*3+1]*3,c=tri[f*3+2]*3;
    const ax=pos[a],ay=pos[a+1],az=pos[a+2],x=pos[b]-ax,y=pos[b+1]-ay,z=pos[b+2]-az;
    const X=pos[c]-ax,Y=pos[c+1]-ay,Z=pos[c+2]-az;
    const h=dy*Z-dz*Y,j=dz*X-dx*Z,l=dx*Y-dy*X,det=x*h+y*j+z*l;
    if(abs(det)<1e-10)continue;
    const sx=ox-ax,sy=oy-ay,sz=oz-az,inv=1/det,u=(sx*h+sy*j+sz*l)*inv;
    if(u<0||u>1)continue;
    const qx=sy*z-sz*y,qy=sz*x-sx*z,qz=sx*y-sy*x,v=(dx*qx+dy*qy+dz*qz)*inv;
    if(v<0||u+v>1)continue;
    const d=(X*qx+Y*qy+Z*qz)*inv;
    if(d>.0018&&d<limit){
     face=f;if(any)return d;
     limit=d;tu=u;tv=v
    }
   }
  }
  return limit
 }
 const srgb=Float32Array.from({length:256},(_,i)=>{let v=i/255;return v<=.04045?v/12.92:((v+.055)/1.055)**2.4});
 function surface(f,u,v){
  const m=mat[faces[f]],color=m.c;
  if(m.map<0)return color;
  const t=tex[m.map],a=2*tri[f*3],b=2*tri[f*3+1],c=2*tri[f*3+2],w=1-u-v;
  const i=4*(min(t.h-1,max(0,Math.floor((uv[a+1]*w+uv[b+1]*u+uv[c+1]*v)*t.h)))*t.w+min(t.w-1,max(0,Math.floor((uv[a]*w+uv[b]*u+uv[c]*v)*t.w))));
  return [color[0]*srgb[t.d[i]],color[1]*srgb[t.d[i+1]],color[2]*srgb[t.d[i+2]]]
 }
 function unit(x,y,z){const r=1/(Math.hypot(x,y,z)||1);return [x*r,y*r,z*r]}
 let scratches;
 function scratchSample(level,x,y){
  const size=1024>>level,mask=size-1,map=scratches[level];
  x=x*(size/64)-.5;y=y*(size/64)-.5;
  const u=Math.floor(x),v=Math.floor(y),ax=x-u,ay=y-v;
  const x0=u&mask,x1=(u+1)&mask,y0=(v&mask)*size,y1=((v+1)&mask)*size;
  return ((map[y0+x0]*(1-ax)+map[y0+x1]*ax)*(1-ay)+(map[y1+x0]*(1-ax)+map[y1+x1]*ax)*ay)/255
 }
 function localWear(m,x,y,z,nx,ny,nz,footprint){
  const {sX:A,sY:B,sZ:C,shift:S}=m;
  const u=A[0]*x+A[1]*y+A[2]*z+S[0],v=B[0]*x+B[1]*y+B[2]*z+S[1],w=C[0]*x+C[1]*y+C[2]*z+S[2];
  const wx=(A[0]*nx+A[1]*ny+A[2]*nz)**4,wy=(B[0]*nx+B[1]*ny+B[2]*nz)**4,wz=(C[0]*nx+C[1]*ny+C[2]*nz)**4;
  const level=min(10,max(0,Math.floor(Math.log2(max(1,footprint*16))+.5)));
  return (wx*scratchSample(level,v,w)+wy*scratchSample(level,w,u)+wz*scratchSample(level,u,v))/(wx+wy+wz)
 }
 function setCamera(v){
  sc=v;
  if(sc.scuff&&!scratches)scratches=makeScratchMap();
  sc.origin=sc.eye.slice();
  if(!sc.sub)sc.sub=[.5,.5];
  const {right:R,back:B,light}=v;
  const a=light==='edge'?-.93:light==='warm'?.72:-.65,b=light==='edge'?.18:.55;
  sc.L=unit(R[0]*a+B[0]*b,1,R[2]*a+B[2]*b);
  sc.R=unit(-R[0]*a-B[0]*.85,.56,-R[2]*a-B[2]*.85);
  if(v.key)sc.L=v.key;if(v.rim)sc.R=v.rim;
  sc.rad=light==='edge'?.17:.37;
  sc.floor=v.shadow&&v.bg!=='clear'&&v.eye[1]>v.ymin;
  sc.reach=min(28,max(4,v.scale*.107));
  sc.bias=min(.024,max(.004,v.scale*.000036));
  sc.tint=v.light==='warm'?[1.12,.93,.73]:[1.02,1,.97];
  sc.A=Array.from({length:64},(_,i)=>Math.cos(i*TAU/64));sc.B=sc.A.map((_,i)=>Math.sin(i*TAU/64));
 }
 const clamp=x=>min(1,max(0,x)),sq=x=>x*x;
 function base(x,y){
  if(sc.bg==='clear')return [0,0,0,0];
  if(sc.bg==='customColor')return sc.color;
  if(sc.bg==='white')return [1,1,1,1];
  const r=sq(x-.5)*1.75+sq(y-.38)*.7;
  if(sc.bg==='graphite'){let m=.038+.076*max(0,1-r*1.6)-.027*y;return [m*.83,m*.96,m*1.2,1]}
  let m=.82-.18*y-.19*r;
  return [m*.938,m*.974,min(m*1.045,1),1]
 }
 // Disk samples over a finite key light. Visibility and contact darkening
 // are separate so a suspended part casts a genuinely softer shadow.
 function visibility(x,y,z,n,spin){
  const L=sc.L,rad=sc.rad;
  let lit=0;
  for(let i=0;i<n;i++){
   const k=(spin+i*25)&63,r=rad*sqrt((i+.5)/n);
   trace(x,y,z,L[0]+r*sc.A[k],L[1],L[2]+r*sc.B[k],1e6,true);
   if(face<0)lit++
  }
  return lit/n
 }
 function ambient(x,y,z,nx,ny,nz,n,spin){
  const s=nz>=0?1:-1,a=-1/(s+nz),b=nx*ny*a;
  let oc=0;
  for(let i=0;i<n;i++){
   const k=(spin+i*25)&63,t=(i+.5)/n,r=sqrt(t),u=r*sc.A[k],v=r*sc.B[k],w=sqrt(1-t);
   const dx=(1+s*nx*nx*a)*u+b*v+nx*w,dy=s*b*u+(s+ny*ny*a)*v+ny*w,dz=-s*nx*u-ny*v+nz*w;
   const d=trace(x,y,z,dx,dy,dz,sc.reach);
   oc+=sq(1-d/sc.reach)
  }
  return oc/n
 }
 function floorColor(x,y,dx,dy,dz,spin){
  const col=base(x,y);
  if(!sc.floor||dy>-.0002)return col;
  const eye=sc.eye,d=(sc.ymin-eye[1])/dy,px=eye[0]+d*dx,pz=eye[2]+d*dz,py=sc.ymin;
  if(abs(px-sc.center[0])>sc.scale*1.35||abs(pz-sc.center[2])>sc.scale*1.35)return col;
  const light=visibility(px,py,pz,sc.floorN,spin),contact=ambient(px,py,pz,0,1,0,sc.floorN,spin+21);
  const v=(.51+.49*light)*(1-.91*contact);
  return [col[0]*v,col[1]*v,col[2]*v,1]
 }
 function shade(px,py,dx,dy,dz,spin){
  const e=sc.eye,d=trace(e[0],e[1],e[2],dx,dy,dz,1e6),f=face;
  if(f<0)return floorColor(px,py,dx,dy,dz,spin);
  const u=tu,v=tv,w=1-u-v,a=tri[3*f]*3,b=tri[3*f+1]*3,c=tri[3*f+2]*3;
  const albedo=surface(f,u,v),m=mat[faces[f]];
  let nx=nrm[a]*w+nrm[b]*u+nrm[c]*v,ny=nrm[a+1]*w+nrm[b+1]*u+nrm[c+1]*v,nz=nrm[a+2]*w+nrm[b+2]*u+nrm[c+2]*v;
  const len=nx*nx+ny*ny+nz*nz;
  if(len<.1){
   const x=pos[b]-pos[a],y=pos[b+1]-pos[a+1],z=pos[b+2]-pos[a+2],X=pos[c]-pos[a],Y=pos[c+1]-pos[a+1],Z=pos[c+2]-pos[a+2];
   nx=y*Z-z*Y;ny=z*X-x*Z;nz=x*Y-y*X
  }
  const inv=(nx*dx+ny*dy+nz*dz>0?-1:1)/(sqrt(nx*nx+ny*ny+nz*nz)||1);
  nx*=inv;ny*=inv;nz*=inv;
  const offset=sc.bias;
  const x=e[0]+d*dx,y=e[1]+d*dy,z=e[2]+d*dz;
  const X=x+offset*(nx-dx),Y=y+offset*(ny-dy),Z=z+offset*(nz-dz);
  const l=sc.L,r=sc.R;
  const direct=max(0,nx*l[0]+ny*l[1]+nz*l[2]);
  const rim=max(0,nx*r[0]+ny*r[1]+nz*r[2]);
  const key=direct>0?visibility(X,Y,Z,sc.keyN,spin):0;
  const oc=ambient(X,Y,Z,nx,ny,nz,sc.aoN,spin+7);
  const fill=(.48+ny*.12)*(sc.light==='edge'?.59:1);
  const diff=direct*key*(sc.light==='edge'?1.08:.81);
  const back=rim*.49;
  const eye=clamp(-nx*dx-ny*dy-nz*dz),fr=.035+.69*(1-eye)**5;
  const rx=dx+2*eye*nx,ry=dy+2*eye*ny,rz=dz+2*eye*nz;
  const highlight=max(0,rx*l[0]+ry*l[1]+rz*l[2]),edge=max(0,rx*r[0]+ry*r[1]+rz*r[2]);
  let streak=0;
  if(sc.scuff>0&&m.scarring){
   const depth=sc.ortho?1:d,footprint=2*sc.focus*depth/(sc.H*sqrt(sc.ns||1));
   streak=sc.scuff*m.scarring*localWear(m,x,y,z,nx,ny,nz,footprint)
  }
  // Narrow cuts interrupt the specular lobe and scatter side light.
  const scatter=streak*(.019+.061*direct+.115*fr+.037*rim);
  const gloss=m.gloss*(1-.58*streak),reflect=m.metal?max(.45,fr):fr;
  let env=(.16+.1*ry+key*4.85*highlight**(gloss*34+4)+3.6*edge**(gloss*24+5))*gloss;
  let refl=null;
  if(sc.reflect&&gloss>.58){
   const distance=trace(X,Y,Z,rx,ry,rz,sc.scale);
   if(face>=0&&distance>.015){refl=surface(face,tu,tv);env*=.2}
  }
  let behind=null;
  if(m.alpha<.995){
   trace(x+dx*.012,y+dy*.012,z+dz*.012,dx,dy,dz,1e6);
   behind=face>=0?surface(face,tu,tv):base(px,py)
  }
  const out=[0,0,0,1],ao=1-oc*.83;
  for(let i=0;i<3;i++){
   const plastic=albedo[i]+(sc.fade?sc.fade*m.delta[i]:0)+(1-albedo[i])*scatter;
   const body=plastic*((fill+back)*[.9,.98,1.1][i]*ao+sc.tint[i]*diff)*(1-oc*.25);
   const spec=reflect*(env+(refl?.[i]||0)*.81)*ao;
   let lin=(body*(1-reflect*.44)+spec)*sc.gain;
   if(behind)lin=lin*m.alpha+(1-m.alpha)*behind[i];
   out[i]=lin>.72?.72+.28*(1-Math.exp(-3.57*(lin-.72))):lin
  }
  return out
 }
 function byte(x){return x<.0031308?3294.6*x:269.025*x**(1/2.4)-14.025}
 function tile(t){
  const {w,h,x,y}=t,{W,H,right,up,back,focus,ortho}=sc,out=new Uint8ClampedArray(w*h*4);
  const raw=sc.deep?new Uint16Array(out.length):null;
  const mul=2*focus/H,eye=sc.eye,ns=sc.ns||sc.aa*sc.aa;
  let p=0;
  for(let j=y;j<y+h;j++)for(let i=x;i<x+w;i++){
   let R=0,G=0,B=0,A=0;
   for(let q=0;q<ns;q++){
    const px=i+sc.sub[q*2],py=j+sc.sub[q*2+1],ex=(px-W*.5)*mul,ey=(H*.5-py)*mul;
    const ax=right[0]*ex+up[0]*ey,ay=right[1]*ex+up[1]*ey,az=right[2]*ex+up[2]*ey;
    if(ortho){eye[0]=sc.origin[0]+ax;eye[1]=sc.origin[1]+ay;eye[2]=sc.origin[2]+az}
    const spin=((i*1973+j*9277)^(i*j*7919))+q*17;
    const c=shade(px/W,py/H,(ortho?0:ax)-back[0],(ortho?0:ay)-back[1],(ortho?0:az)-back[2],spin);
    R+=c[0];G+=c[1];B+=c[2];A+=c[3]
   }
   if(A){
    out[p]=byte(R/A);out[p+1]=byte(G/A);out[p+2]=byte(B/A);out[p+3]=A*255/ns;
    if(raw){raw[p]=clamp(byte(R/A)/255)*65535+.49;raw[p+1]=clamp(byte(G/A)/255)*65535+.49;raw[p+2]=clamp(byte(B/A)/255)*65535+.49;raw[p+3]=A*65535/ns+.49}
   }
   p+=4
  }
  self.postMessage({id:t.id,x,y,w,h,data:out,raw},raw?[out.buffer,raw.buffer]:[out.buffer])
 }
 self.onmessage=e=>{
  const d=e.data;
  if(d.scene){build(d.scene);self.postMessage({ready:true})}
  else if(d.frame)setCamera(d.frame);
  else tile(d)
 }
}

})();
