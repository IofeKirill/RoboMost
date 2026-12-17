'use strict';
const $=id=>document.getElementById(id);
let project=fresh(),stepIdx=0,mode='edit',tool='select',selection=new Set(),pendingPort=null,drag=null,dirty=false;
let prefs={light:false,blue:false,grid:true,snap:true,holes:false,highlight:true,plane:'XZ',increment:1,angle:90,axis:'Y',favorites:[],...readStorage('rf-prefs')};
function readStorage(k){try{return JSON.parse(localStorage.getItem(k))||{}}catch{return {}}}
const allSelected=()=>project.items.filter(a=>selection.has(a.u)),primary=()=>project.items.find(a=>a.u===[...selection].at(-1)),byUid=u=>project.items.find(a=>a.u===u);
const scene=new T.Scene(),camera=new T.PerspectiveCamera(33,1,.1,45000),root=new T.Group(),effects=new T.Group(),grid=new T.Group(),portsRoot=new T.Group();
function lighting(s){
 s.add(new T.HemisphereLight(0xfffcf5,0xaabbd5,1.63));
 const k=new T.DirectionalLight(0xfff9ef,2.1);k.position.set(3,7,5);s.add(k);
 const rim=new T.DirectionalLight(0xdce9ff,1.22);rim.position.set(-5,3,-4);s.add(rim)
}
scene.add(root,effects,grid,portsRoot);lighting(scene);
const ray=new T.Raycaster(),thumbs=new Map(),objMap=new Map(),marks=[],pickArea=$('world');
let surface,controls,renderJob=0,held=null,gridY=0,lastPose=null,webGL=true,thumbRenderer;
function makeRenderer(){
 let r=new T.WebGLRenderer({antialias:true,alpha:true,preserveDrawingBuffer:true,powerPreference:'high-performance'});
 r.setClearColor(0,0);r.setPixelRatio(1);return r
}
function bootView(){
 try{surface=makeRenderer();thumbRenderer=makeRenderer()}
 catch(e){console.warn(rfT("view.106e7164f"),e);webGL=false;surface=softRenderer();thumbRenderer=softRenderer()}
 pickArea.append(surface.domElement);
 controls=new T.OrbitControls(camera,surface.domElement);
 controls.enableDamping=false;controls.minDistance=2;controls.maxDistance=19000;controls.zoomSpeed=1.15;
 controls.mouseButtons={LEFT:null,MIDDLE:T.MOUSE.PAN,RIGHT:T.MOUSE.ROTATE};
 controls.zoomToCursor=true;
 controls.addEventListener('change',()=>{schedule();if(mode==='edit')lastPose=currentView();if(drag?.ready)showDraft()});
 const canvas=surface.domElement;
 wirePointers(canvas);
 new ResizeObserver(resizeView).observe(pickArea);resizeView();
}
// OrbitControls maps pixels to millimetres using the distance to its target.
// Re-anchor depth along the view ray without moving the camera or reframing.
function navigationDepth(canvas){
 let orbit=null;
 function anchor(e){
  if(!controls.enabled||mode==='page'||!root.children.length)return;
  camera.updateMatrixWorld(true);
  const forward=camera.getWorldDirection(V()),eye=camera.position;
  const depth=p=>p.clone().sub(eye).dot(forward);
  const hit=rayAt(e).intersectObjects(root.children,true).find(h=>h.object.visible&&h.distance>camera.near);
  let d=hit?depth(hit.point):0;
  if(!hit){
   const a=primary(),prev=depth(controls.target);
   // Preserve the working depth over gaps. A selected part rescues a
   // collapsed target, even on opening an old, tightly zoomed project.
   d=prev;
   if(a&&objMap.has(a.u)){
    const focus=depth(bound(a).getCenter(V()));
    if(prev<focus*.33)d=focus
   }
   if(d<=controls.minDistance*1.05){
    const center=rayAt({clientX:canvas.getBoundingClientRect().left+canvas.clientWidth/2,clientY:canvas.getBoundingClientRect().top+canvas.clientHeight/2}).intersectObjects(root.children,true)[0];
    if(center)d=depth(center.point)
   }
  }
  if(!Number.isFinite(d)||d<controls.minDistance)return;
  controls.target.copy(eye).addScaledVector(forward,Math.min(d,controls.maxDistance));
  // Orbit about the picked surface even off-centre. Store the offset in
  // camera coordinates, so the grabbed point remains under the same pixel.
  if(e.button===2&&hit)orbit={id:e.pointerId,point:hit.point.clone(),offset:hit.point.clone().sub(controls.target).applyQuaternion(camera.quaternion.clone().invert())}
 }
 canvas.addEventListener('wheel',anchor,{capture:true,passive:true});
 canvas.addEventListener('pointerdown',e=>{orbit=null;if(e.button===1||e.button===2)anchor(e)},true);
 const end=e=>{if(orbit?.id===e.pointerId)orbit=null};
 for(const k of ['pointerup','pointercancel','lostpointercapture'])canvas.addEventListener(k,end,true);
 controls.addEventListener('change',()=>{
  if(orbit){
   const delta=orbit.point.clone().sub(orbit.offset.clone().applyQuaternion(camera.quaternion)).sub(controls.target);
   camera.position.add(delta);controls.target.add(delta);camera.updateMatrixWorld(true);
   if(mode==='edit')lastPose=currentView()
  }
  if(cableTool()&&route?.from&&!route.to&&!wireDrag&&lastCanvasPoint&&inside(lastCanvasPoint))wireMotion(lastCanvasPoint)
 })
}
function resizeView(){
 let w=pickArea.clientWidth,h=pickArea.clientHeight;if(!w||!h||!surface)return;
 let r=webGL?Math.min(window.devicePixelRatio||1,2):Math.min(1,950/w);
 surface.setSize(Math.round(w*r),Math.round(h*r),false);camera.aspect=w/h;camera.updateProjectionMatrix();if(drag?.ready)showDraft();schedule()
}
function nearPlane(cam){
 const dist=cam.position.distanceTo(controls.target);
 const next=clamp(dist*.045,.1,80);
 if(Math.abs(cam.near-next)>.0001){cam.near=next;cam.updateProjectionMatrix()}
}
function schedule(){if(!renderJob)renderJob=requestAnimationFrame(()=>{renderJob=0;if(!surface||mode==='page')return;nearPlane(camera);surface.render(scene,camera);axesBadge();drawBallHandles();drawWireHandles();if(typeof drawBeltTags==="function")drawBeltTags()})}
function axesBadge(){
 const c=camera.quaternion.clone().invert();let lines='';
 for(let [i,n] of ['X','Y','Z'].entries()){let t=new T.Vector3().setComponent(i,1).applyQuaternion(c),col=['#ec7366','#8bc068','#6eb5ec'][i],x=25+t.x*15,y=25-t.y*15;
 lines+='<path d="M25 25L'+x+' '+y+'" stroke="'+col+'" stroke-width="1.7"/><text x="'+(25+t.x*22)+'" y="'+(28-t.y*22)+'" fill="'+col+'" font-size="9" font-weight="bold" text-anchor="middle">'+n+'</text>'}
 $('axis').innerHTML='<svg viewBox="-3 -3 56 56">'+lines+'</svg>'
}
function currentView(){return {p:pretty(camera.position),t:pretty(controls.target)}}
function applyView(v){
 if(!v)return;controls.target.copy(V(v.t));camera.position.copy(V(v.p));
 if(camera.aspect<1)camera.position.sub(controls.target).multiplyScalar(1/camera.aspect).add(controls.target);
 controls.update();schedule()
}
const presets={iso:[-.95,1.15,1.38],top:[0,1,.0001],front:[0,.0001,1],side:[1,.0001,0],left:[-1,0,0],back:[0,0,-1],bottom:[0,-1,.0001]};
function fitCamera(cam,box,dir,margin=1.18){
 if(box.isEmpty())box=new T.Box3(V([-60,0,-60]),V([60,20,60]));
 const c=box.getCenter(V()),ofs=dir.clone().normalize();if(!ofs.length())ofs.copy(V(presets.iso)).normalize();
 cam.position.copy(c).add(ofs);cam.lookAt(c);const rot=cam.quaternion.clone().invert(),tan=Math.tan(cam.fov*RAD/2);
 let dist=4;
 for(let a of [box.min.x,box.max.x])for(let b of [box.min.y,box.max.y])for(let z of [box.min.z,box.max.z]){
  let v=V([a,b,z]).sub(c).applyQuaternion(rot);dist=Math.max(dist,v.z+margin*Math.max(Math.abs(v.x)/cam.aspect,Math.abs(v.y))/tan)
 }
 cam.position.copy(c).addScaledVector(ofs,dist);cam.lookAt(c);cam.updateMatrixWorld();return c
}
let editNode='';
function inWorkspace(a){return !editNode||project.steps[a.s]?.nodeId===editNode}
function visible(){return mode==='edit'?project.items.filter(a=>!a.hide&&inWorkspace(a)):assemblyItems(project,stepIdx)}
function frame(items=visible(),reset=true,dir=null){
 const v=dir||(!reset?camera.position.clone().sub(controls.target):V(presets.iso));
 controls.target.copy(fitCamera(camera,routeBounds(items,mode==="guide"?stepIdx:-1),v,1.10));controls.update();schedule()
}
function fitStep(){if(project.steps[stepIdx]?.view)applyView(project.steps[stepIdx].view);else frame()}
function disposeNodes(g){g.traverse(n=>{if(n.geometry&&!n.userData.shared)n.geometry.dispose();if(n.material)n.material.dispose()});g.clear()}
function rebuildGrid(){
 disposeNodes(grid);grid.visible=prefs.grid&&mode==='edit';
 const visibleItems=visible(),box=bounds(visibleItems),center=box.getCenter(V()),pitch=spacing[project.brand]||8;
 gridY=box.isEmpty()?0:box.min.y-.3;
 if(!grid.visible)return;
 let len=clamp(Math.ceil(Math.max(28,box.getSize(V()).length()/pitch*1.35)/10)*5,15,100);
 let cx=Math.round(center.x/pitch/5)*pitch*5,cz=Math.round(center.z/pitch/5)*pitch*5;
 for(let major of [false,true]){
  let pts=[];for(let i=-len;i<=len;i++)if((i%5===0)===major){
   pts.push(cx+i*pitch,gridY,cz-len*pitch,cx+i*pitch,gridY,cz+len*pitch,cx-len*pitch,gridY,cz+i*pitch,cx+len*pitch,gridY,cz+i*pitch)
  }
  let g=new T.BufferGeometry();g.setAttribute('position',new T.Float32BufferAttribute(pts,3));
  grid.add(new T.LineSegments(g,new T.LineBasicMaterial({color:prefs.light?0x70818a:0xb4bdc9,transparent:true,opacity:major?.28:.104,depthWrite:false})))
 }
}
function outline(o,col){
 let box=new T.BoxHelper(o,col);box.material.transparent=true;box.material.opacity=.92;box.material.depthTest=false;box.renderOrder=500;effects.add(box)
}
function sceneParts(){
 freeParts(root);objMap.clear();disposeNodes(effects);
 const visibleList=visible();for(const a of visibleList){
  if(!assets.has(a.id))continue;
  const sel=mode==='edit'&&selection.has(a.u);
  let o=partObject(a,mode==='guide'&&prefs.highlight&&a.s===stepIdx,sel,visibleList);objMap.set(a.u,o);root.add(o);
  if(sel&&selection.size<32)outline(o,prefs.blue?0x64bdf5:prefs.light?0x174b42:0xc1e86b)
 }
 root.updateMatrixWorld(true);drawLeads(visibleList);rebuildGrid();drawPorts();schedule();
 surface.domElement.title='';
 surface.domElement.style.cursor=mode!=='edit'?'default':tool==='link'||tool==='wire'?'crosshair':tool==='move'?'move':'default'
}
function drawPorts(){
 disposeNodes(portsRoot);marks.length=0;
 if(mode!=='edit'||tool==='wire'||(!prefs.holes&&tool!=='link'))return;
 const start=pendingPort&&byUid(pendingPort.u),origin=start&&port(start,pendingPort.i);
 let points=[],occupied=start?occupiedPorts(project,selection):null;
 for(let a of visible()){
  if(tool!=='link'&&selection.size&&!selection.has(a.u))continue;
  if(start&&(meta(start.id).b!==meta(a.id).b||a!==start&&selection.has(a.u)))continue;
  let cache=new Set();
  for(let i=0;i<meta(a.id).ports.length;i++){
   if(occupied?.has(slotKey(a,i)))continue;
   let x=port(a,i);if(start&&(a===start?i!==pendingPort.i:!can(origin.t,x.t)))continue;
   let key=x.p.toArray().map(t=>t.toFixed(2)).join('/');if(cache.has(key)){
    const match=points.findLast(p=>p.a===a&&p.key===key);if(match)match.variants.push(i);continue
   }
   cache.add(key);points.push({a,key,i,p:x.p,t:x.t,variants:[i]})
  }
 }
 const sphere=new T.SphereGeometry(1,9,7),r=clamp(camera.position.distanceTo(controls.target)*.0042,.85,3);
 if(points.length){
  let mat=new T.MeshBasicMaterial({depthTest:false,depthWrite:false,transparent:true,opacity:.92});
  let mesh=new T.InstancedMesh(sphere,mat,points.length);mesh.renderOrder=650;mesh.frustumCulled=false;
  points.forEach((f,i)=>{
   let a=f.a===start;let sz=a?r*1.35:r;
   mesh.setMatrixAt(i,new T.Matrix4().makeScale(sz,sz,sz).setPosition(f.p));mesh.setColorAt(i,new T.Color(a?0xff7c18:start?0x8bef57:f.t.includes('Hole')?0x43c1fc:0xffac41));marks.push(f)
  });portsRoot.add(mesh)
 }else sphere.dispose();schedule()
}
function rayAt(e){
 let r=surface.domElement.getBoundingClientRect();camera.updateMatrixWorld();ray.setFromCamera(new T.Vector2((e.clientX-r.left)*2/r.width-1,1-(e.clientY-r.top)*2/r.height),camera);return ray
}
function planeAt(e,p,plane=prefs.plane){
 let normal=V(plane==='XZ'?[0,1,0]:plane==='XY'?[0,0,1]:[1,0,0]);
 rayAt(e);
 const forward=camera.getWorldDirection(V());
 // In an edge-on view use the screen plane, avoiding jumps near the horizon.
 if(Math.abs(normal.dot(forward))<.22||Math.abs(normal.dot(ray.ray.direction))<.055)normal=forward;
 const at=n=>ray.ray.intersectPlane(new T.Plane().setFromNormalAndCoplanarPoint(n,p),V());
 return at(normal)||at(forward)
}
function hitObject(e){let n=rayAt(e).intersectObjects(root.children,true)[0]?.object;while(n&&!n.userData.uid)n=n.parent;return n&&byUid(n.userData.uid)}
function closestMark(e){
 let r=surface.domElement.getBoundingClientRect(),best=16,result=null;
 for(let rec of marks){let v=rec.p.clone().project(camera);if(v.z< -1||v.z>1)continue;
 let d=Math.hypot((v.x+1)*r.width*.5+r.left-e.clientX,(1-v.y)*r.height*.5+r.top-e.clientY)+(v.z+1)*.0001;if(d<best){best=d;result=rec}}
 return result
}
function headerArt(sceneItems,highlight,view,w=500,h=350,single=false,capture=null){
 if(!sceneItems.length)return '';
 let s=new T.Scene(),g=new T.Group(),cam=new T.PerspectiveCamera(view?33:26,w/h,.05,48000);lighting(s);s.add(g);
 for(const a of sceneItems)if(assets.has(a.id))g.add(partObject(a,highlight!==null&&a.s===highlight,false,sceneItems));
 if(!single&&Number.isInteger(highlight)){
  const map=wireMap(sceneItems);
  for(const w of visibleWires(project,sceneItems,highlight))g.add(wireBody(w,map,w.s===highlight))
 }
 if(view){cam.position.copy(V(view.p));cam.lookAt(V(view.t))}
 else fitCamera(cam,single?bounds(sceneItems):routeBounds(sceneItems,highlight),V(Array.isArray(single)?single:single?[.82,1.18,1.05]:presets.iso),single?1.04:1.13);
 cam.near=clamp(cam.position.distanceTo(bounds(sceneItems).getCenter(V()))*.045,.08,80);cam.updateProjectionMatrix();
 thumbRenderer.setSize(w,h,false);thumbRenderer.render(s,cam);const url=capture?capture(thumbRenderer.domElement):thumbRenderer.domElement.toDataURL('image/png');freeParts(g);return url
}
async function thumb(img,id,c){
 if(!img||!img.isConnected)return;
 const key=id+'|'+c;
 if(!thumbs.has(key)){
  await modelData(id);if(!img.isConnected)return;
  thumbs.set(key,headerArt([instance(id,c)],null,null,146,110,true))
 }
 img.src=thumbs.get(key)
}
// Portable fallback for school computers without hardware acceleration.
function softRenderer(){
 const canvas=document.createElement('canvas'),ctx=canvas.getContext('2d',{alpha:true});
 function render(s,cam){
  let w=canvas.width,h=canvas.height;let buf=ctx.createImageData(w,h),pixels=buf.data,zbuf=new Float32Array(w*h).fill(Infinity);
  cam.updateMatrixWorld();s.updateMatrixWorld(true);
  const pr=new T.Matrix4().multiplyMatrices(cam.projectionMatrix,cam.matrixWorldInverse),m=new T.Matrix4();
  function proj(a){return a.applyMatrix4(m).multiply(V([w/2,-h/2,1])).add(V([w/2,h/2,0]))}
  s.traverseVisible(o=>{
   if(!o.isMesh||o.isInstancedMesh)return;
   m.multiplyMatrices(pr,o.matrixWorld);
   let pos=o.geometry.attributes.position,f=o.geometry.index?.array;if(!f)return;
   let v=new Float64Array(pos.count*3),world=new Float64Array(pos.count*3),mv=new T.Matrix4().multiplyMatrices(cam.matrixWorldInverse,o.matrixWorld),tmp=new T.Vector3(),c=o.material.color.clone().add(o.material.emissive?.clone().multiplyScalar(o.material.emissiveIntensity)||new T.Color(0)).convertLinearToSRGB();
   for(let i=0;i<pos.count;i++){tmp.fromBufferAttribute(pos,i).applyMatrix4(mv).toArray(world,i*3);proj(tmp.fromBufferAttribute(pos,i)).toArray(v,i*3)}
   const u=V(),l=V(),r=V();
   for(let i=0;i<f.length;i+=3){
    let a=f[i]*3,b=f[i+1]*3,q=f[i+2]*3,ax=v[a],ay=v[a+1],az=v[a+2],x=v[b]-ax,y=v[b+1]-ay,z=v[b+2]-az,X=v[q]-ax,Y=v[q+1]-ay,Z=v[q+2]-az;
    let det=x*Y-y*X;if(Math.abs(det)<.01||az>1||az< -1)continue;
    let lx=Math.max(0,Math.floor(ax+Math.min(0,x,X))),ux=Math.min(w-1,Math.ceil(ax+Math.max(0,x,X)));
    let ly=Math.max(0,Math.floor(ay+Math.min(0,y,Y))),uy=Math.min(h-1,Math.ceil(ay+Math.max(0,y,Y)));
    u.fromArray(world,a);l.fromArray(world,b).sub(u);r.fromArray(world,q).sub(u);l.cross(r).normalize();
    if(l.dot(u)>0)l.negate();
    const direct=-.48*l.x+.68*l.y+.55*l.z,fill=.75*l.x+.52*l.y-.4*l.z;
    let light=Math.min(1.13,.49+.095*l.y+.55*Math.max(0,direct)+.32*Math.max(0,fill));
    for(let py=ly;py<=uy;py++)for(let px=lx;px<=ux;px++){
     let u=((px+.5-ax)*Y-(py+.5-ay)*X)/det,t=(x*(py+.5-ay)-y*(px+.5-ax))/det;
     if(u<-.00001||t<-.00001||u+t>1.00001)continue;
     let depth=az+u*z+t*Z,k=py*w+px;
     if(depth>=zbuf[k])continue;zbuf[k]=depth;k*=4;pixels[k]=c.r*255*light;pixels[k+1]=c.g*255*light;pixels[k+2]=c.b*255*light;pixels[k+3]=255
    }
   }
  });
  // Emphasise depth discontinuities between parts in the software view.
  for(let k=w+1;k<zbuf.length-w-1;k++){
   let z=zbuf[k];if(z===Infinity)continue;
   if(Math.max(zbuf[k-1],zbuf[k+1],zbuf[k-w],zbuf[k+w])-z>(1-z)*.025)
    for(let i=4*k;i<4*k+3;i++)pixels[i]*=.64
  }
  ctx.putImageData(buf,0,0);
  s.traverseVisible(o=>{
   if(!o.isLineSegments)return;
   m.multiplyMatrices(pr,o.matrixWorld);let p=o.geometry.attributes.position,ix=o.geometry.index?.array;
   ctx.strokeStyle='#'+o.material.color.getHexString();ctx.globalAlpha=o.material.opacity;ctx.beginPath();
   for(let i=0;i<(ix?.length||p.count);i+=2){let a=proj(V().fromBufferAttribute(p,ix?ix[i]:i)),b=proj(V().fromBufferAttribute(p,ix?ix[i+1]:i+1));if(a.z>1||b.z>1)continue;ctx.moveTo(a.x,a.y);ctx.lineTo(b.x,b.y)}
   ctx.stroke();ctx.globalAlpha=1
  });
  if(s===scene&&!drag)for(let f of marks){let t=f.p.clone().applyMatrix4(pr);ctx.beginPath();ctx.fillStyle=pendingPort?'#88df51':'#44caff';ctx.arc((t.x+1)*w/2,(1-t.y)*h/2,4,0,Math.PI*2);ctx.fill()}
 }
 return {domElement:canvas,setSize(w,h){canvas.width=w;canvas.height=h},render}
}
