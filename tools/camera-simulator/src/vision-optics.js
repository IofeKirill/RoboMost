import {RaycastResult,Vec3} from 'cannon-es';

export const VISION_MODELS = {
 'be-1743':{name:'BE-1743',width:240,height:240,horizontalFov:80,interval:.08},
 'be-1756':{name:'BE-1756',width:640,height:480,horizontalFov:78,interval:.08}
};
export const CAMERA_CARD_TYPES = {
 qrcode:'QR-код',apriltag:'AprilTag 36h11',tag:'Метка BE-1743',sign:'Дорожный знак',
 image:'Изображение',object:'Предмет',face:'Лицо',gesture:'Жест',human:'Фигура человека'
};
export function cameraPorts(controller,model){
 if(model==='be-1756')return controller==='E7'?[7,8]:[];
 return controller==='E7'?[8,7]:controller==='E6'?[8]:controller==='M6'?[5]:[];
}

const luminance=rgb=>rgb[0]*.2126+rgb[1]*.7152+rgb[2]*.0722;
export const rgbHex=color=>[1,3,5].map(index=>parseInt(color.slice(index,index+2),16));
export function rgbLab(rgb){
 const [r,g,b]=rgb.map(v=>v/255).map(v=>v<=.04045?v/12.92:((v+.055)/1.055)**2.4);
 const curve=v=>v>.008856?Math.cbrt(v):7.787*v+16/116;
 const x=curve((.4124564*r+.3575761*g+.1804375*b)/.95047);
 const y=curve(.2126729*r+.7151522*g+.072175*b);
 const z=curve((.0193339*r+.119192*g+.9503041*b)/1.08883);
 return [116*y-16,500*(x-y),200*(y-z)];
}
export const labDistance=(a,b)=>Math.hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);

export function cameraPose(robot,port){
 const device=robot.devices[port],model=VISION_MODELS[device.cameraModel],body=robot.chassis;
 const origin=robot.devicePosition(port),forward=body.vectorToWorldFrame(new Vec3(...device.axis));
 const up=body.vectorToWorldFrame(new Vec3(...device.up)),right=forward.cross(up);
 const tanX=Math.tan(model.horizontalFov*Math.PI/360),tanY=tanX*model.height/model.width;
 return {origin,forward,up,right,tanX,tanY,fov:Math.atan(tanY)*360/Math.PI};
}

export function project(pose,point){
 const delta=point.vsub(pose.origin),depth=delta.dot(pose.forward);
 if(depth<=.008||depth>4)return null;
 return [.5+delta.dot(pose.right)/(2*depth*pose.tanX),.5-delta.dot(pose.up)/(2*depth*pose.tanY)];
}
const inFrame=([x,y])=>x>=0&&x<=1&&y>=0&&y<=1;
function direction(pose,x,y){
 return pose.forward.vadd(pose.right.scale((2*x-1)*pose.tanX)).vadd(pose.up.scale((1-2*y)*pose.tanY));
}
function cast(robot,origin,end){
 const result=new RaycastResult();
 robot.world.raycastClosest(origin,end,{collisionFilterMask:robot.sensorCollisionMask,skipBackfaces:true},result);
 return result.hasHit?result:null;
}
function fieldColor(robot,point){
 return robot.surface?.rgb(point.x,point.z)??[255,255,255].map(v=>v*robot.reflectance(point.x,point.z)/100);
}
export function samplePixel(robot,pose,x,y){
 const hit=cast(robot,pose.origin,pose.origin.vadd(direction(pose,x,y).scale(4)));
 if(!hit)return null;
 const rgb=hit.body.userData?.spec?.color;
 if(hit.body===robot.ground||hit.body.userData?.surface)return {point:hit.hitPointWorld,rgb:fieldColor(robot,hit.hitPointWorld),surface:true};
 return {point:hit.hitPointWorld,rgb:rgb?rgbHex(rgb):[200,200,200],id:hit.body.userData?.spec?.id};
}
function visible(robot,pose,point,body){
 const hit=cast(robot,pose.origin,point);
 return !hit||hit.body===body||hit.hitPointWorld.distanceTo(point)<.006;
}
function floorPoint(robot,pose,x,y,terrain){
 const dir=direction(pose,x,y);
 if(terrain){
  const hit=cast(robot,pose.origin,pose.origin.vadd(dir.scale(3)));
  return hit&&(hit.body===robot.ground||hit.body.userData?.surface)?hit.hitPointWorld:null;
 }
 if(dir.y>=-1e-7)return null;
 const time=-pose.origin.y/dir.y;
 return time>0&&time<3?pose.origin.vadd(dir.scale(time)):null;
}

export function roadFrame(robot,pose,{color=null,inverse=false,rejectBranches=false}={}){
 const terrain=robot.obstacles.some(body=>body.userData?.surface);
 const wanted=color&&rgbLab(color);
 const matches=rgb=>wanted?labDistance(rgbLab(rgb),wanted)<30:inverse?luminance(rgb)>170:luminance(rgb)<105;
 const rows=[];
 let ambiguousRows=0;
 for(const y of [.28,.42,.55,.67,.78,.88]){
  const runs=[];
  let run=null;
  for(let index=0;index<=90;index++){
   const x=index/90,point=floorPoint(robot,pose,x,y,terrain);
   const track=point&&matches(fieldColor(robot,point));
   if(track){if(!run){run={first:x,last:x};runs.push(run);}run.last=x;}
   else run=null;
  }
  const narrow=runs.filter(r=>r.last-r.first<.40);
  if(rejectBranches){
   if(narrow.length!==runs.length)return [];
   // Detached start marks can share individual rows with the main line.
   if(runs.length>1){ambiguousRows++;continue;}
  }
  const candidates=narrow.map(r=>(r.first+r.last)/2).sort((a,b)=>Math.abs(a-.5)-Math.abs(b-.5));
  const x=candidates.find(column=>{
   const point=floorPoint(robot,pose,column,y,terrain);
   return point&&visible(robot,pose,point);
  });
  if(x!=null)rows.push([x,y]);
 }
 // A frame needs at least as much single-line evidence as competing marks.
 return ambiguousRows>rows.length?[]:rows;
}

export function lineChannels(robot,pose,parameter){
 const useWhite=parameter===1;
 return [.14,.32,.5,.68,.86].map(x=>{
  const s=samplePixel(robot,pose,x,.70);
  return s?.surface&&(useWhite?luminance(s.rgb)>160:luminance(s.rgb)<105)?0:1;
 });
}

function cardBounds(body,spec,pose){
 const [width,height,depth]=spec.size,flat=spec.vision.flat;
 const localNormal=new Vec3(0,flat?1:0,flat?0:1);
 const normal=body.quaternion.vmult(localNormal);
 const centre=body.pointToWorldFrame(localNormal.scale((flat?height:depth)/2+.0002));
 const toCamera=pose.origin.vsub(centre);
 if(normal.dot(toCamera)<.25*toCamera.length())return null;
 const points=[];
 for(const x of [-width/2,width/2])for(const v of [-1,1]){
  points.push(body.pointToWorldFrame(new Vec3(x,flat?height/2:v*height/2,flat?v*depth/2:depth/2)));
 }
 return {centre,points};
}

export function visibleTargets(robot,pose){
 const targets=[];
 for(const body of robot.obstacles){
  const s=body.userData?.spec;
  if(!s||!s.vision&&!['ball','can','cube'].includes(s.kind))continue;
  const card=s.vision&&cardBounds(body,s,pose);
  if(s.vision&&!card)continue;
  const centre=card?.centre||body.position,xy=project(pose,centre);
  if(!xy||!inFrame(xy)||!visible(robot,pose,centre,body))continue;
  const radius=s.radius||s.size?.[0]/2||.035,height=s.height||s.size?.[1]||radius*2;
  const points=card?.points||[
   centre.vadd(pose.right.scale(radius)),centre.vadd(pose.right.scale(-radius)),
   centre.vadd(pose.up.scale(height/2)),centre.vadd(pose.up.scale(-height/2))
  ];
  const projections=points.map(point=>project(pose,point)).filter(Boolean);
  const width=Math.max(...projections.map(p=>p[0]))-Math.min(...projections.map(p=>p[0]));
  const h=Math.max(...projections.map(p=>p[1]))-Math.min(...projections.map(p=>p[1]));
  if(width<.014||h<.014)continue;
  targets.push({x:xy[0],y:xy[1],width,height:h,kind:s.vision?.type||s.kind,
   value:s.vision?.value||s.kind,tagged:!!s.vision,key:s.id||s.kind,rgb:rgbHex(s.color||'#ffffff')});
 }
 const shapes=robot.surface?.data?.shapes||[];
 for(const shape of shapes){
  if(shape.kind!=='rectangle'&&shape.kind!=='ellipse'&&shape.kind!=='polygon')continue;
  if(!shape.fill)continue;
  const rgb=rgbHex(shape.fill);
  if(Math.max(...rgb)-Math.min(...rgb)<25)continue;
  const verts=shape.points;
  const xs=verts.map(p=>p[0]),zs=verts.map(p=>p[1]);
  const x=(Math.min(...xs)+Math.max(...xs))/2,z=(Math.min(...zs)+Math.max(...zs))/2;
  const at=(a,b)=>new Vec3(a,robot.surface.heightAt(a,b)+.001,b);
  const centre=at(x,z),xy=project(pose,centre);
  if(!xy||!inFrame(xy)||!visible(robot,pose,centre))continue;
  const bounds=verts.flatMap(p=>[at(Math.min(...xs),p[1]),at(Math.max(...xs),p[1])]).map(p=>project(pose,p)).filter(Boolean);
  const width=Math.max(...bounds.map(p=>p[0]))-Math.min(...bounds.map(p=>p[0]));
  const height=Math.max(...bounds.map(p=>p[1]))-Math.min(...bounds.map(p=>p[1]));
  if(width>=.014&&height>=.014)targets.push({x:xy[0],y:xy[1],width,height,rgb,kind:'paint',key:shape.id,value:'Цвет'});
 }
 return targets.sort((a,b)=>a.x-b.x);
}
