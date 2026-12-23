import {b64,platform} from './projects.js';
import {tag,pick,modal,button} from './controls.js';
const $=i=>document.getElementById(i),clone=structuredClone;
const get=async name=>{const r=await fetch('fields/'+name);if(!r.ok)throw Error('Не удалось получить полигон.');return r.json()};
const listing=get('catalog.json'),template=get('coordinateGrid.json');
const shapes=new Set(['circle','line','curve','rect','ellipse','wall','curvedWall','can','ball','polygon','region','area']);
function library(){try{return JSON.parse(localStorage.getItem('rm.myFields')||'[]')}catch{return []}}
const color={line:'#171719',wall:'#878b9b',curvedWall:'#878b9b',curve:'#171719',rect:'#152330',ellipse:'#152330',region:'#218963',area:'#1689b6',can:'#be5249',ball:'#8abe38'};
export async function preset(id,controller,variant=0){
 const [grid,list]=await Promise.all([template,listing]);
 const entry=list.find(a=>a.id===id),file=entry?.variants[variant]||entry?.file;
 const field=id?.startsWith('mine-')?library().find(a=>a.id===id):file&&id!=='coordinateGrid'?await get(file):clone(grid);
 if(!field)throw Error('Полигон не найден.');
 if(id==='empty'){field.id='empty';field.items=[];field.title='Пустое поле';field.width=4000;field.height=2400;Object.assign(field.robots[0],{x:700,y:1200})}
 if(id?.startsWith('mine-')&&field.robots[0].controller===controller)return field;
 const zm=platform(controller)==='zmrobo';
 field.variant=variant;field.robots=field.robots.map(({x,y,angle},i)=>{
  const robot={...clone(grid.robots[0]),id:i,x,y,angle,controller,name:controller+' · Робот '+(i+1),platform:platform(controller),chassis:zm?(controller==='M6'?'m6':'e6-standard'):({NXT:'nxt-standard',SPIKE:'spike-standard',IQ1:'vex-sprint',IQ2:'vex-sprint',UNO:'arduino-uno'}[controller]||'standard')};
  if(zm){robot.rightPort='C';robot.reverseLeft=controller==='M6';robot.sensors.forEach((s,i)=>{s.controller=controller;if(controller==='M6')s.port=i+1});if(controller==='M6')robot.cells={'1':32,'2':32}}
  else{robot.leftPort='B';robot.rightPort='C';robot.sensors=[]}
  if(platform(controller)==='vex')Object.assign(robot,{bodyLength:177.49,bodyWidth:179.45,bodyOffsetX:0,track:145.3966,wheelDiameter:63.662,leftPort:'A',rightPort:'F',motorTypes:{A:'large',F:'large'}});
  if(controller==='E6'&&['ringBeginner','ringMacro'].includes(id))robot.bodySize=170;
  if(controller==='E6'&&field.courseRules?.car){robot.car=true;robot.bodySize=392}
  return robot
 });return field
}
const prop=a=>a.type==='can'||a.type==='ball',wall=a=>a.type==='wall'||a.type==='curvedWall';
function points(a){
 if(a.points?.length)return a.points;
 if(a.type==='ellipse')return [[a.x-a.width/2,a.y-a.height/2],[a.x+a.width/2,a.y+a.height/2]];
 if(a.radius)return [[a.x-a.radius,a.y-a.radius],[a.x+a.radius,a.y+a.radius]];
 return [[a.x,a.y],[a.x2??a.x+(a.width||0),a.y2??a.y+(a.height||0)]]
}
function path(a){
 const p=new Path2D(),pts=points(a);
 if(a.type==='circle')p.ellipse(a.x+a.width/2,a.y+a.height/2,Math.abs(a.width/2),Math.abs(a.height/2),0,0,Math.PI*2);
 else if(a.type==='ellipse')p.ellipse(a.x,a.y,Math.abs(a.width/2),Math.abs(a.height/2),0,0,Math.PI*2);
 else if(a.type==='rect'||a.type==='region')p.rect(a.x,a.y,a.width,a.height);
 else if(prop(a)||a.type==='area')p.arc(a.x,a.y,a.radius||34,0,Math.PI*2);
 else{p.moveTo(...pts[0]);if(['curve','curvedWall'].includes(a.type)&&pts.length===4)p.bezierCurveTo(...pts.slice(1).flat());else for(const v of pts.slice(1))p.lineTo(...v);if(a.type==='polygon')p.closePath()}
 return p
}
function draw(c,a,selected=false){
 if(!shapes.has(a.type))return;
 c.save();const p=path(a);
 c.lineCap=a.lineCap||'round';c.lineJoin='round';c.lineWidth=a.strokeWidth??12;c.strokeStyle=a.stroke||a.color||color[a.type]||'#171719';
 if(['area','region'].includes(a.type))c.setLineDash([25,15]);
 if(prop(a)){const r=a.radius||34,g=c.createRadialGradient(a.x-r/3,a.y-r/3,1,a.x,a.y,r);g.addColorStop(0,'white');g.addColorStop(.68,a.color||color[a.type]);g.addColorStop(1,'#57565c');c.fillStyle=g;c.fill(p);c.lineWidth=2}
 else if(a.fill&&a.fill!=='none'&&a.type!=='curve'){c.fillStyle=a.fill;c.fill(p)}
 if(a.strokeWidth!==0)c.stroke(p);
 if(selected){c.strokeStyle='#08ad89';c.setLineDash([22,14]);c.lineWidth=8;c.stroke(p)}
 c.restore()
}
const span=(list,k,max)=>{let a=Math.min(...list.map(x=>x[k])),b=Math.max(...list.map(x=>x[k]));if(!isFinite(a+b))return [0,max];const m=Math.max(160,(b-a)*(k ? .17 : .19));return [Math.max(0,a-m),Math.min(max,b+m)]};
function fit(f){
 if(!f.items.length||f.id==='coordinateGrid'||f.webBackground||f.whole)return [0,0,f.width,f.height];
 const points2=f.items.filter(a=>a.type!=='zone'||a.visible).flatMap(points).concat(f.robots.map(r=>[r.x,r.y]));
 let [x,r]=span(points2,0,f.width),[y,b]=span(points2,1,f.height);
 return r>x&&b>y?[x,y,r-x,b-y]:[0,0,f.width,f.height]
}
function wallSegments(item){
 let p=points(item);
 if(p.length===4&&item.type==='curvedWall'){
  const controls=p;p=Array.from({length:17},(_,i)=>[0,1].map(k=>{const t=i/16,u=1-t;return u**3*controls[0][k]+3*u*u*t*controls[1][k]+3*u*t*t*controls[2][k]+t**3*controls[3][k]}))
 }
 return p.slice(1).map((b,i)=>[...p[i],...b,Math.max(10,item.strokeWidth||18)].map(n=>n/10))
}
function numeric(label,value,min,max,step='any'){
 const input=tag('input');Object.assign(input,{type:'number',value,min,max,step});input.ariaLabel=label;return input
}
function check(value){const a=tag('input');a.type='checkbox';a.checked=!!value;return a}
function settings(title,rows,apply){
 const {box,save}=modal(title);for(const [name,input] of rows){const l=tag('label',name,'setting2');l.append(input);box.append(l)}
 save(()=>{for(const [,el]of rows)if(el.type==='number'&&(!el.value||!el.checkValidity()))throw Error('Проверь значение поля «'+el.ariaLabel+'».');apply(...rows.map(([,e])=>e.type==='checkbox'?e.checked:e.type==='number'?+e.value:e.value))})
}
export function fieldEditor(changed){
 const canvas=$('canvas'),ctx=canvas.getContext('2d'),img=new Image,base=document.createElement('canvas'),toolNames={select:'Выбор',wall:'Стена',curvedWall:'Кривая стена',line:'Линия',curve:'Кривая',rect:'Прямоуг.',ellipse:'Эллипс',can:'Банка',ball:'Мяч',region:'Регион',area:'Область',start:'Старт'};
 const busy=()=>!$('stop').disabled,small=()=>document.body.classList.contains('compact'),back=[],ahead=[];
 let data,robot,latest,box,scale,bg,selected=null,tool='select',drag,preview,rows=[],samples=[],frame=0;
 listing.then(l=>{rows=l;catalog()});
 function catalog(){
  const showTasks=$('courseMode').value==='tasks',select=$('field');select.replaceChildren();
  for(const a of rows)if(showTasks||!a.taskOnly)select.add(new Option(a.title,a.id));
  for(const a of library())select.add(new Option('Мои · '+a.title,a.id));
  select.add(new Option('Пустое поле','empty'));
  select.value=data?.field||'wide';
  if(select.selectedIndex<0&&data){if(rows.some(a=>a.id===data.field))select.value='wide';else select.add(new Option(data.scene.title||'Поле проекта',data.field,true,true))}
  $('variant').disabled=!(rows.find(r=>r.id===select.value)?.variants?.length>1);
 }
 function ports(key,n,v){const el=$(key);el.replaceChildren();for(let i=1;i<=n;i++)el.add(new Option((['left','right'].includes(key)?'M':'P')+i,i));el.value=String(v)}
 function init(p,restore=false,viewport=null){
  const fresh=p!==data;if(fresh||!restore){back.length=ahead.length=0;selected=null;chooseTool('select')}
  data=p;const f=data.scene;f.items??=[];
  if(!f.robots?.length||!(f.width>0&&f.width<=30000&&f.height>0&&f.height<=30000))throw Error('Размер поля вне диапазона браузерной версии.');
  robot=f.robots.find(r=>r.id===(p.selected2D??p.original?.project.activeRobot))||f.robots[0];latest=null;samples=[];
  p.selected2D=robot.id;
  $('courseMode').value=f.training?'training':'tasks';$('fieldRate').value=String(f.rate||1);catalog();
  $('robot2').replaceChildren(...f.robots.map((r,i)=>new Option(r.name||'Робот '+(i+1),i)));$('robot2').value=f.robots.indexOf(robot);
  $('remove2').disabled=f.robots.length<=1;$('add2').disabled=f.robots.length>=8;
  $('robotName').textContent=p.controller+' · 2D';
  $('taskTitle').textContent=f.title||'Полигон';$('taskDetail').textContent=f.description||f.task?.description||'Свободное поле без задания.';
  $('fieldInfo').textContent=f.width+' × '+f.height+' мм'+(f.variant?' · Вариант '+(f.variant+1):'')+(f.robots.length>1?' · Запускается выбранный робот.':'');
  if(f.courseRules?.car&&!robot.car)$('fieldInfo').textContent+=' · Для зачёта нужен автомобиль E6. В тренировке доступна обычная модель.';
  if(robot.car)$('fieldInfo').textContent+=' · Автомобиль. Левый порт управляет рулём, правый — приводом.';
  if(['twins','relay'].includes(f.id))$('taskDetail').textContent='В браузере доступна тренировка с выбранным роботом. Для одновременного запуска двух программ в 2D открой проект в приложении.\n\n'+$('taskDetail').textContent;
  $('portIssue').textContent='';$('taskResult').textContent='';
  const count=p.controller==='E7'?8:4,port=v=>typeof v==='string'&&/^[A-H]$/.test(v)?v.charCodeAt(0)-64:Number(v);
  ports('left',count,port(robot.leftPort)||1);ports('right',count,port(robot.rightPort)||2);
  const lights=robot.sensors?.filter(s=>s.type==='light')||[],n=p.controller==='M6'?5:8;
  ports('lightL',n,lights[0]?.port||(n===5?1:5));ports('lightR',n,lights[1]?.port||(n===5?2:6));ports('sonar',n,robot.sensors?.find(s=>s.type==='sonar')?.port||(n===5?3:7));
  $('cells').value=JSON.stringify(robot.cells||{});
  img.onload=()=>paint(latest);img.src='art/zm_robot_'+(robot.car&&p.controller==='E6'?'car':{M6:'m6',E7:'e7'}[p.controller]||'e6_standard')+'.png';
  bg=null;if(/^data:image\/(?:jpeg|png|webp);base64,/.test(f.webBackground||'')){bg=new Image;bg.onload=()=>render();bg.src=f.webBackground}
  box=viewport||fit(f);render();if(fresh)tab('config2')
 }
 function floor(c,f,screen){
  c.fillStyle='#fff';c.fillRect(0,0,f.width,f.height);
  if(bg?.naturalWidth)c.drawImage(bg,0,0,f.width,f.height);
  if(screen&&f.grid!==false){c.strokeStyle='#6073861b';c.lineWidth=2;c.beginPath();for(let x=0;x<=f.width;x+=100){c.moveTo(x,0);c.lineTo(x,f.height)}for(let y=0;y<=f.height;y+=100){c.moveTo(0,y);c.lineTo(f.width,y)}c.stroke()}
  for(const a of f.items)if(!prop(a)&&(screen||!a.guide&&!wall(a)&&!['area','region'].includes(a.type)))draw(c,a,screen&&selected===a)
  if(screen&&f.id==='coordinateGrid'){c.fillStyle='#175888';c.font='bold 64px Segoe UI,sans-serif';c.textAlign='center';c.textBaseline='middle';for(let i=0;i<9;i++)for(let edge of [63,f.width-63]){let n=300+i*360;c.fillText(i,n,edge);c.fillText(i,edge,n)}}
 }
 function render(){
  const f=data.scene,[x,y,w,h]=box;scale=2120/Math.max(w,h);
  canvas.width=base.width=Math.ceil(w*scale);canvas.height=base.height=Math.ceil(h*scale);
  const c=base.getContext('2d');c.scale(scale,scale);c.translate(-x,-y);floor(c,f,true);
  $('fieldLock').textContent=f.unlocked?'Поле разблокировано':'Поле заблокировано';
  $('undo2').disabled=!back.length;$('redo2').disabled=!ahead.length;$('del2').disabled=!selected||!f.unlocked;
  paint(null);measure()
 }
 function measure(){
  if(!data)return;
  const r=canvas.getBoundingClientRect(),width=Math.min(r.width/box[2],r.height/box[3])*200;
  $('ruler').style.width=width+'px'
 }
 new ResizeObserver(measure).observe(canvas);

 function paint(s){
  if(!data)return;const f=data.scene;latest=s;ctx.drawImage(base,0,0);ctx.save();ctx.scale(scale,scale);ctx.translate(-box[0],-box[1]);
  f.items.filter(prop).forEach((a,i)=>{const v=s?.props?.[i];draw(ctx,v?{...a,x:v[0]*10,y:v[1]*10}:a,a===selected)});
  if(preview)draw(ctx,preview,true);
  for(const r of f.robots){
   let active=r===robot,t=active?s:null;ctx.save();ctx.translate(t?t.x*10:r.x,t?t.y*10:r.y);ctx.rotate(t?t.heading:r.angle*Math.PI/180);
   const length=r.bodySize||180;
   if(img.naturalWidth){ctx.save();const car=robot.car&&data.controller==='E6',height=car?length*1080/1920:length;ctx.rotate(car?Math.PI:data.controller==='E7'?0:data.controller==='M6'?Math.PI/2:-Math.PI/2);ctx.drawImage(img,-length/2,-height/2,length,height);ctx.restore()}
   ctx.fillStyle=active?'#098c70':'#888';ctx.beginPath();ctx.moveTo(length/2+36,0);ctx.lineTo(length/2,24);ctx.lineTo(length/2,-24);ctx.fill();
   if(f.robots.length>1){ctx.fillStyle=active?'#00775e':'#656574';ctx.font='bold 70px sans-serif';ctx.fillText(f.robots.indexOf(r)+1,-20,-length/2-18)}
   ctx.restore()
  }ctx.restore();
  $('fieldTime').textContent='Время модели · '+(s?.time||0).toFixed(2)+' с';
  $('score2').textContent=s?(s.task?.reason||(s.task?'Баллы · '+(s.task.score||0):'Тренировка')):'Готов к запуску';
  $('taskResult').textContent=Object.entries(s?.task?.variables||{}).map(([k,v])=>k+'   '+v).join('\n')+(s?.task?.reason?'\n'+s.task.reason:'');
  $('telemetry').textContent=s?'Время   '+Math.round(s.time*1000)+' мс\nМоторы  '+s.motors.map(Math.round).join('  ')+'\nЭнкодеры '+s.encoders.join('  ')+'\n'+Object.entries(s.sensors).map(([k,v])=>'P'+k+'   '+v).join('\n'):'Старт  '+Math.round(robot.x)+' × '+Math.round(robot.y)+' мм';
  if(s){samples.push(['lightL','lightR'].map(k=>Number(s.sensors?.[$(k).value])||0));if(samples.length>250)samples.shift();if(!$('meters2').hidden)plot()}
 }
 function plot(){
  const c=$('plot2').getContext('2d');c.clearRect(0,0,520,270);
  c.strokeStyle='#8885';c.lineWidth=1;for(let i=10;i<265;i+=50)c.strokeRect(10,i,500,50);
  ['#51baa8','#e3a243'].forEach((clr,j)=>{c.strokeStyle=clr;c.beginPath();c.lineWidth=3;samples.forEach((v,i)=>c.lineTo(10+i*2,260-2.5*v[j]));c.stroke()})
 }
 function collect(){
  const [l,r,a,b,c]=['left','right','lightL','lightR','sonar'].map(id=>Number($(id).value));
  if(!l||!r||l===r||!a||!b||!c||new Set([a,b,c]).size<3)throw Error('Укажи разные порты для моторов и датчиков.');
  const cells=JSON.parse($('cells').value||'{}');
  if(!cells||Array.isArray(cells)||typeof cells!=='object'||Object.entries(cells).some(([k,v])=>!/^\d+$/.test(k)||+k<1||+k>156||!Number.isFinite(v)||Math.abs(v)>1e9))throw Error('Проверь ячейки памяти.');
  return {l,r,a,b,c,cells}
 }
 function update(){
  const {l,r,a,b,c,cells}=collect();
  Object.assign(robot,{leftPort:String.fromCharCode(64+l),rightPort:String.fromCharCode(64+r),cells});
  const lights=(robot.sensors||[]).filter(s=>s.type==='light');
  if(lights[0])lights[0].port=a;if(lights[1])lights[1].port=b;const sonar=robot.sensors?.find(s=>s.type==='sonar');if(sonar)sonar.port=c;
  $('portIssue').textContent=''
 }
 function scene(){
  const {l,r,a,b,c,cells}=collect();samples=[];plot();
  const f=data.scene,buf=document.createElement('canvas'),w=buf.width=Math.ceil(f.width/10),h=buf.height=Math.ceil(f.height/10),context=buf.getContext('2d');
  context.scale(.1,.1);floor(context,f,false);const pixels=context.getImageData(0,0,w,h).data,rgb=new Uint8Array(w*h*3);
  for(let i=0,j=0;i<pixels.length;i+=4){rgb[j++]=pixels[i];rgb[j++]=pixels[i+1];rgb[j++]=pixels[i+2]}
  const list=f.items.filter(prop),sensors={},defaults={light:[9.7,-1.1],sonar:[10,0]};
  for(const s of robot.sensors||[])if(['light','sonar','color','laser','touch','ir','gyro','line','eye','led'].includes(s.type)){
   const v=defaults[s.type]||[0,0];sensors[s.port]=[s.type,s.x==null?v[0]:s.x/10,s.y==null?v[1]:s.y/10,s.angle||0,s.heightModules||1,s.direction==='forward'?'forward':'down']
  }
  sensors[a]??=['light',9.7,-1.1,0];sensors[b]??=['light',9.7,1.1,0];sensors[c]??=['sonar',10,0,0];
  const course=f.courseRules;
  return {id:'robot1',bounds:[0,0,w,h],raster:[0,0,w,h],model:robot.car&&data.controller==='E6'?'Car':data.controller,bodySize:(robot.bodySize||180)/10,wheelDiameter:robot.wheelDiameter||56,wheels:[l,r],start:[robot.x/10,robot.y/10,robot.angle||0],sensors,cells,walls:[],floor:b64(rgb),motorType:robot.motorType||'standard',reversed:[!!robot.reverseLeft,!!robot.reverseRight],
   props:list.map(o=>[o.x/10,o.y/10,o.type]),propIds:list.map((o,i)=>o.id||'p'+i),propSettings:Object.fromEntries(list.filter(o=>o.ballType||course?.travelVersion==='4.2'&&o.role).map(o=>[o.id,o.ballType?{ballType:o.ballType}:{role:o.role,color:o.color,...(o.motion?{motion:o.motion}:{})}])),
   regions:f.items.filter(a=>a.type==='zone').map(a=>({id:a.id,name:a.name,rect:[a.x,a.y,a.width,a.height].map(n=>n/10),kind:a.kind||'rectangle',color:a.color,visible:!!a.visible})),
   segments:f.items.filter(wall).flatMap(wallSegments),realistic:!!f.realistic,wear:robot.wear??f.wear??0,wheelDirt:robot.wheelDirt,
   task:course&&!f.training&&!['twins','relay'].includes(course.type)?{kind:'course',course}:null}
 }
 function tab(id){for(const b of $('tabs2').children){const on=b.dataset.pane===id;b.classList.toggle('active',on);$(b.dataset.pane).hidden=!on}if(id==='meters2')plot()}
 for(const b of $('tabs2').children)b.onclick=()=>tab(b.dataset.pane);
 new MutationObserver(()=>$('out2').textContent=$('console').textContent).observe($('console'),{childList:true,subtree:true,characterData:true});
 $('clear2').onclick=()=>$('console').textContent=$('last').textContent='';
 $('chart2').onclick=()=>{tab('meters2');if(small())document.querySelector('[data-panel=field]')?.click()};
 $('run2').onclick=()=>$('run').click();$('stop2').onclick=()=>$('stop').click();$('ports2').onclick=()=>$('ports').click();
 $('assign2').onclick=()=>{
  const {dlg,box}=modal('Программа робота');
  for(const [key,text]of [['edit','Открыть в редакторе'],['new','Создать программу…'],['open','Открыть программу…']])box.append(button(text,()=>{dlg.close();window.dispatchEvent(new CustomEvent('rmProgram2D',{detail:key}))}))
 };
 $('reset').onclick=()=>{if(busy())$('stop').click();samples=[];plot();paint(null)};
 $('fit2').onclick=()=>{box=fit(data.scene);render();window.dispatchEvent(new Event('rmFit'))};
 function snapshot(){return {f:clone(data.scene),r:robot.id,sel:data.scene.items.indexOf(selected),viewport:box.slice()}}
 function record(){back.push(snapshot());if(back.length>45)back.shift();ahead.length=0;changed()}
 function undo(reverse){
  const [from,to]=reverse?[back,ahead]:[ahead,back];if(busy()||!from.length)return;
  to.push(snapshot());const last=from.pop();data.scene=last.f;data.selected2D=last.r;selected=last.f.items[last.sel]||null;init(data,true,last.viewport);changed()
 }
 $('undo2').onclick=()=>undo(true);$('redo2').onclick=()=>undo(false);window.addEventListener('rmFieldUndo',e=>undo(e.detail));
 $('robot2').onchange=()=>{if(!busy()){data.selected2D=data.scene.robots[+$('robot2').value].id;init(data,true);changed()}};
 $('add2').onclick=()=>{if(busy())return;record();const f=data.scene,r=clone(robot);r.id=1+Math.max(0,...f.robots.map(a=>+a.id||0));r.name=data.controller+' · Робот '+(r.id+1);r.x=Math.max(150,Math.min(f.width-150,r.x+(r.x>f.width/2?-310:310)));data.selected2D=r.id;f.robots.push(r);init(data,true)};
 $('remove2').onclick=()=>{const f=data.scene;if(!busy()&&f.robots.length>1){record();f.robots.splice(f.robots.indexOf(robot),1);data.selected2D=f.robots[0].id;init(data,true)}};
 for(const id of ['left','right','lightL','lightR','sonar','cells'])$(id).onchange=()=>{try{collect();record();update();render()}catch(e){$('portIssue').textContent=e.message}};
 $('position2').onclick=()=>{if(busy())return;const f=data.scene;settings('Старт робота',[['X, мм',numeric('X',robot.x,0,f.width)],['Y, мм',numeric('Y',robot.y,0,f.height)],['Угол, °',numeric('Угол',robot.angle||0,-360,360)]],(x,y,angle)=>{record();Object.assign(robot,{x,y,angle});box=fit(f);render()})};
 $('model2').onclick=()=>{
  if(busy())return;const r=robot,d=r.wheelDirt||{},inputs=[['Название',Object.assign(tag('input'),{value:r.name||data.controller,maxLength:64})],['Моторы',pick([['standard','Обычные'],['sport','Спортивные'],['be-3582','BE-3582']],r.motorType||'standard')],['Реверс слева',check(r.reverseLeft)],['Реверс справа',check(r.reverseRight)],['Диаметр колёс, мм',numeric('Колёса',r.wheelDiameter||56,20,200)],['Размер робота, мм',numeric('Размер',r.bodySize||180,100,700)],['Износ, %',numeric('Износ',r.wear||0,0,100)],['Загрязнение колёс',check(d.enabled)],['Скорость загрязнения, %',numeric('Загрязнение',d.rate??50,0,100)]];
  if(data.controller==='E6')inputs.push(['Автомобиль с рулём',check(r.car)]);
  for(const s of r.sensors||[])for(const [k,l]of [['x','Вперёд, мм'],['y','Вправо, мм'],['angle','Угол, °']])inputs.push(['P'+s.port+' · '+l,numeric(l,s[k]||0,k==='angle'?-360:-1000,k==='angle'?360:1000)]);
  settings('Конструкция · '+data.controller,inputs,(name,motorType,reverseLeft,reverseRight,wheelDiameter,bodySize,wear,enabled,rate,...coords)=>{
   record();if(data.controller==='E6'){const car=coords.shift();if(car!==!!r.car)bodySize=car?392:180;r.car=car}Object.assign(r,{name,motorType,reverseLeft,reverseRight,wheelDiameter,bodySize,wear,wheelDirt:{enabled,rate}});for(const s of r.sensors||[])Object.assign(s,{x:coords.shift(),y:coords.shift(),angle:coords.shift()});init(data,true)
  })
 };
 $('fieldOptions').onclick=()=>{
  if(busy())return;const f=data.scene;
  settings('Настройки 2D',[['Реалистичность',check(f.realistic)],['Показать сетку',check(f.grid!==false)],['Показать всё поле',check(f.whole)],['Заблокировать поле',check(!f.unlocked)],['Закрепить объекты',check(f.fixed)],['Привязка, мм',numeric('Привязка',f.snap||0,0,100,1)],['Толщина линий, мм',numeric('Толщина',f.pen||25,1,160)]],(realistic,grid,whole,locked,fixed,snap,pen)=>{record();Object.assign(f,{realistic,grid,whole,unlocked:!locked,fixed,snap,pen});box=fit(f);render()})
 };
 $('fieldLock').onclick=()=>{if(!busy()){data.scene.unlocked=!data.scene.unlocked;chooseTool('select');render();changed()}};
 $('courseMode').onchange=()=>{data.scene.training=$('courseMode').value==='training';catalog();if(data.field!==$('field').value)$('field').onchange();changed()};
 $('fieldRate').onchange=()=>{data.scene.rate=+$('fieldRate').value;changed()};
 function load(id,variant=0){$('field').value=id;$('field').dispatchEvent(new CustomEvent('change',{detail:{variant}}))}
 $('variant').onclick=()=>{const id=$('field').value,n=rows.find(a=>a.id===id)?.variants.length||1;load(id,((data.scene.variant||0)+1)%n)};
 $('blankField').onclick=()=>load('empty');$('loadCourse').onclick=()=>load($('field').value,data.scene.variant||0);
 $('keepField').onclick=()=>{
  if(busy())return;const title=Object.assign(tag('input'),{value:data.scene.title||'Мой полигон',maxLength:90});
  settings('В мои полигоны',[['Название',title]],name=>{
   if(!name.trim())throw Error('Введи название.');
   const list=library(),id='mine-'+crypto.randomUUID();list.push({...data.scene,id,title:name.trim()});
   try{localStorage.setItem('rm.myFields',JSON.stringify(list))}catch{throw Error('Недостаточно места в браузере. Скачай проект целиком.')}catalog()
  })
 };
 $('myCourses').onclick=()=>{
  const {dlg,box}=modal('Мои полигоны'),list=library();
  if(!list.length)box.append(tag('p','Сохрани поле кнопкой «В мои полигоны».'));
  for(const f of list){
   const row=tag('section',null,'row');row.append(button(f.title,()=>{dlg.close();load(f.id)}),button('Удалить',()=>{if(confirm('Удалить полигон «'+f.title+'»?')){localStorage.setItem('rm.myFields',JSON.stringify(library().filter(a=>a.id!==f.id)));row.remove();catalog()}}));box.append(row)
  }
 };
 $('background2').onclick=()=>{
  if(busy())return;const {dlg,box:content,save}=modal('Фон полигона'),input=tag('input');input.type='file';input.accept='image/png,image/jpeg,image/webp';content.append(input,button('Белый фон',()=>{record();delete data.scene.webBackground;bg=null;render();dlg.close()}));
  save(async()=>{
   const f=input.files[0];if(!f||f.size>8000000)throw Error('Выбери изображение до 8 МБ.');
   const img=await createImageBitmap(f),b=tag('canvas'),ratio=Math.min(1,1800/img.width,1800/img.height);b.width=img.width*ratio;b.height=img.height*ratio;b.getContext('2d').drawImage(img,0,0,b.width,b.height);img.close();
   record();data.scene.webBackground=b.toDataURL('image/jpeg',.9);init(data,true)
  })
 };

 const icons=['M5 3l14 10-7 1-3 6Z','M4 20L20 4','M4 20C3 3 21 21 20 4','M3 21L21 3','M2 21C20 20 3 3 22 3','M3 5H21V19H3Z','M2 12a10 7 0 1 1 20 0a10 7 0 1 1 -20 0','M5 6V18Q12 23 19 18V6Q12 0 5 6Q12 11 19 6','M3 12a9 9 0 1 1 18 0a9 9 0 1 1 -18 0','M3 4H21V20H3Z','M3 12a9 8 0 1 1 18 0a9 8 0 1 1 -18 0','M5 21V3L20 9L5 14'];
 for(const [i,[k,name]]of Object.entries(toolNames).entries()){
  const b=button(name,()=>{chooseTool(k);if(small())document.querySelector('#mobileDock [data-panel=""]')?.click()});b.dataset.tool=k;
  b.insertAdjacentHTML('afterbegin','<svg viewBox="0 0 24 24" fill="none" stroke="'+(['#becddf','#e3b17d','#e3b17d','#b3ccda','#b3ccda','#b3ccda','#b3ccda','#e38888','#badc67','#71d2ae','#71d2ae','#73d0bd'][i])+'" stroke-width="'+(i===1||i===2?5:2)+'" '+(i===9||i===10?'stroke-dasharray="4 2"':'')+'><path d="'+icons[i]+'"/></svg>');
  $('brushes').append(b)
 }
 function chooseTool(k){
  if(busy()&&data)return;tool=k;drag=preview=selected=null;
  for(const b of $('brushes').children)b.classList.toggle('active',b.dataset.tool===k);
  canvas.dataset.tool=k;
  if(data&&k!=='select'&&k!=='start'){data.scene.unlocked=true;$('fieldLock').textContent='Поле разблокировано'}
 }
 function point(e){
  const r=canvas.getBoundingClientRect(),s=Math.min(r.width/box[2],r.height/box[3]),snap=data.scene.snap||1;
  return [box[0]+box[2]/2+(e.clientX-r.left-r.width/2)/s,box[1]+box[3]/2+(e.clientY-r.top-r.height/2)/s].map(v=>Math.round(v/snap)*snap)
 }
 function inside([x,y]){return x>=box[0]&&y>=box[1]&&x<=box[0]+box[2]&&y<=box[1]+box[3]}
 function hit([x,y]){
  const f=data.scene;ctx.save();ctx.resetTransform();
  const item=[...f.items].reverse().find(a=>{
   if(!shapes.has(a.type)||(!f.unlocked||f.fixed)&&!prop(a)||f.fixed&&prop(a))return false;
   ctx.lineWidth=Math.max(a.strokeWidth||0,50);const p=path(a);return (prop(a)||a.fill&&a.fill!=='none'&&a.fill!=='#00000000')&&ctx.isPointInPath(p,x,y)||ctx.isPointInStroke(p,x,y)
  });ctx.restore();return item
 }
 function shape([x,y]){
  const [a,b]=drag.start,w=x-a,h=y-b;
  if(selected&&tool==='select'){
   const t=clone(selected);if(t.points)t.points=t.points.map(([i,j])=>[i+w,j+h]);for(const k of ['x','x2'])if(k in t)t[k]+=w;for(const k of ['y','y2'])if(k in t)t[k]+=h;return t
  }
  const q={id:drag.id,type:tool,strokeWidth:data.scene.pen||25,stroke:color[tool],color:color[tool],fill:'none'};
  if(prop(q))return {...q,x,y,radius:33};
  if(tool==='area')return {...q,x:a,y:b,radius:Math.hypot(w,h),strokeWidth:8,guide:true};
  if(tool==='ellipse')return {...q,x:a+w/2,y:b+h/2,width:Math.abs(w),height:Math.abs(h)};
  if(tool==='rect'||tool==='region')return {...q,x:Math.min(a,x),y:Math.min(b,y),width:Math.abs(w),height:Math.abs(h),guide:tool==='region'};
  if(tool==='wall')return {...q,x:a,y:b,x2:x,y2:y};
  if(tool==='curve'||tool==='curvedWall')return {...q,points:[[a,b],[a+w*.35,b-h*.35],[x+w*.15,y-h*.65],[x,y]]};
  return {...q,points:[[a,b],[x,y]]}
 }
 canvas.addEventListener('pointerdown',e=>{
  if(!e.isPrimary){preview=drag=null;paint(latest);return}
  if(busy()||e.button!==0||tool==='select'&&small()&&!data.scene.unlocked)return;
  const start=point(e);if(!inside(start))return;
  selected=tool==='select'?hit(start):null;
  if(!selected&&tool==='select'){
   const r=data.scene.robots.find(r=>Math.hypot(r.x-start[0],r.y-start[1])<110);
   if(r){data.selected2D=r.id;init(data,true)}else render();return
  }
  drag={start,pid:e.pointerId,id:crypto.randomUUID()};canvas.setPointerCapture(e.pointerId);e.stopPropagation();render()
 });
 canvas.addEventListener('pointermove',e=>{if(drag?.pid===e.pointerId&&inside(point(e))&&tool!=='start'){preview=shape(point(e));paint(null)}});
 canvas.addEventListener('pointercancel',()=>{drag=preview=null;paint(latest)});
 canvas.addEventListener('pointerup',e=>{
  if(drag?.pid!==e.pointerId)return;
  const q=point(e),f=data.scene;preview=null;
  if(!busy()&&inside(q)){
   const size=Math.hypot(q[0]-drag.start[0],q[1]-drag.start[1]);
   if(tool==='start'){record();[robot.x,robot.y]=q;chooseTool('select')}
   else if(size>7||['ball','can'].includes(tool)){
    const a=shape(q);record();
    if(tool==='select'&&selected)Object.assign(selected,a);else{f.items.push(a);selected=a}
   }
  }drag=null;render()
 });
 $('del2').onclick=()=>{const f=data.scene;if(!busy()&&selected&&f.unlocked&&f.items.includes(selected)){record();f.items.splice(f.items.indexOf(selected),1);selected=null;render()}};
 window.addEventListener('keydown',e=>{if($('two').hidden||document.querySelector('dialog[open]')||e.target.matches('input,textarea,select'))return;
  if(e.key==='Delete')$('del2').click();if(e.key==='Escape')chooseTool('select');
  if((e.ctrlKey||e.metaKey)&&['KeyZ','KeyY'].includes(e.code)){e.preventDefault();undo(e.code==='KeyZ'&&!e.shiftKey)}
 });
 new MutationObserver(()=>{
  const running=busy();
  for(const n of document.querySelectorAll('#two button:not(#stop2,#reset,#tabs2 button,#fit2,#chart2,#clear2),#two select')){if(running){if(!n.disabled){n.disabled=true;n.dataset.lock='1'}}else if(n.dataset.lock){n.disabled=false;delete n.dataset.lock}}
  $('stop2').disabled=!running
 }).observe($('stop'),{attributes:true,attributeFilter:['disabled']});
 return {init,paint,scene,update}
}

