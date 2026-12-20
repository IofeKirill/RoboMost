import {b64,platform} from './projects.js';
const $=id=>document.getElementById(id);
export async function preset(id,controller){
 const grid=await fetch('fields/coordinateGrid.json').then(r=>r.json());
 const field=['wide','narrow'].includes(id)?await fetch('fields/'+id+'.json').then(r=>r.json()):structuredClone(grid);
 if(id==='empty'){field.id='empty';field.items=[];field.title='Чистое поле'}
 const {x,y,angle}=field.robots[0];
 const zm=platform(controller)==='zmrobo';
 const robot={...grid.robots[0],x,y,angle,controller,name:controller,platform:platform(controller),chassis:zm?(controller==='M6'?'m6':'e6-standard'):({NXT:'nxt-standard',SPIKE:'spike-standard',IQ1:'vex-sprint',IQ2:'vex-sprint',UNO:'arduino-uno'}[controller]||'standard')};
 if(zm){
   robot.rightPort='C';robot.reverseLeft=controller==='M6';
   robot.sensors.forEach((s,i)=>{s.controller=controller;if(controller==='M6')s.port=i+1});
   if(controller==='M6')robot.cells={'1':32,'2':32};
  }
  if(!zm){robot.leftPort='B';robot.rightPort='C';robot.sensors=[]}
 if(platform(controller)==='vex')Object.assign(robot,{bodyLength:177.49,bodyWidth:179.45,bodyOffsetX:0,track:145.3966,wheelDiameter:63.662,leftPort:'A',rightPort:'F',motorTypes:{A:'large',F:'large'}});
 field.robots=[robot];delete field.task;return field;
}
const draw=(ctx,field,w,h)=>{
 ctx.fillStyle='white';ctx.fillRect(0,0,w,h);
 ctx.save();ctx.scale(w/field.width,h/field.height);
 for(const a of field.items||[]){
  if(a.guide||!['line','curve','rect','ellipse'].includes(a.type))continue;
  const points=a.points||[[a.x,a.y],[a.x2,a.y2]];
  if(!points.length)continue;
  ctx.lineWidth=a.strokeWidth||15;ctx.strokeStyle=a.stroke||a.color||'#111';ctx.lineCap=a.lineCap||'butt';ctx.beginPath();
  if(a.type==='line'||a.type==='curve'){
    ctx.moveTo(...points[0]);if(a.type==='curve'&&points.length===4)ctx.bezierCurveTo(...points.slice(1).flat());
    else for(const row of points.slice(1))ctx.lineTo(...row);
  }else if(a.type==='rect')ctx.rect(a.x,a.y,a.width,a.height);
  else ctx.ellipse(a.x,a.y,a.width/2,a.height/2,0,0,2*Math.PI);
  if(a.fill&&a.type!=='curve'){ctx.fillStyle=a.fill;ctx.fill()}
  if(a.strokeWidth!==0)ctx.stroke();
 }
 ctx.restore();
};
export function fieldEditor(changed){
 const canvas=$('canvas'),ctx=canvas.getContext('2d'),img=new Image,base=document.createElement('canvas');
 let data,robot,latest;
 function ports(key,n,v){const el=$(key);el.replaceChildren();for(let i=1;i<=n;i++)el.add(new Option((key==='left'||key==='right'?'M':'P')+i,i));el.value=String(v)}
 function init(p){
  data=p;const field=p.scene;
  if(!field||!field.robots?.length||!(field.width>0&&field.width<=30000&&field.height>0&&field.height<=30000))throw Error('Размер поля вне диапазона браузерной версии.');
  robot=field.robots.find(r=>r.id===p.original?.project.activeRobot)||field.robots[0];latest=null;
  const scale=1800/Math.max(field.width,field.height);
  canvas.width=base.width=Math.ceil(field.width*scale);canvas.height=base.height=Math.ceil(field.height*scale);
  const c=base.getContext('2d');draw(c,field,base.width,base.height);
  if(field.id==='coordinateGrid'){
   c.fillStyle='#175888';c.font='bold 34px Segoe UI, sans-serif';c.textAlign='center';c.textBaseline='middle';
   for(let i=0;i<9;i++){let x=(300+i*360)*scale;for(let edge of [31,base.width-31]){c.fillText(i,x,edge);c.fillText(i,edge,x)}}
  }
  $('robotName').textContent=p.controller+' · 2D';$('field').value=p.field;
  const count=p.controller==='E7'?8:4;
  const port=v=>typeof v==='string'&&/^[A-H]$/.test(v)?v.charCodeAt(0)-64:Number(v);
  ports('left',count,port(robot.leftPort)||1);ports('right',count,port(robot.rightPort)||2);
  const lights=robot.sensors?.filter(s=>s.type==='light')||[];
  const countS=p.controller==='M6'?5:8;
  ports('lightL',countS,lights[0]?.port||(countS===5?1:5));ports('lightR',countS,lights[1]?.port||(countS===5?2:6));ports('sonar',countS,robot.sensors?.find(s=>s.type==='sonar')?.port||(countS===5?3:7));
  $('cells').value=JSON.stringify(robot.cells||{});
  img.onload=()=>paint(latest);img.src='art/zm_robot_'+({M6:'m6',E7:'e7'}[p.controller]||'e6_standard')+'.png';paint(null);
 }
 function paint(state){
  if(!data)return;
  latest=state;ctx.drawImage(base,0,0);ctx.save();
  ctx.scale(canvas.width/data.scene.width,canvas.height/data.scene.height);
  ctx.translate(state?state.x*10:robot.x,state?state.y*10:robot.y);
  ctx.rotate(state?state.heading:robot.angle*Math.PI/180);
  if(img.complete&&img.naturalWidth){ctx.save();ctx.rotate(data.controller==='E7'?0:data.controller==='M6'?Math.PI/2:-Math.PI/2);ctx.drawImage(img,-90,-90,180,180);ctx.restore()}
  ctx.fillStyle='#008f72';ctx.beginPath();ctx.moveTo(117,0);ctx.lineTo(86,19);ctx.lineTo(86,-19);ctx.fill();ctx.restore();
  $('telemetry').textContent=state?'Время   '+Math.round(state.time*1000)+' мс\nМоторы  '+state.motors.map(Math.round).join('  ')+'\nЭнкодеры '+state.encoders.join('  ')+'\n'+Object.entries(state.sensors).map(([k,v])=>'P'+k+'   '+v).join('\n'):'Старт  '+Math.round(robot.x)+' × '+Math.round(robot.y)+' мм';
 }
 function collect(){
  const [l,r,a,b,c]=['left','right','lightL','lightR','sonar'].map(id=>Number($(id).value));
  if(!l||!r||l===r||new Set([a,b,c]).size<3)throw Error('Укажите разные порты для моторов и датчиков.');
  let cells;try{cells=JSON.parse($('cells').value);if(!cells||Array.isArray(cells)||typeof cells!=='object'||Object.entries(cells).some(([k,v])=>!/^\d+$/.test(k)||+k<1||+k>156||!Number.isFinite(v)))throw Error()}catch{throw Error('Память задаётся числами, например {"1":50,"5":32}')}
  return {l,r,a,b,c,cells};
 }
 function update(){
  const {l,r,a,b,c,cells}=collect();
  Object.assign(robot,{leftPort:String.fromCharCode(64+l),rightPort:String.fromCharCode(64+r),cells});
  const lights=robot.sensors.filter(s=>s.type==='light');
  if(lights[0])lights[0].port=a;if(lights[1])lights[1].port=b;const sonar=robot.sensors.find(s=>s.type==='sonar');if(sonar)sonar.port=c;
 }
 function scene(){
  const {l,r,a,b,c,cells}=collect();
  const field=data.scene,buf=document.createElement('canvas'),w=buf.width=Math.ceil(field.width/10),h=buf.height=Math.ceil(field.height/10),ctx=buf.getContext('2d');
  draw(ctx,field,w,h);const pixels=ctx.getImageData(0,0,w,h).data,rgb=new Uint8Array(w*h*3);
  for(let i=0,j=0;i<pixels.length;i+=4){rgb[j++]=pixels[i];rgb[j++]=pixels[i+1];rgb[j++]=pixels[i+2]}
  return {id:'robot1',bounds:[0,0,w,h],raster:[0,0,w,h],model:data.controller,bodySize:18,wheels:[l,r],start:[robot.x/10,robot.y/10,robot.angle||0],sensors:{[a]:['light',9.7,-1.1,0],[b]:['light',9.7,1.1,0],[c]:['sonar',10,0,0]},cells,walls:[],floor:b64(rgb),motorType:robot.motorType||'standard',reversed:[!!robot.reverseLeft,!!robot.reverseRight]};
 }
 canvas.onclick=e=>{
  if(!$('stop').disabled)return;
  let rect=canvas.getBoundingClientRect(),k=Math.min(rect.width/canvas.width,rect.height/canvas.height);
  const point=(v,off,len,n,max)=>Math.round(((v-off-len/2)/k/n+.5)*max);
  const x=point(e.clientX,rect.left,rect.width,canvas.width,data.scene.width),y=point(e.clientY,rect.top,rect.height,canvas.height,data.scene.height);
  if(Math.min(x,y,data.scene.width-x,data.scene.height-y)<120)return;
  robot.x=x;robot.y=y;paint(null);changed()
 };
 $('reset').onclick=()=>paint(null);
 for(let id of ['left','right','lightL','lightR','sonar','cells'])$(id).onchange=()=>{try{update()}catch{}changed()};
 return {init,paint,scene,update}
}
