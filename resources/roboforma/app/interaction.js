'use strict';
// Temporary transforms live outside the document until placement or mouse-up.
const ghostRoot=new T.Group();
scene.add(ghostRoot);
let pickupSerial=0;
const rotationKeys={KeyW:['X',-1],KeyS:['X',1],KeyA:['Y',1],KeyD:['Y',-1],KeyQ:['Z',1],KeyE:['Z',-1]};
const moveKeys=['ArrowLeft','ArrowRight','ArrowUp','ArrowDown','PageUp','PageDown'];
const pointerInfo=e=>({clientX:e.clientX,clientY:e.clientY,shiftKey:!!e.shiftKey,altKey:!!e.altKey,ctrlKey:!!e.ctrlKey});
const inside=(e,r=surface.domElement.getBoundingClientRect())=>!!e&&e.clientX>=r.left&&e.clientY>=r.top&&e.clientX<r.left+r.width&&e.clientY<r.top+r.height;
function keyboardOffset(key,fine=false){
 const u=(key==='ArrowRight')-(key==='ArrowLeft'),v=(key==='ArrowUp')-(key==='ArrowDown'),h=(key==='PageUp')-(key==='PageDown');
 return V(prefs.plane==='XY'?[u,v,h]:prefs.plane==='YZ'?[h,v,-u]:[u,h,-v]).multiplyScalar(fine?.1:prefs.increment)
}
function projected(p,rect){
 const v=p.clone().project(camera);
 if(!Number.isFinite(v.x)||v.z<=-1||v.z>=1)return null;
 return {x:(1+v.x)*rect.width/2,y:(1-v.y)*rect.height/2,z:v.z}
}
function rebuildTargets(d,rect){
 // Spatial bins are rebuilt only when the camera or viewport changes.
 let bins=new Map(),moving=d.ids;
 const brands=new Set(d.base.map(a=>meta(a.id).b)),types=new Set();
 for(const a of d.base)for(const x of meta(a.id).ports)types.add(x.t);
 for(let b of project.items){
  if(!inWorkspace(b)||b.hide||moving.has(b.u)||!brands.has(meta(b.id).b))continue;
  for(let j=0;j<meta(b.id).ports.length;j++){
   if(d.occupied.has(slotKey(b,j)))continue;
   const t=meta(b.id).ports[j].t;
   if(![...types].some(k=>can(k,t)))continue;
   const y=port(b,j),pt=projected(y.p,rect);if(!pt||pt.x<0||pt.y<0||pt.x>rect.width||pt.y>rect.height)continue;
   let key=Math.floor(pt.x/32)+','+Math.floor(pt.y/32);
   if(!bins.has(key))bins.set(key,[]);
   let depth=-y.p.clone().applyMatrix4(camera.matrixWorldInverse).z;
   let pitch=spacing[meta(b.id).b],px=pitch*rect.height*camera.projectionMatrix.elements[5]/(2*depth);
   bins.get(key).push({b,y,pt,j,r:clamp(.45*px,10,24),pitch,depth})
  }
 }
 d.bins=bins
}
function nearestSnap(d,items,rect,mouse){
 if(!prefs.snap||mouse.shiftKey||d.release||!project.items.length)return null;
 const signature=[rect.width,rect.height,...camera.projectionMatrix.elements,...camera.matrixWorldInverse.elements].join('/');
 if(signature!==d.cameraSignature){rebuildTargets(d,rect);d.cameraSignature=signature}
 if(!d.bins.size)return null;
 let best=Infinity,match=null;
 const cursor={x:mouse.clientX-rect.left,y:mouse.clientY-rect.top};
 for(let a of items){
  const def=meta(a.id),n=def.ports.length;if(!n)continue;
  const center=bound(a).getCenter(V());
  for(let i=0;i<n;i++){
   if(d.occupied.has(slotKey(a,i)))continue;
   let x=port(a,i),tip=projected(x.p,rect);if(!tip)continue;
   // Compare ports in projection. A hole above the work plane can be reached directly.
   let longPin=['Pin','Axle','Screw'].includes(x.t)&&n<=32;
   let grabRadius=x.p.distanceTo(d.grabAt);
   let direct=longPin||isBallJoint(x.t)||/^(IQ|EV3|Spike|Hips|Waist|Neck|Head|Hair|Race|Ball|Wheel|Tire)/.test(x.t)||grabRadius<=spacing[def.b]*.82;
   const visited=new Set();
   for(let focus of direct?[tip,cursor]:[tip]){
    let cx=Math.floor(focus.x/32),cy=Math.floor(focus.y/32);
    for(let dx=-1;dx<=1;dx++)for(let dy=-1;dy<=1;dy++){
     let key=(cx+dx)+','+(cy+dy);if(visited.has(key))continue;visited.add(key);
     const bin=d.bins.get(key);if(!bin)continue;
     for(let target of bin){
      let {b,j,y,pt,r,pitch,depth}=target;
      if(!sameSystem(a,b)||!can(x.t,y.t))continue;
      let gap=Math.hypot(tip.x-pt.x,tip.y-pt.y),pointerGap=Math.hypot(cursor.x-pt.x,cursor.y-pt.y);
      let sticky=d.snap?.a.u===a.u&&d.snap.i===i&&d.snap.b.u===b.u&&d.snap.j===j;
      let reach=r+(sticky?4:0),aim=direct&&pointerGap<reach;
      if(gap>reach&&!aim)continue;
      let axisCost=(1-Math.abs(x.n.dot(y.n)))*1.3;
      let score=Math.min(gap,aim?pointerGap+1.5:Infinity)+axisCost;
      score+=Math.min(3,pointerGap*.045)+Math.min(2,x.p.distanceTo(y.p)/pitch*.16);
      // Prefer visible near-side ends over inserting a pin entirely into another part.
      if(longPin&&b.id===twinHub&&rotorSocket(b,j)){
       // A blind motor socket accepts the end of a long shaft, never its midpoint.
       const end=Math.abs(x.p.clone().sub(center).dot(x.n));
       if(def.ports.some(t=>t.t===x.t&&Math.abs(V(t.p).sub(V(def.lo).lerp(V(def.hi),.5)).dot(V(t.n)))>end+.5))continue
      }
      if(longPin){
       const along=x.p.clone().sub(center).dot(x.n),dot=x.n.dot(y.n);
       const exposed=y.n.dot(camera.position.clone().sub(y.p).normalize())*(dot<0?-1:1)*along;
       if(exposed>0)score+=1.3;
       if(n>1&&Math.abs(along)<pitch*.25)score+=1.8;
      }
      score+=Math.min(2,depth*.0008)+Math.min(2,gap*.012);
      if(sticky)score-=2;
      if(sockets(x.t)&&aim)score+=Math.min(7,gap*.02);
      if(x.t==='Under'&&y.t==='Stud')score-=1.1;
      if(x.t==='Stud'&&y.t==='Under')score+=.6;
      if(score<best){best=score;match={a,i,b,j,pt,type:y.t}}
     }
    }
   }
  }
 }
 return match
}
function cueFor(hit){
 const cue=$('snapCue');cue.hidden=!hit;
 if(!hit)return;
 const cross=/^(Axle|Square)/.test(hit.type);
 cue.classList.toggle('cross',cross);
 cue.style.left=hit.pt.x+'px';cue.style.top=hit.pt.y+'px'
}
function cursorBadge(e,show){
 let badge=$('cursorPart');badge.hidden=!show||!e||!badge.getAttribute('src');if(badge.hidden)return;
 badge.style.transform='translate('+(e.clientX+13)+'px,'+(e.clientY+14)+'px)'
}
function lookAtPointer(e){
 if(!drag||drag.kind!=='new')return;
 drag.mouse=pointerInfo(e);
 const within=inside(e);
 cursorBadge(e,!within);
 if(!within){ghostRoot.visible=false;cueFor(null);schedule();return}
 showDraft()
}
function startDraft(kind,base,grab,mouse,plane){
 const ids=new Set(base.map(a=>a.u));
 const d=drag={kind,base:clone(base),ids,grab,mouse,plane,offset:V(),occupied:occupiedPorts(project,ids),snap:null,ready:false,shown:null,release:null,owner:project};
 d.pivot=bounds(d.base).getCenter(V());d.start=kind==='move'?planeAt(mouse,grab,plane):null;
 if(kind!=='new')for(let a of base){const o=objMap.get(a.u);if(o)o.visible=false}
 effects.visible=false;portsRoot.visible=false;
 surface.domElement.style.cursor=kind==='new'?'crosshair':'grabbing';
 return d
}
function loadDraft(d){
 for(let a of d.base){
  let group=partObject(a,false,false,d.base);
  if(a.belt&&d.kind==='move'&&a.belt.some(u=>d.ids.has(u)))group.visible=false;
  for(let mesh of group.children){
   let mat=mesh.material;
   if(!mat.userData.local){mat=mesh.material=mat.clone();mat.userData.local=true}
   mat.userData.alpha=mat.opacity;mat.transparent=true;mat.depthWrite=true
  }
  ghostRoot.add(group)
 }
 d.ready=true;showDraft()
}
function showDraft(){
 let d=drag;if(!d?.ready||d.owner!==project||mode!=='edit')return;
 const mouse=d.mouse,canvas=surface.domElement,rect=canvas.getBoundingClientRect();
 if(!mouse||!inside(mouse,rect)&&d.kind==='new'){ghostRoot.visible=false;cueFor(null);schedule();return}
 if(d.release&&Math.hypot(d.release.x-mouse.clientX,d.release.y-mouse.clientY)>5)d.release=null;
 let items,hit;
 if(d.kind==='pivot'){({items,hit}=ballMove(d,rect,mouse))}else{
 let delta;
 if(d.kind==='new'){
  let box=bounds(d.base),anchor=d.pivot.clone();
  if(d.plane==='XZ')anchor.y=(project.items.length?gridY+.3:0)+d.pivot.y-box.min.y;
  else if(d.plane==='XY')anchor.z=controls.target.z;else anchor.x=controls.target.x;
  let dest=planeAt(mouse,anchor,d.plane);
  if(!dest){ghostRoot.visible=false;cueFor(null);schedule();return}
  delta=dest.sub(d.pivot)
 }else{
  let cur=planeAt(mouse,d.grab,d.plane);if(!cur||!d.start)return;delta=cur.sub(d.start)
 }
 const inc=mouse.shiftKey?.1:prefs.increment;
 delta.fromArray(delta.toArray().map((n,i)=>d.kind==='new'&&d.plane==='XZ'&&i===1?n:Math.round(n/inc)*inc)).add(d.offset);
 d.grabAt=(d.kind==='new'?d.pivot:d.grab).clone().add(delta);
 items=d.base.map(a=>({...a,p:pretty(V(a.p).add(delta)),q:a.q.slice()}));
 hit=nearestSnap(d,items,rect,mouse);
 if(hit){let op=pairAlignment(project,hit.a,hit.i,hit.b,hit.j,new Set(items.map(n=>n.u)));rigid(items,op.pivot,op.rotation,op.shift)}
 }
 d.shown=items;d.snap=hit;ghostRoot.visible=true;cueFor(hit);
 items.forEach((a,i)=>{
  let group=ghostRoot.children[i];group.position.copy(V(a.p));group.quaternion.copy(Q(a.q));
  for(let mesh of group.children){
   const mat=mesh.material;mat.opacity=mat.userData.alpha*(hit?.94:.72);
   mat.emissive.setHex(hit?0x2a9426:0x5395c4);mat.emissiveIntensity=hit?.35:.13
  }
 });
 const cells=[...project.items.filter(x=>!d.ids.has(x.u)),...items];
 followBelts(cells,d.ids);
 if(project.wires?.length)drawLeads(cells.filter(a=>!a.hide&&inWorkspace(a)));
 if(items.some(x=>['95656','95646','VX-228-2540','VX-228-2604','VX-228-2621','VX-228-3530','VX-228-7045'].includes(x.id))){
  for(let block of cells)if(block.id==='95646'||block.id==='VX-228-2540'){
   const obj=d.ids.has(block.u)?ghostRoot.children[items.indexOf(block)]:objMap.get(block.u);
   replaceModules(obj,block,cells)
  }
 }
 schedule()
}
function clearDraft(){
 if(held?.marquee)hideMarquee();
 let d=drag;drag=null;held=null;cueFor(null);cursorBadge(null,false);
 $('shelf').querySelectorAll('.carrying').forEach(t=>t.classList.remove('carrying'));
 if(!d)return;
 if(d.kind!=='new')for(let id of d.ids){let o=objMap.get(id);if(o)o.visible=true}
 freeParts(beltRoot);freeParts(ghostRoot);ghostRoot.visible=false;effects.visible=portsRoot.visible=true;
 if(surface)surface.domElement.style.cursor=tool==='link'?'crosshair':tool==='move'?'move':'default';
 schedule()
}
function cancelMove(){
 if(beltDraft){endBelt();inspector()}
 pickupSerial++;
 let pointer=held?.key,wasNew=drag?.kind==='new';clearDraft();
 if(wasNew)chromeUI();
 if(typeof sceneParts==='function'&&surface&&mode==='edit'&&project.items.every(a=>assets.has(a.id)))sceneParts();
 if(pointer!=null&&surface?.domElement.hasPointerCapture?.(pointer))surface.domElement.releasePointerCapture(pointer);
}
function placeDraft(){
 const d=drag;
 if(!d||d.owner!==project)return;
 if(!d.ready){d.placeWhenReady=true;return}
 if(!d.shown||!ghostRoot.visible)return;
 const shown=d.shown,adding=d.kind==='new';
 clearDraft();
 change(()=>{
  if(adding){
   if(d.copy)stepIdx=nodePlan(project).nodes.get(editNode)?.last??(project.steps.length-1);
   if(!editNode)stepIdx=nodePlan(project).at[stepIdx]?.mount??stepIdx;
   for(let a of shown){a.s=stepIdx;project.items.push(a);if(ctrlById[a.id])project.robot.controller=ctrlById[a.id]}
   if(d.nodeCopy&&!editNode){
    const partById=new Map(shown.map(a=>[a.u,a])),dest=project.steps[stepIdx];
    for(const spec of d.nodeCopy){
     const n={id:uid(),name:spec.name},steps=spec.steps.map(st=>({...st,nodeId:n.id,nodeName:n.name}));
     const assigned=new Map(spec.items.map(([u,j])=>[partById.get(u),steps[j]]));
     const next=project.steps.slice();next.splice(next.indexOf(dest),0,...steps);
     mapSteps(project,next,assigned,new Map([[dest,steps[0]]]))
    }
    stepIdx=project.steps.indexOf(dest)
   }
   if(d.leads)for(const w of d.leads)project.wires.push({...w,s:stepIdx});
   allowedStock(project);selection=new Set(shown.map(a=>a.u));folded.delete(stepIdx);pendingPort=null;tool='select'
  }else{
   for(let a of shown){let b=byUid(a.u);if(b){b.p=a.p;b.q=a.q}}
  }
  rebuildLinks(project,d.ids)
 });
 if(adding)$('tree')?.querySelector('.leaf.active')?.scrollIntoView?.({block:'nearest'})
}
async function addPiece(id,c,mouse=null,tile=null,drop=false,manual=false){
 let d=meta(id),p0=project;if(!d||isCable(id)||mode!=='edit')return;
 if(cableTool())setTool('select');
 cancelMove();let serial=pickupSerial;
 if(replaceMode&&selection.size===1){
  const a=primary(),old=a.id,mid=bound(a).getCenter(V());
  await modelData(id);if(serial!==pickupSerial||p0!==project||mode!=='edit'||primary()!==a)return;
  change(()=>{a.id=id;a.c=c;const next=bound(a).getCenter(V());a.p=pretty(V(a.p).add(mid).sub(next));
   if(old!==id){project.wires=project.wires.filter(w=>w.from.u!==a.u&&w.to.u!==a.u);a.role=guess(id);a.port='';a.rev=false;a.aim='auto'}
   if(ctrlById[id])project.robot.controller=ctrlById[id];allowedStock(project);replaceMode=false
  },true);return
 }
 const a=instance(id,c,undefined,undefined,stepIdx);
 allowedStock({...project,items:[...project.items,a]});
 if(elasticTypes.has(id)&&!manual){
  await modelData(id);if(serial!==pickupSerial||p0!==project||mode!=='edit')return;
  return beginBelt(a,false,drop?mouse:null)
 }
 pendingPort=null;tool='select';selection.clear();sceneParts();inspector();
 $('shelf').querySelectorAll('.tile.picked').forEach(t=>t.classList.remove('picked'));
 const badge=$('cursorPart');badge.removeAttribute('src');
 if(tile){tile.classList.add('carrying');let src=tile.querySelector('img')?.src;if(src)badge.src=src}
 let draft=startDraft('new',[a],V(),mouse&&inside(mouse)?pointerInfo(mouse):null,prefs.plane);
 draft.placeWhenReady=drop;chromeUI();
 if(mouse)cursorBadge(mouse,!inside(mouse));
 try{
  await modelData(id);
  if(serial!==pickupSerial||draft!==drag||p0!==project||mode!=='edit')return;
  loadDraft(draft);
  if(draft.placeWhenReady)placeDraft()
 }catch(err){if(draft===drag)cancelMove();throw err}
}
function keyDraft(code,fine){
 const d=drag;if(!d)return;
 if(d.kind==='pivot'){
  if(code==='Tab'){d.branch*=-1;d.manual=null;return showDraft()}
  if(rotationKeys[code]&&d.shown){
   const a=clone(d.shown[0]);if(rotateRodKey(a,{...d.joint,both:false},code,fine?1:5)){
    d.manual={a,x:d.mouse.clientX,y:d.mouse.clientY};showDraft()
   }
  }
  return
 }
 if(rotationKeys[code]||code==='KeyR'){
  const [axis,k]=rotationKeys[code]||[prefs.axis,fine?-1:1],v=V().setComponent('XYZ'.indexOf(axis),1);
  const a=new T.Quaternion().setFromAxisAngle(v,(code==='KeyR'?prefs.angle:90)*k*RAD);
  rigid(d.base,d.pivot,a)
 }else{
  // Keyboard nudges remain exact until the mouse moves again.
  if(d.snap&&d.shown){
   d.base=clone(d.shown);d.pivot=bounds(d.base).getCenter(V());
   if(d.kind==='new'){
    let anchor=d.pivot.clone(),box=bounds(d.base);
    if(d.plane==='XZ')anchor.y=(project.items.length?gridY+.3:0)+anchor.y-box.min.y;
    else if(d.plane==='XY')anchor.z=controls.target.z;else anchor.x=controls.target.x;
    let cur=planeAt(d.mouse,anchor,d.plane);
    if(cur){
     let raw=cur.sub(d.pivot),g=fine?.1:prefs.increment;
     d.offset=V(raw.toArray().map((n,i)=>-(d.plane==='XZ'&&i===1?n:Math.round(n/g)*g)))
    }
   }else{d.start=planeAt(d.mouse,d.grab,d.plane);d.offset=V()}
  }
  d.offset.add(keyboardOffset(code,fine));
  if(d.mouse)d.release={x:d.mouse.clientX,y:d.mouse.clientY}
 }
 showDraft()
}
// Directional area selection. The rectangle stays in CSS pixels. Transform
// the six clipping planes into the local space of each mesh, including depth.
function marqueeBounds(h,e){
 const r=surface.domElement.getBoundingClientRect();
 const x0=clamp(h.start.clientX-r.left,0,r.width),y0=clamp(h.start.clientY-r.top,0,r.height);
 const x=clamp(e.clientX-r.left,0,r.width),y=clamp(e.clientY-r.top,0,r.height);
 const left=Math.min(x0,x),right=Math.max(x0,x),top=Math.min(y0,y),bottom=Math.max(y0,y);
 return {left,top,right,bottom,w:r.width,h:r.height,crossing:x<x0}
}
function showMarquee(h,e){
 const box=$('selectionFrame'),r=marqueeBounds(h,e);
 h.marquee=true;
 box.dataset.crossing=String(r.crossing);
 Object.assign(box.style,{left:r.left+'px',top:r.top+'px',width:Math.max(1,r.right-r.left)+'px',height:Math.max(1,r.bottom-r.top)+'px'});
 box.hidden=false;
 surface.domElement.style.cursor='crosshair'
}
function hideMarquee(){
 $('selectionFrame').hidden=true;
 if(surface)surface.domElement.style.cursor=tool==='move'?'move':tool==='link'?'crosshair':'default'
}
function selectionPlanes(matrix,r){
 const m=matrix.elements;
 // A plane is one row of the transform minus the NDC limit times its W row.
 const side=(axis,limit,sign)=>new T.Plane().setComponents(
  sign*(m[axis]-limit*m[3]),sign*(m[4+axis]-limit*m[7]),
  sign*(m[8+axis]-limit*m[11]),sign*(m[12+axis]-limit*m[15])
 ).normalize();
 return [side(0,2*r.left/r.w-1,1),side(0,2*r.right/r.w-1,-1),
  side(1,1-2*r.bottom/r.h,1),side(1,1-2*r.top/r.h,-1),side(2,-1,1),side(2,1,-1)]
}
const areaTolerance=1e-7;
function triangleInMarquee(a,b,c,planes,mask){
 // An edge may cross the rectangle without any triangle vertex inside it.
 // Clipping also covers a rectangle entirely inside a large triangle.
 let polygon=[a,b,c];
 for(let i=0;i<planes.length;i++){
  if(!(mask&(1<<i)))continue;
  const plane=planes[i],clipped=[];
  let prev=polygon[polygon.length-1],prevD=plane.distanceToPoint(prev)+areaTolerance;
  for(const p of polygon){
   const d=plane.distanceToPoint(p)+areaTolerance;
   if((d<0)!==(prevD<0))clipped.push(prev.clone().lerp(p,prevD/(prevD-d)));
   if(d>=0)clipped.push(p);
   prev=p;prevD=d
  }
  if(!clipped.length)return false;
  polygon=clipped
 }
 return true
}
function meshInMarquee(geometry,planes,crossing){
 const position=geometry.attributes.position,index=geometry.index;
 if(!position)return false;
 const start=geometry.drawRange.start,end=Math.min(index?index.count:position.count,start+geometry.drawRange.count);
 if(end-start<3)return false;
 if(!geometry.boundingBox)geometry.computeBoundingBox();
 const {min,max}=geometry.boundingBox,lo=V(),hi=V(),edges=[];
 for(const p of planes){
  const n=p.normal;
  hi.set(n.x>=0?max.x:min.x,n.y>=0?max.y:min.y,n.z>=0?max.z:min.z);
  if(p.distanceToPoint(hi)<-areaTolerance)return false;
  lo.set(n.x>=0?min.x:max.x,n.y>=0?min.y:max.y,n.z>=0?min.z:max.z);
  if(p.distanceToPoint(lo)<-areaTolerance)edges.push(p)
 }
 if(!edges.length)return true;
 // Only ambiguous boxes need geometry tests. Honour indices: the EV3
 // body and its detachable cover share a vertex buffer.
 function sample(i,pt){
  pt.fromBufferAttribute(position,index?index.getX(i):i);
  let flags=0;
  for(let k=0;k<edges.length;k++)if(edges[k].distanceToPoint(pt)<-areaTolerance)flags|=1<<k;
  return flags
 }
 if(!crossing){
  for(let i=start;i<end;i++)if(sample(i,lo))return false;
  return true
 }
 const a=lo,b=hi,c=V();
 for(let i=start;i+2<end;i+=3){
  const x=sample(i,a);if(!x)return true;
  const y=sample(i+1,b);if(!y)return true;
  const z=sample(i+2,c);if(!z)return true;
  if((x&y&z)===0&&triangleInMarquee(a,b,c,edges,x|y|z))return true
 }
 return false
}
function marqueeHits(rect){
 const result=[];
 if(rect.w<=0||rect.h<=0)return result;
 camera.updateMatrixWorld(true);root.updateMatrixWorld(true);
 const vp=new T.Matrix4().multiplyMatrices(camera.projectionMatrix,camera.matrixWorldInverse),m=new T.Matrix4();
 for(const [u,object] of objMap){
  let hasMesh=false,match=!rect.crossing;
  object.traverseVisible(mesh=>{
   if(match===rect.crossing||!mesh.isMesh||mesh.material?.visible===false)return;
   const g=mesh.geometry;
   if(!g?.attributes.position||!(g.index?g.index.count:g.attributes.position.count))return;
   hasMesh=true;
   const planes=selectionPlanes(m.multiplyMatrices(vp,mesh.matrixWorld),rect);
   match=meshInMarquee(g,planes,rect.crossing)
  });
  if(hasMesh&&match)result.push(u)
 }
 return result
}
function finishMarquee(h,e){
 hideMarquee();
 const picked=marqueeHits(marqueeBounds(h,e));
 // Select exactly the parts falling under the gesture, not their neighbours.
 const next=h.extra?new Set(selection):new Set();
 for(const u of picked)next.add(u);
 selection=next;pendingPort=null;
 if(selection.size===1&&picked.length)stepIdx=primary().s;
 refresh()
}

function down3D(e){
 rememberPoint(e);
 if(e.button===1||e.button===2){
  // OrbitControls normally swaps rotate and pan when a modifier is down.
  const invert=e.shiftKey||e.ctrlKey||e.metaKey;
  controls.mouseButtons.MIDDLE=invert?T.MOUSE.ROTATE:T.MOUSE.PAN;
  controls.mouseButtons.RIGHT=invert?T.MOUSE.PAN:T.MOUSE.ROTATE;
  if(e.button===1)e.preventDefault();
  return
 }
 if(e.button!==0||mode!=='edit'||held&&held.key!==e.pointerId)return;
 e.stopImmediatePropagation();e.preventDefault();
 $('viewport').focus({preventScroll:true});$('menu').hidden=true;
 if(beltDraft)return beltPoint(e,true);
 if(cableTool())return wireDown(e);
 if(drag&&(drag.kind==='new'||drag.latched)){
  drag.mouse=pointerInfo(e);showDraft();placeDraft();return
 }
 if(tool==='link'){
  let h=closestMark(e);if(h)selectPort(h);else cancelLink();return
 }
 const handle=tool==='select'?rodHandleAt(e):null;
 if(handle){
  held={start:pointerInfo(e),key:e.pointerId,u:handle.a.u,point:port(handle.a,handle.i).p,handle:handle.i};
  surface.domElement.setPointerCapture?.(e.pointerId);return
 }
 let hit=rayAt(e).intersectObjects(root.children,true)[0],node=hit?.object;
 if(tool==='select'&&wireRoot.children.length&&!e.shiftKey&&!e.ctrlKey&&!e.metaKey){
  const wire=pickWire(e,hit);
  if(wire)return wireAction('edit/'+wire)
 }
 while(node&&!node.userData.uid)node=node.parent;
 let a=node&&byUid(node.userData.uid);
 held={start:pointerInfo(e),key:e.pointerId,u:a?.u,point:hit?.point.clone(),extra:e.shiftKey||e.ctrlKey||e.metaKey};
 surface.domElement.setPointerCapture?.(e.pointerId)
}
function motion3D(e){
 rememberPoint(e);
 if(beltDraft)return beltPoint(e);
 if(cableTool())return wireMotion(e);
 if(drag?.latched){drag.mouse=pointerInfo(e);showDraft();return}
 if(mode!=='edit')return;
 if(drag?.kind==='new'){
  if(!drag.placeWhenReady)lookAtPointer(e);
  return
 }
 if(held&&held.key===e.pointerId){
  if(!drag&&!held.u){
   if(held.marquee||Math.hypot(e.clientX-held.start.clientX,e.clientY-held.start.clientY)>=4)showMarquee(held,e);
   return
  }
  if(!drag&&held.u&&Math.hypot(e.clientX-held.start.clientX,e.clientY-held.start.clientY)>=4){
   let a=byUid(held.u);if(!a)return;
   if(!selection.has(a.u))selectItem(a.u,held.extra);
   if(a.belt&&selection.size===1){held=null;return notify(beltText('move'))}
   const g=ballInfo(a,held.handle);
   if(g&&!held.start.altKey&&(held.handle!=null||!g.both&&held.point.distanceTo(g.fixed.pivot)>.46*g.length)){
    beginPivot(a,g,held.start)
   }else{
   const d=startDraft('move',allSelected(),held.point,held.start,held.start.altKey?'XY':prefs.plane);
   loadDraft(d)
   }
  }
  if(drag){drag.mouse=pointerInfo(e);showDraft()}
  return
 }
 if(tool==='link'||prefs.holes){
  const pt=closestMark(e);
  surface.domElement.title=pt?pt.a.id+' · '+pt.variants.map(i=>pointName(meta(pt.a.id).ports[i].t)+' №'+(i+1)).join(' / '):''
 }
}
function up3D(e){
 if(cableTool()&&e.button===0)return wireUp(e);
 if(e.button!==0||!held||e.pointerId!==held.key)return;
 e.stopImmediatePropagation();
 let h=held;held=null;
 if(!drag&&!h.u&&(h.marquee||Math.hypot(e.clientX-h.start.clientX,e.clientY-h.start.clientY)>=4)){
  return finishMarquee(h,e)
 }
 if(drag&&drag.kind!=='new'){
  if(inside(e)){drag.mouse=pointerInfo(e);drag.latched=true;showDraft()}else cancelMove()
 }else if(!drag)selectItem(h.u,h.extra)
}
function wirePointers(canvas){
 document.addEventListener('keydown',updateWireModifiers);
 document.addEventListener('keyup',updateWireModifiers);
 navigationDepth(canvas);
 // A short RMB click is distinct from an OrbitControls drag, including drag back to origin.
 let context=null;
 canvas.addEventListener('pointerdown',e=>{
  context=e.button===2&&mode==='edit'&&!cableTool()&&!drag&&!held?{id:e.pointerId,x:e.clientX,y:e.clientY,item:hitObject(e)}:null
 },true);
 canvas.addEventListener('pointermove',e=>{
  if(context&&context.id===e.pointerId&&Math.hypot(context.x-e.clientX,context.y-e.clientY)>4)context=null
 },true);
 canvas.addEventListener('pointercancel',()=>context=null,true);
 canvas.addEventListener('pointerup',e=>{
  if(e.button!==2||!context||context.id!==e.pointerId)return;
  const c=context;context=null;
  if(!beltDraft&&mode==='edit'&&!held&&!drag&&c.item&&Math.hypot(c.x-e.clientX,c.y-e.clientY)<=4)safe(()=>partMenu(c.item,e,canvas))
 },true);
 canvas.addEventListener('pointerdown',e=>safe(()=>down3D(e)),true);
 canvas.addEventListener('pointermove',e=>safe(()=>motion3D(e)),true);
 canvas.addEventListener('pointerup',e=>safe(()=>up3D(e)),true);
 canvas.addEventListener('pointercancel',e=>{if(wireDrag)wireUp(e,true);if(!held||held.key===e.pointerId)cancelMove()},true);
 canvas.addEventListener('lostpointercapture',e=>{if(wireDrag?.id===e.pointerId)wireUp(e,true);if(held?.key===e.pointerId)cancelMove()});
 canvas.addEventListener('mousedown',e=>{if(e.button===1)e.preventDefault()});
 canvas.addEventListener('contextmenu',e=>e.preventDefault());
 canvas.addEventListener('auxclick',e=>{if(e.button===1)e.preventDefault()});
 canvas.addEventListener('dragover',e=>{e.preventDefault();if(drag?.kind==='new')lookAtPointer(e)});
 canvas.addEventListener('drop',e=>{
  e.preventDefault();
  if(e.dataTransfer.files.length){cancelMove();const file=e.dataTransfer.files[0];safe(()=>safeguard(()=>openFile(file)));return}
  let t=e.dataTransfer.getData('text/plain');if(!t.startsWith('rf|')||mode!=='edit')return;
  let [,id,c]=t.split('|');if(!meta(id))return;
  if(drag?.base[0]?.id===id){drag.mouse=pointerInfo(e);showDraft();safe(placeDraft)}
  else safe(()=>addPiece(id,c,e,null,true))
 });
 document.addEventListener('pointermove',e=>{
  if(drag?.kind==='new'&&e.target!==canvas&&!drag.placeWhenReady)lookAtPointer(e)
 });
 window.addEventListener('blur',()=>{if(drag&&drag.kind!=='new'||held)cancelMove()})
}
// A spherical joint is a degree of freedom, not a second camera.
let lastCanvasPoint=null;
function ballInfo(a,movingEnd=null){
 if(!a||tool!=='select'||selection.size!==1)return null;
 const links=findRodJoints(project,a),holes=meta(a.id).ports.map((p,i)=>sockets(p.t)?i:-1).filter(i=>i>=0);
 if(!links.length||!holes.length)return null;
 const fixed=links.find(e=>e.i!==movingEnd)||links[0];
 let free=holes.find(i=>i!==fixed.i);
 if(free==null){
  let max=0;
  meta(a.id).ports.forEach((s,i)=>{let r=port(a,i).p.distanceTo(fixed.pivot);if(r>max){free=i;max=r}})
 }
 if(free==null)return null;
 let arm=port(a,free).p.sub(fixed.pivot);
 return {fixed,free,arm,length:arm.length(),both:links.length>1}
}
function rodHandleAt(e){
 const a=primary(),info=ballInfo(a);if(!info)return null;
 const rect=surface.domElement.getBoundingClientRect();
 const ends=info.both?[info.free,info.fixed.i]:[info.free];
 for(let i of ends){
  const pt=projected(port(a,i).p,rect);
  if(pt&&Math.hypot(pt.x+rect.left-e.clientX,pt.y+rect.top-e.clientY)<17)return {a,i}
 }
 return null
}
function drawBallHandles(){
 const el=$('ballHandles');if(!el)return;
 const d=drag?.kind==='pivot'?drag:null;
 const a=d?.shown?.[0]||primary(),g=d?.joint||ballInfo(a);
 if(!g||mode!=='edit'||drag&&!d||!prefs.snap&&tool!=='select'){el.style.display='none';return}
 const rect=surface.domElement.getBoundingClientRect(),center=projected(g.fixed.pivot,rect),end=projected(port(a,g.free).p,rect);
 if(!center||!end){el.style.display='none';return}
 const line=(x,y,n,c)=>'<circle cx="'+x+'" cy="'+y+'" r="'+n+'" stroke="'+c+'" stroke-width="2.25" fill="#19213077"/>';
 const c=d?.snap?'#c2ff66':'#5ad4ff';
 let s='<line x1="'+center.x+'" y1="'+center.y+'" x2="'+end.x+'" y2="'+end.y+'" stroke="'+c+'" stroke-opacity=".8" stroke-dasharray="4 5"/>'+line(center.x,center.y,g.both&&!d?10:5,'#c2ff66')+line(end.x,end.y,11,c)+line(end.x,end.y,2,c);
 if(d){
  const v=port(a,g.free).p.sub(g.fixed.pivot),angle=Math.round(g.arm.angleTo(v)/RAD*10)/10;
  const tip=d.snap?rfT("ui.008f44953"):angle+'°';
  const w=d.snap?97:67,x=clamp(end.x+14,4,rect.width-w-4),y=clamp(end.y-33,4,rect.height-25);
  s+='<rect x="'+x+'" y="'+y+'" width="'+w+'" height="23" rx="5" fill="#171c24" stroke="'+c+'"/><text x="'+(x+w/2)+'" y="'+(y+16)+'" text-anchor="middle" fill="'+c+'" font-size="13">'+tip+'</text>'
 }
 el.innerHTML=s;el.style.display='block'
}
function beginPivot(a,info,e){
 const d=startDraft('pivot',[a],info.fixed.pivot,e,prefs.plane);
 d.joint=info;
 const ray0=rayAt(e).ray,to=info.fixed.pivot.clone().sub(ray0.origin);
 d.branch=info.arm.dot(to)>0?1:-1;
 d.lastArm=info.arm.clone().normalize();d.manual=null;d.pivot=info.fixed.pivot;
 loadDraft(d);return d
}
function rotateRodKey(a,info,code,step){
 const p=info.fixed.pivot;
 const axis=port(info.fixed.b,info.fixed.j).n,dir=port(a,info.free).p.sub(p).normalize();
 let lateral=axis.clone().cross(dir).normalize();
 const v=code==='KeyQ'||code==='KeyE'?dir:code==='KeyW'||code==='KeyS'?lateral:axis;
 const sign=['KeyD','KeyS','KeyE'].includes(code)?-1:1;
 if(info.both&&v!==dir)return false;
 const q=Q().setFromAxisAngle(v,step*sign*RAD);
 const normal=port(a,info.fixed.i).n.applyQuaternion(q);
 if(Math.abs(normal.dot(axis))<Math.cos(38*RAD))return false;
 if(info.both&&findRodJoints(project,a).some(x=>Math.abs(normal.dot(port(x.b,x.j).n))<Math.cos(38*RAD)))return false;
 rigid([a],p,q);return true
}
function pivotShortcut(code,fine){
 const a=primary(),info=ballInfo(a);if(!info)return false;
 let next=clone(a);
 if(!rotateRodKey(next,info,code,fine?1:5)){
  notify(info.both?rfT("interaction.6f3d68f08"):rfT("interaction.42e2388a9"),1800)
 }else change(()=>{a.p=next.p;a.q=next.q},true);
 return true
}
function ballMove(d,rect,mouse){
 const {fixed,free,arm,length}=d.joint;
 let a=clone(d.base[0]),hit=null,best=Infinity,q=null;
 if(d.manual&&Math.hypot(d.manual.x-mouse.clientX,d.manual.y-mouse.clientY)<2){
  a=clone(d.manual.a)
 }else{
  d.manual=null;
  const tip=port(a,free);
  // Try the exact second centre before projecting the mouse onto the sphere.
  if(prefs.snap&&!mouse.shiftKey)for(let b of project.items){
   if(b.hide||b.u===fixed.b.u&&meta(b.id).ports.length===1||!sameSystem(a,b))continue;
   for(let j=0;j<meta(b.id).ports.length;j++){
    if(!inWorkspace(b)||b.u===fixed.b.u&&j===fixed.j||d.occupied.has(slotKey(b,j))||!can(tip.t,meta(b.id).ports[j].t))continue;
    let y=port(b,j),pt=projected(y.p,rect);if(!pt)continue;
    const dist=Math.hypot(pt.x+rect.left-mouse.clientX,pt.y+rect.top-mouse.clientY);
    if(dist>18||dist>=best)continue;
    const rotation=solveRod(a,fixed,free,{b,j});if(!rotation)continue;
    if(!isBallJoint(tip.t)&&Math.abs(tip.n.clone().applyQuaternion(rotation).dot(y.n))<.998)continue;
    hit={a,b,i:free,j,pt,type:y.t};best=dist;q=rotation
   }
  }
  if(!q){
   const line=rayAt(mouse).ray,oc=fixed.pivot.clone().sub(line.origin),r=line.direction;
   const near=line.at(Math.max(0,oc.dot(r)),V()).sub(fixed.pivot);
   const z=Math.sqrt(Math.max(0,length*length-near.lengthSq()));
   let dir=near.addScaledVector(r,z*d.branch).normalize();
   if(!dir.lengthSq())dir=d.lastArm.clone();
   // Constrain the rod's pitch by the ball stem. Preserve its roll where possible.
   const stem=port(fixed.b,fixed.j).n,dy=dir.dot(stem),limit=Math.sin(38*RAD);
   if(Math.abs(dy)>limit){
    let h=dir.addScaledVector(stem,-dy);
    if(h.lengthSq()<1e-8)h.copy(arm).addScaledVector(stem,-arm.dot(stem));
    dir=h.normalize().multiplyScalar(Math.cos(38*RAD)).addScaledVector(stem,Math.sign(dy)*limit)
   }
   const turn=Q().setFromUnitVectors(arm.clone().normalize(),dir);
   q=twistToFit(a,fixed,null,dir,turn);
   if(!q){
    const norm=port(a,fixed.i).n.applyQuaternion(turn);
    const target=stem.clone().addScaledVector(dir,-stem.dot(dir)).normalize();if(target.dot(norm)<0)target.negate();
    q=Q().setFromUnitVectors(norm,target).multiply(turn)
   }
  }
  rigid([a],fixed.pivot,q);
 }
 d.lastArm=port(a,free).p.sub(fixed.pivot).normalize();
 return {items:[a],hit}
}
function rememberPoint(e){if(inside(e))lastCanvasPoint=pointerInfo(e)}

let route=null,bendIndex=-1,wireDrag=null,wireCursor=null,wholeWire=false;
const wireRoot=new T.Group();scene.add(wireRoot);
const wireBack=[],wireForward=[];
function wireSelect(index=-1,whole=false){
 bendIndex=index;wholeWire=whole&&index<0&&!!route
}
function resetWire(w=null){
 route=w?clone(w):null;wireSelect(-1,!!w);wireDrag=wireCursor=null;
 wireBack.length=wireForward.length=0
}
function pickWire(e,partHit){
 const r=rayAt(e),hit=r.intersectObjects(wireRoot.children,true)[0];
 if(!hit)return;
 const part=arguments.length>1?partHit:r.intersectObjects(root.children,true)[0];
 if(!part||hit.distance<=part.distance)return hit.object.parent?.userData.wire
}
// Draft edits are saved together by «Готово». Keep their undo history separate.
function wireSnapshot(){return {w:clone(route),index:bendIndex,whole:wholeWire}}
function rememberWire(state=wireSnapshot()){
 if(wireBack.length>=60)wireBack.shift();
 wireBack.push(state);wireForward.length=0
}
function wireUndo(redo){
 if(wireDrag)return;
 const src=redo?wireForward:wireBack,dest=redo?wireBack:wireForward;
 if(!src.length)return;
 dest.push(wireSnapshot());
 const s=src.pop();route=s.w;wireSelect(s.index,s.whole);wireCursor=null;wireRender()
}
function cableTool(){return mode==='edit'&&(tool==='wire'||tool==='air')}
function airTool(){return tool==='air'}
function acceptsSocket(p){return !!p&&(wireFamily(byUid(p.u))==='air')===airTool()&&(!airTool()||!!p.slot)}
function toolForRoute(w){if(!w)return null;return wireFamily(byUid(w.from.u))==='air'?'air':'wire'}
function routeText(cable,air){return rfT(airTool()?'rm2.'+air:cable)}
function drawLeads(rows=visible()){
 freeParts(wireRoot);
 const map=wireMap(rows);
 for(const w of visibleWires(project,rows,mode==='guide'?stepIdx:-1)){
  if(cableTool()&&route?.u===w.u)continue;
  wireRoot.add(wireBody(w,map,mode==='guide'&&prefs.highlight&&w.s===stepIdx))
 }
 if(cableTool()&&route?.from&&map.has(route.from.u))wireRoot.add(wireBody(route,map,wholeWire||!route.to,wireCursor));
 wireRoot.updateMatrixWorld(true)
}
function routeBounds(rows,i=-1){
 const box=bounds(rows),map=wireMap(rows);
 for(const w of visibleWires(project,rows,i))for(const p of leadShape(w,map).line)box.expandByPoint(p);
 return box
}
function wireList(i){
 const map=wireMap(project.items);
 return (project.wires||[]).filter(w=>w.s===i&&(!cableTool()||tool===toolForRoute(w))).map(w=>btn('wire:edit/'+w.u,ic(toolForRoute(w))+'<span>'+esc(leadTitle(w,map,project))+'</span>','wireRow'+(route?.u===w.u&&wholeWire?' active':''),rfT("interaction.35086486a"))).join('')
}
function socketTaken(p){
 return (project.wires||[]).some(w=>w.u!==route?.u&&(sameSocket(p,w.from)||sameSocket(p,w.to)))
}
function wireMarks(){
 if(!cableTool())return [];
 const rect=surface.domElement.getBoundingClientRect(),rows=visible(),map=wireMap(rows),all=[];
 camera.updateMatrixWorld(true);
 function mark(p,type,label,idx=-1){
  if(!p||p.u&&!map.has(p.u))return;
  const xy=projected(wirePoint(p,map),rect);if(!xy)return;
  const {x,y,z}=xy;
  const fitX=t=>clamp(t,12,rect.width-12),fitY=t=>clamp(t,12,rect.height-12);
  let px=fitX(x),py=fitY(y);
  for(let n=0;n<90&&all.some(m=>Math.hypot(m.x-px,m.y-py)<23);n++){
   px=fitX(x+Math.sin(n*2.4)*Math.sqrt(n+1)*15);py=fitY(y+Math.cos(n*2.4)*Math.sqrt(n+1)*15)
  }
  all.push({x:px,y:py,tx:x,ty:y,z,p,type,label,idx})
 }
 if(route?.from)mark(route.from,'from',route.from.slot||'1');
 if(route?.to)mark(route.to,'to',route.to.slot||'2');
 route?.via.forEach((v,j)=>mark(v,'bend',String(j+1),j));
 if(!route?.to)for(const a of rows)for(const p of wireSockets(a)){
  if(acceptsSocket(p)&&!socketTaken(p)&&!wirePair(route?.from,p,map))mark(p,'socket',p.slot)
 }
 return all
}
function drawWireHandles(){
 const svg=$('wireHandles');svg.style.display=cableTool()?'block':'none';
 if(!cableTool())return;
 svg.innerHTML=wireMarks().map(m=>{
  const c=m.type==='socket'?'#075c81':m.type==='bend'&&m.idx===bendIndex?'#bc4a0b':'#17653a';
  return '<g transform="translate('+m.x+' '+m.y+')"><line x2="'+(m.tx-m.x)+'" y2="'+(m.ty-m.y)+'" stroke="#88deff" stroke-width="1.5"/><circle r="10" fill="'+c+'" stroke="white" stroke-width="1.5"/><text y=".35em" text-anchor="middle" fill="white" font-size="'+(m.label.length>1?10:11)+'" font-weight="bold">'+m.label+'</text></g>'
 }).join('')
}
function wireHit(e){
 const r=surface.domElement.getBoundingClientRect();
 return wireMarks().find(m=>Math.hypot(e.clientX-r.left-m.x,e.clientY-r.top-m.y)<=12)
}
function wireSurface(e){
 const h=rayAt(e).intersectObjects(root.children,true)[0];if(!h?.face)return;
 let obj=h.object;while(obj&&!obj.userData.uid)obj=obj.parent;
 const a=byUid(obj?.userData.uid);if(!a)return;
 const n=h.face.normal.clone().transformDirection(h.object.matrixWorld);
 if(n.dot(ray.ray.direction)>0)n.negate();
 return {p:h.point,a,n}
}
function freeWirePoint(e,p){
 const normal=camera.getWorldDirection(V());
 return rayAt(e).ray.intersectPlane(new T.Plane().setFromNormalAndCoplanarPoint(normal,p),V())||p.clone()
}
// The preview and the click must evaluate the very same world point.
function placeBend(e){
 const map=wireMap(project.items),o=wirePoint(route.via.at(-1)||route.from,map);
 const h=!e.altKey&&wireSurface(e),lift=h&&h.p.clone().addScaledVector(h.n,3.8);
 if(!e.ctrlKey)return lift?localBend(lift,h.a):localBend(freeWirePoint(e,o));
 // Only accept a nearby surface if it is on the locked plane.
 if(lift&&Math.abs(lift.z-o.z)<1.5){lift.z=o.z;return localBend(lift,h.a)}
 const r=rayAt(e).ray,t=(o.z-r.origin.z)/r.direction.z;
 let p;
 if(Math.abs(r.direction.z)>.14&&t>0&&t<o.distanceTo(camera.position)*3)p=r.at(t,V());
 else{
  // End-on XY has no unique ray intersection. Use a screen-scaled offset.
  const transform=Q(camera.quaternion.toArray()).invert();
  const offset=freeWirePoint(e,o).sub(o).applyQuaternion(transform);
  p=o.clone().add(V([offset.x,offset.y,0]))
 }
 p.z=o.z;return localBend(p)
}
function updateWireModifiers(e){
 if(!cableTool()||!route?.from||route.to||wireDrag||!lastCanvasPoint||!inside(lastCanvasPoint)||e.repeat)return;
 if(!['Control','Alt'].includes(e.key))return;
 e.preventDefault();
 wireMotion({...lastCanvasPoint,ctrlKey:e.ctrlKey,altKey:e.altKey,buttons:0})
}
// The handle can be offset from the projected point to keep labels apart.
// Compute the delta between two pointer rays so grabbing it never snaps the bend.
function dragWireBend(d,e){
 const last={clientX:d.x,clientY:d.y};
 const delta=d.current.clone(),dy=d.y-e.clientY,dx=e.clientX-d.x;
 const mm=2*d.current.distanceTo(camera.position)*Math.tan(camera.fov*RAD/2)/Math.max(1,surface.domElement.getBoundingClientRect().height);
 if(e.shiftKey)delta.y+=dy*mm;
 else if(e.ctrlKey){
  const z=d.current.z;
  const onXY=mouse=>{
   const r=rayAt(mouse).ray;
   if(Math.abs(r.direction.z)<.16)return null;
   const t=(z-r.origin.z)/r.direction.z;
   return t>0&&t<d.current.distanceTo(camera.position)*3?r.at(t,V()):null
  };
  const a=onXY(last),b=onXY(e);
  // Edge-on views cannot be unprojected onto XY. Use the screen scale there.
  if(a&&b&&b.distanceTo(a)<=7*mm*Math.hypot(dx,dy))delta.add(b.sub(a));
  else {delta.x+=dx*mm;delta.y+=dy*mm}
  delta.z=z
 }else delta.add(freeWirePoint(e,d.current).sub(freeWirePoint(last,d.current)));
 if(!v3(delta.toArray()))return d.current;
 d.x=e.clientX;d.y=e.clientY;d.current=delta;return delta
}
function wireDown(e){
 if(wireDrag)return;
 const map=wireMap(project.items),m=wireHit(e);
 if(m?.type==='bend'){
  wireSelect(m.idx);
  wireDrag={id:e.pointerId,current:wirePoint(m.p,map),anchor:m.p.u,x:e.clientX,y:e.clientY,before:wireSnapshot()};
  surface.domElement.setPointerCapture?.(e.pointerId);wireRender();return
 }
 if(!airTool()&&e.shiftKey){
  const h=wireSurface(e);if(!h)return notify(rfT("interaction.e101965ab"));
  return chooseEnd({...localBend(h.p,h.a),slot:'',n:pretty(h.n.applyQuaternion(Q(h.a.q).invert()).toArray())})
 }
 if(m?.type==='socket')return chooseEnd(m.p);
 if(m?.type==='from'||m?.type==='to'){wireSelect();wireRender();return}
 // An unfinished lead ends exactly under the pointer. It cannot pick itself.
 const wire=(!route||route.to)&&!e.altKey&&pickWire(e);
 if(wire&&(!route||route.u===wire)&&toolForRoute(project.wires.find(x=>x.u===wire)||route)===tool)return wireAction('edit/'+wire);
 if(!route)return notify(rfT("interaction.a80602aeb"));
 appendBend(placeBend(e))
}
function wireMotion(e){
 if(e.buttons&6)return;
 const d=wireDrag;
 if(d){
  if(d.id!==e.pointerId)return;
  if(e.clientX===d.x&&e.clientY===d.y)return;
  const p=dragWireBend(d,e);
  route.via[bendIndex]=localBend(p,e.altKey?null:byUid(d.anchor));wireCursor=null;
  wireRender(false);wireReadout();return
 }
 if(!route?.from||route.to)return;
 const map=wireMap(project.items),m=wireHit(e);
 wireCursor=wirePoint(m?.type==='socket'?m.p:placeBend(e),map);
 drawLeads();schedule()
}
function wireUp(e,cancel=false){
 if(!wireDrag||e.pointerId!==wireDrag.id)return;
 const prev=wireDrag.before;
 if(cancel)route=prev.w;
 else if(JSON.stringify(route.via[bendIndex])!==JSON.stringify(prev.w.via[bendIndex]))rememberWire(prev);
 wireDrag=null;
 const c=surface.domElement;if(c.hasPointerCapture?.(e.pointerId))c.releasePointerCapture(e.pointerId);
 wireRender()
}
function wireRender(panel=true){
 drawLeads();schedule();
 if(panel)wireInspector()
}
function appendBend(v,at=route.via.length){
 if(route.via.length>=64)return notify(rfT("interaction.d1772c9e9"));
 rememberWire();route.via.splice(at,0,v);wireSelect(at);wireCursor=null;wireRender()
}
function chooseEnd(p){
 if(!acceptsSocket(p))return;
 if(socketTaken(p))return notify(rfT("interaction.dababf16a"));
 if(!route)route={u:uid(),from:clone(p),to:null,via:[],s:stepIdx,color:wireColor(byUid(p.u)),length:0};
 else{
  const msg=wirePair(route.from,p,wireMap(project.items));if(msg)return notify(msg);
  if(route.to)return notify(rfT("interaction.1a2b0f48c"));
  rememberWire();wireSelect();route.to=clone(p);initialBow(route,wireMap(project.items))
 }
 wireCursor=null;
 if(route.s!==project.steps.length)route.s=availableStep(project,route);
 wireRender()
}
function wireKey(e){
 const k=e.code;
 if(k==='Escape'){if(route){resetWire();wireRender()}else setTool('select')}
 else if(k==='Enter')wireAction('save');
 else if(k==='Delete'){
  if(!e.repeat&&route){
   if(wireDrag)wireUp({pointerId:wireDrag.id},true);
   if(route.via[bendIndex])wireAction('drop');
   else if(wholeWire)wireAction('remove')
  }
 }
 else if(k==='Backspace'&&!wireDrag)wireAction('back');
 else if((e.ctrlKey||e.metaKey)&&route&&(k==='KeyZ'||k==='KeyY'))wireUndo(k==='KeyY'||e.shiftKey);
 else return false;
 e.preventDefault();return true
}
function wireAction(id){
 const [a,v]=id.split('/');
 if(a==='whole'||a==='edit'&&route?.u===v){
  if(route&&!wireDrag){wireSelect(-1,true);wireCursor=null;wireRender()}
  return
 }
 if(a==='edit'){
  const w=project.wires?.find(q=>q.u===v);if(!w)return;
  if(!cableTool()){cancelMove();selection.clear();pendingPort=null;editNode=''}
  tool=toolForRoute(w);resetWire(w);refresh();return
 }
 if(a==='new'){resetWire();wireRender();return}
 if(a==='exit'){setTool('select');return}
 if(!route)return;
 const w=route,map=wireMap(project.items);
 if(a==='save'){
  if(!w.to)return notify(routeText('interaction.8b1a2d6d8','end'));
  const msg=wirePair(w.from,w.to,map);if(msg||socketTaken(w.from)||socketTaken(w.to))return notify(msg||rfT("interaction.5476ea998"));
  const data=clone(w),add=w.s===project.steps.length;
  if(add&&project.steps.length>=1000)return notify(rfT("interaction.5a7d6654c"));
  if(!project.wires.some(o=>w.u===o.u)&&project.wires.length>=1000)return notify(rfT("interaction.9bf0a3e14"));
  if(project.strict){
   const match=[...project.wires.filter(q=>q.u!==data.u),data];
   if([...stock({...project,wires:match}).values()].some(v=>isCable(v.id)&&v.rest<0))return notify(rfT("interaction.5b4e3f764"))
  }
  resetWire();
  change(()=>{
   if(add)project.steps.push(makeStep(rfT("interaction.67972c3fc")));
   const j=project.wires.findIndex(o=>o.u===w.u);
   if(j<0)project.wires.push(data);else project.wires[j]=data;
   stepIdx=data.s=availableStep(project,data)
  });return notify((routeText('interaction.f1e14e4e2','save')+" ")+(stepIdx+1)+'.')
 }
 if(a==='remove'){
  resetWire();
  if(!project.wires.some(q=>q.u===w.u))return wireRender();
  return change(()=>{project.wires=project.wires.filter(q=>q.u!==w.u)})
 }
 if(a==='end'){
  rememberWire();wireSelect();
  if(v==='from'&&w.to){w.from=w.to;w.via.reverse()}
  else if(v==='from')resetWire();
  w.to=null
 }
 if(a==='point'&&w.via[+v])wireSelect(+v);
 if(a==='drop'||a==='back'){
  const i=a==='back'&&bendIndex<0?w.via.length-1:bendIndex;
  if(w.via[i]){rememberWire();w.via.splice(i,1);wireSelect()}
  else if(a==='back'&&w.to){rememberWire();w.to=null;wireSelect()}
  else if(a==='back')resetWire()
 }
 if(a==='insert'&&w.to){
  const at=v==null?bendIndex<0?w.via.length:bendIndex+1:+v;
  const pts=[w.from,...w.via,w.to].map(q=>wirePoint(q,map));
  return appendBend(localBend(pts[at].clone().lerp(pts[at+1],.5)),at)
 }
 wireCursor=null;wireRender()
}
function wireChange(el){
 const k=el.dataset.change.slice(5),v=el.value;
 if(k==='socket'&&v){
  const [u,j]=v.split('/'),a=byUid(u);
  return a&&chooseEnd(wireSockets(a)[+j])
 }
 if(!route)return;
 rememberWire();
 if(k==='color')route.color=v;
 if(k==='step')route.s=+v;
 if(k==='length')route.length=+v;
 if(k.startsWith('loc')&&Number.isFinite(+v)&&Math.abs(+v)<50000){
  const o=route.via[bendIndex];if(!o)return;
  const p=wirePoint(o,wireMap(project.items));p.setComponent(+k[3],+v);
  route.via[bendIndex]=localBend(p,byUid(o.u))
 }
 wireRender()
}
function wireReadout(){
 if(!route)return;
 const map=wireMap(project.items),mm=leadShape(route,map).mm;
 const len=leadSize(route,mm,map,project),bad=route.to&&wireFamily(byUid(route.from.u))==='mind'&&(!len||len<mm);
 const n=$('wireMeasure');
 if(n){
  n.textContent=(route.to?(rfT("interaction.9de9103a9")+" "):(rfT("interaction.011f09646")+" "))+Math.ceil(mm)+(" "+rfT("engine.b8d125b76"))+(len?("  "+rfT("interaction.e32751124")+" ")+len/10+(" "+rfT("engine.df5763ef7")):'')+(bad?("  "+rfT("interaction.c73bee9d8")):'');
  n.classList.toggle('warn',!!bad)
 }
 if(route.via[bendIndex]){
  const p=wirePoint(route.via[bendIndex],map);
  $('right').querySelectorAll('[data-axiswire]').forEach(x=>x.value=round(p.getComponent(+x.dataset.axiswire),1))
 }
}
function wireInspector(){
 const w=route,box=$('right'),prev=box.scrollTop,map=wireMap(project.items),list=visible();
 const wb=(k,n,c='flat',hint='')=>btn('wire:'+k,n,c,hint);
 const field=(k,n,h)=>'<label class="pField"><span>'+esc(n)+'</span>'+h.replace('#w#','data-change="wire:'+k+'"')+'</label>';
 const select=(k,n,o,v)=>field(k,n,'<select #w#>'+opts(o,v)+'</select>');
 const own=w&&project.wires?.some(q=>q.u===w.u),begin=w?.from,finish=w?.to;
 const name=p=>{const a=map.get(p.u);return esc(meta(a.id).name)+' №'+(project.items.indexOf(a)+1)+(p.slot?' · '+p.slot:'')};
 const end=(p,key)=>'<div class="wEnd"><span>'+name(p)+'</span>'+wb('end/'+key,'×','mini',rfT("interaction.096e00c32"))+'</div>';
 let h='<div class="section wirePane"><div class="row"><h3>'+ic(tool)+' '+(airTool()?rfT('rm2.air'):own?rfT("ui.f52eadedc"):rfT("ui.4accd1439"))+'</h3>'+wb('exit',ic('left'),'mini',rfT("interaction.4ea428434"))+'</div>';
 h+='<div class="wTip">'+(!begin?routeText('interaction.2e33ab67b','begin'):!finish?routeText('interaction.16350ec58','mid'):routeText('interaction.8d7528270','done'))+'</div>';
 if(begin)h+=end(begin,'from');
 if(finish)h+=end(finish,'to');
 else{
  const available=[['',rfT("interaction.cfeab63f3")]];
  for(const a of list)for(const [i,p] of wireSockets(a).entries())if(acceptsSocket(p)&&!socketTaken(p)&&!wirePair(begin,p,map))available.push([a.u+'/'+i,meta(a.id).name+' №'+(project.items.indexOf(a)+1)+' · '+p.slot]);
  if(airTool()&&available.length===1)h+='<div class="wTip">'+esc(rfT('rm2.free'))+'</div>';
  h+=("<select aria-label=\""+rfT("interaction.256b01063")+"\" data-change=\"wire:socket\">")+opts(available,'')+("</select><small>"+rfT("interaction.4ee96358e")+"</small>")
 }
 if(begin){
  h+=("<div class=\"wSub row\"><span>"+rfT("ui.3226fe57c")+"</span>")+wb('whole',routeText('interaction.8a278a829','whole'),wholeWire?'flat active':'flat',rfT("interaction.9dc14973b"))+'</div><div class="wSteps">';
  for(let i=0;i<w.via.length;i++)h+=wb('point/'+i,''+(i+1),i===bendIndex?'flat active':'flat',rfT("interaction.d7e8d8159"));
  h+=(finish?wb('insert',ic('plus'),'flat',rfT("interaction.4774ef738"))+(w.via.length?wb('insert/0',rfT("interaction.83a12e07b"),'flat',rfT("interaction.de1fe2157")):''):'')+(w.via[bendIndex]?wb('drop',ic('trash'),'flat',rfT("interaction.d965ac9f0")):'')+'</div>';
  if(w.via[bendIndex]){
   const p=w.via[bendIndex];
   h+=("<small>"+rfT("interaction.4ffa37901")+" ")+(bendIndex+1)+' · '+(p.u?esc(meta(map.get(p.u).id).name):rfT("interaction.e20f4478a"))+(" "+rfT("interaction.c96757fdc")+"</small><div class=\"wXYZ\">")+['X','Y','Z'].map((ax,j)=>'<label>'+ax+'<input type="number" step="1" data-axiswire="'+j+'" data-change="wire:loc'+j+'"></label>').join('')+'</div>'
  }
  if(wholeWire||w.via[bendIndex])h+=("<small class=\"wireDeleteHint\">"+rfT("interaction.68b508573")+" ")+(wholeWire?rfT("interaction.f24019ec6"):(rfT("interaction.ffbfc4a6b")+" ")+(bendIndex+1))+'</small>';
  h+=("<small>"+rfT("interaction.6de034ef1")+"</small>");
  const min=availableStep(project,{...w,s:0}),steps=project.steps.flatMap((t,i)=>i>=min&&(!t.nodeId||t.nodeId===project.steps[min].nodeId)?[[i,(rfT("engine.ee899dd5c")+" ")+(i+1)+(t.name?' · '+fieldText(t,'name'):'')]]:[]);
  steps.push([project.steps.length,rfT("interaction.1a9a6da48")]);
  w.s=w.s===project.steps.length?w.s:availableStep(project,w);
  h+=select('step',rfT("interaction.c7b60f34f"),steps,w.s);
  if(wireFamily(map.get(w.from.u))==='mind')h+=select('length',rfT("interaction.b8b5ea12b"),[[0,rfT("interaction.3c0907ba0")],[200,rfT("interaction.054a92fa3")],[350,rfT("interaction.197526ad3")],[500,rfT("interaction.2e1e0b07d")]],w.length);
  h+=field('color',rfT("engine.84b22ed2a"),'<input #w# type="color" value="'+w.color+'">')+'<b id="wireMeasure"></b>';
  const hub=[w.from,w.to].find(p=>p?.slot&&wireHub(map.get(p.u))),device=hub&&map.get((w.from===hub?w.to:w.from)?.u);
  if(device?.port&&device.port!==hub.slot&&device.port!==hub.slot.replace(/^[MP]/,''))h+=("<div class=\"wWarning\">"+rfT("interaction.60d547da3")+" ")+esc(device.port)+(rfT("interaction.5c2911ed6")+"</div>");
  const hint=leadHint(w);if(hint)h+='<div class="wWarning">'+esc(hint)+'</div>';
  h+='<div class="wButtons">'+wb('save',rfT("interaction.398c7d4f7"),'solid','Enter')+wb('new',rfT("ui.0ec753be8"),'flat','Esc')+(own?wb('remove',ic('trash'),'flat',rfT("interaction.52ebf759f")):'')+'</div>'
 }
 h+='</div>';
 const routes=project.wires?.filter(w=>toolForRoute(w)===tool)||[];
 if(routes.length)h+=("<div class=\"section\"><h3>"+routeText('interaction.7b03e5251','tubes')+" ")+routes.length+'</h3>'+project.steps.map((t,i)=>wireList(i)).join('')+'</div>';
 box.innerHTML=h;box.scrollTop=prev;wireReadout()
}

// Check the centreline against the displayed triangles, skipping the two plugs.
// This is an editing hint. It does not impose a physical bend radius.
function leadCrossing(w,map=wireMap(project.items)){
 if(!w.from||!w.to)return null;
 const {line}=leadShape(w,map),cast=new T.Raycaster();
 const objects=visible().map(a=>[a,objMap.get(a.u),bound(a)]).filter(row=>row[1]?.visible);
 let seg=1;
 for(let i=2;i<line.length-1;i++){
  const a=line[i-1],b=line[i],delta=b.clone().sub(a),len=delta.length();
  if(len<.01)continue;
  const box=new T.Box3().setFromPoints([a,b]);
  cast.set(a,delta.normalize());cast.near=.00001;cast.far=len;
  for(const [part,o,bounds] of objects){
   if(!box.intersectsBox(bounds))continue;
   const hit=cast.intersectObject(o,true)[0];if(!hit)continue;
   if(hit.point.distanceTo(line[0])<8.1&&part.u===w.from.u||hit.point.distanceTo(line.at(-1))<8.1&&part.u===w.to.u)continue;
   return {part,seg,p:hit.point}
  }
  if(w.via[seg-1]&&wirePoint(w.via[seg-1],map).distanceToSquared(b)<.0001)seg++
 }
 return null
}
function leadHint(w){
 const hit=leadCrossing(w);
 if(!hit)return '';
 const n=w.via.length;
 return (rfT("interaction.9b4696940")+" ")+(n?hit.seg===1?rfT("interaction.fdf3db46e"):hit.seg>n?(rfT("interaction.f5c9d531c")+" ")+n:(rfT("ui.05c77b2d0")+" ")+(hit.seg-1)+(" "+rfT("ui.a59e2c242")+" ")+hit.seg:rfT("interaction.f0394f120"))+rfT("interaction.22fe31dbc")+meta(hit.part.id).name+'».'
}
function initialBow(w,map){
 if(w.via.length||!w.from.slot||!w.to.slot)return;
 const a=wirePoint(w.from,map),b=wirePoint(w.to,map);
 const u=direction(map.get(w.from.u),w.from.n),v=direction(map.get(w.to.u),w.to.n);
 if(u.dot(v)<.88)return;
 const n=u.add(v).normalize(),c=a.clone().lerp(b,.5);
 const offset=clamp(a.distanceTo(b)*.36,18,55)+Math.abs(a.clone().sub(b).dot(n))*.5;
 w.via=[localBend(c.addScaledVector(n,offset),map.get(w.from.u))];bendIndex=0
}



// Support markers and the incomplete contour are UI-only, just like a wire draft.
let beltDraft=null;
const beltRoot=new T.Group();scene.add(beltRoot);
function beltText(k,...a){return rfT('belt.'+k,...a)}
function beltReadout(path){
 if(!path)return '';
 if(path.error)return '<div class="warn">'+esc(beltText(path.error))+'</div>';
 const strain=round(path.stretch,1);
 return '<div class="beltMetric"><b>'+esc(beltText('stretch',strain))+'</b><br>'+esc(beltText('measure',round(path.length,1),round(path.rest,1)))+
  (strain<-.1?'<div class="warn">'+esc(beltText('slack',round(path.rest-path.length,1)))+'</div>':'')+
  (path.wide?'<div class="warn">'+esc(beltText('wide'))+'</div>':'')+
  (strain>0?'<small>'+esc(beltText('limit'))+'</small>':'')+'</div>'
}
function beltControls(a){
 return '<div class="beltActions">'+beltReadout(beltCache.get(a))+
  btn('belt:start',beltText(a.belt?'edit':'fit'),'flat mini')+(a.belt?btn('belt:release',beltText('release'),'flat mini'):'')+'</div>'
}
function beginBelt(part,editing=false,drop=null){
 const available=visible().filter(a=>beltSeats.has(a.id)&&sameSystem(a,part));
 if(!editing)selection.clear();
 tool='select';pendingPort=null;
 beltDraft={part,editing,available,chosen:editing?(part.belt||[]).map(byUid).filter(a=>available.includes(a)):[],over:null,marks:[]};
 sceneParts();inspector();chromeUI();
 if(editing&&objMap.has(part.u))objMap.get(part.u).visible=false;
 beltPreview();if(drop)beltPoint(drop,true)
}
function endBelt(){
 if(!beltDraft)return;
 const o=objMap.get(beltDraft.part.u);if(o)o.visible=true;
 beltDraft=null;freeParts(beltRoot);
 const marks=$('beltMarks');if(marks){marks.innerHTML='';marks.hidden=true}
 if(surface)surface.domElement.style.cursor='default';schedule()
}
function beltPanel(){
 const {part,available,chosen,editing}=beltDraft;
 const picks=chosen.map((a,i)=>'<div class="beltRow"><b>'+(i+1)+'</b>'+esc(meta(a.id).name)+'</div>').join('');
 const ids=[...beltSeats.keys()].filter(id=>meta(id).b===meta(part.id).b).map(id=>id.replace(/^VX-/,''));
 $('right').innerHTML='<div class="beltPanel"><h3>'+esc(beltText('name'))+'</h3><b>'+esc(meta(part.id).name)+'</b>'+
 '<div class="muted">'+(available.length?esc(beltText('pick')):esc(beltText('empty'))+'<br>'+ids.join(' · '))+'</div>'+picks+
 '<div id="beltInfo" aria-live="polite"></div>'+
 (chosen.length?btn('belt:finish',beltText(chosen.length===1?'ring':'finish'),'solid')+btn('belt:back',beltText('back'),'flat'):'')+
 (!editing?btn('belt:manual',beltText('manual'),'flat'):'')+btn('belt:cancel',rfT('ui.0ec753be8')+' · Esc','flat')+'</div>'
}
function drawBeltTags(){
 if(!beltDraft)return;
 const el=$('beltMarks'),d=beltDraft,canvas=surface.domElement;
 const rect=canvas.getBoundingClientRect();
 d.marks=[];let html='';
 for(let a of d.available){
  const pt=projected(seatOf(a).c,rect);if(!pt)continue;
  const i=d.chosen.indexOf(a),picked=i>=0;
  d.marks.push({a,pt});html+='<span class="'+(picked?'chosen ':'')+(d.over===a?'over':'')+'" style="left:'+pt.x+'px;top:'+pt.y+'px">'+(picked?i+1:'+')+'</span>'
 }
 el.innerHTML=html;el.hidden=false
}
function beltPreview(){
 const d=beltDraft;if(!d)return;
 freeParts(beltRoot);
 const rows=d.chosen.slice();
 if(d.over&&!rows.includes(d.over))rows.push(d.over);
 const path=rows.length?beltPath(d.part.id,rows):null;
 if(path?.line){
  const o=partObject({...d.part,p:path.p,q:path.q,belt:rows.map(a=>a.u)},false,false,rows);
  for(const a of o.children){
   if(!a.material.userData.local){a.material=a.material.clone();a.material.userData.local=true}
   a.material.emissive.set(path.stretch<-.1?0xf08732:0x5ba434);a.material.emissiveIntensity=.33
  }
  beltRoot.add(o)
 }
 if($('beltInfo'))$('beltInfo').innerHTML=beltReadout(path);
 surface.domElement.style.cursor=d.over?'pointer':'crosshair';schedule()
}
function beltPoint(e,click=false){
 const d=beltDraft,rect=surface.domElement.getBoundingClientRect();
 if(!d)return;
 camera.updateMatrixWorld(true);drawBeltTags();
 let gap=16,a=null;
 for(const {a:part,pt} of d.marks){
  const r=Math.hypot(e.clientX-rect.left-pt.x,e.clientY-rect.top-pt.y);
  if(r<gap){a=part;gap=r}
 }
 if(!a){const h=hitObject(e);if(d.available.includes(h))a=h}
 if(!click){if(d.over!==a){d.over=a;beltPreview()}return}
 if(!a){notify(beltText('target'));return}
 if(a===d.chosen[0])return beltAction('finish');
 const path=beltPath(d.part.id,[...d.chosen,a]);
 if(path.error)return notify(beltText(path.error));
 d.chosen.push(a);d.over=null;beltPanel();beltPreview()
}
function beltAction(k){
 const d=beltDraft;
 if(k==='start'){
  const a=primary();if(a&&elasticTypes.has(a.id)){cancelMove();beginBelt(a,true)}
  return
 }
 if(k==='release'){
  const a=primary();if(a?.belt)change(()=>{delete a.belt;beltCache.delete(a)});
  return
 }
 if(!d)return;
 if(k==='back'){d.chosen.pop();d.over=null;beltPanel();beltPreview();return}
 if(k==='manual'){endBelt();return addPiece(d.part.id,d.part.c,null,null,false,true)}
 if(k==='cancel'){endBelt();refresh();return}
 if(k!=='finish'||!d.chosen.length)return;
 const path=beltPath(d.part.id,d.chosen);
 if(path.error)return notify(beltText(path.error));
 endBelt();
 change(()=>{
  const a=d.part;
  a.belt=d.chosen.map(s=>s.u);
  const plan=nodePlan(project);
  if(!d.editing)project.items.push(a);
  a.s=Math.max(a.s,...d.chosen.map(s=>!editNode?plan.at[s.s]?.mount??s.s:s.s));
  if(!editNode)a.s=plan.at[a.s]?.mount??a.s;
  stepIdx=a.s;folded.delete(a.s);selection=new Set([a.u]);
  allowedStock(project)
 })
}
// Show the changed path while dragging a support. Do not write to the model
// until the ordinary placement transaction commits.
function followBelts(cells,ids){
 if(!cells.some(a=>a.belt))return;
 freeParts(beltRoot);
 const map=wireMap(cells);
 for(const a of cells){
  if(!a.belt||a.hide||!a.belt.some(u=>ids.has(u))||!inWorkspace(a))continue;
  const copy={...a},solved=solveBelt(copy,map),old=objMap.get(a.u);
  if(old)old.visible=false;
  if(solved.error)continue;
  const o=partObject(copy,false,false,cells);beltRoot.add(o)
 }
}

