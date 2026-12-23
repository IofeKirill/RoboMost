import './blocks/vex-catalog.js';
import {tag,pick,modal,button} from './controls.js';
const aliases={"vex.sonar.distance": "vex.distance.distance", "vex.sonar.detected": "vex.distance.detected", "vex.sonar.distanceUnits": "vex.distance.distanceUnits", "vex.sonar.installed": "vex.distance.installed", "vex.color.brightness": "vex.optical.brightness", "vex.color.hue": "vex.optical.hue", "vex.color.detected": "vex.optical.detected", "vex.color.matches": "vex.optical.matches", "vex.color.led": "vex.optical.led", "vex.color.power": "vex.optical.power", "vex.color.objectDetected": "vex.optical.detectedEvent", "vex.color.installed": "vex.optical.installed", "vex.touchled.pressing": "vex.bumper.pressing", "vex.touchled.pressed": "vex.bumper.pressed", "vex.touchled.released": "vex.bumper.released", "vex.touchled.installed": "vex.bumper.installed", "vex.inertial.heading": "vex.gyro.heading", "vex.inertial.rotation": "vex.gyro.rotation", "vex.inertial.calibrating": "vex.gyro.calibrating", "vex.inertial.calibrate": "vex.gyro.calibrate", "vex.inertial.reset": "vex.gyro.resetHeading", "vex.inertial.setHeading": "vex.gyro.setHeading", "vex.inertial.setRotation": "vex.gyro.setRotation", "vex.inertial.resetRotation": "vex.gyro.resetRotation", "vex.inertial.changed": "vex.gyro.changed", "vex.inertial.installed": "vex.gyro.installed"},titles={"vex.distance.distance": "Измерить расстояние", "vex.distance.detected": "Объект обнаружен?", "vex.optical.brightness": "Измерить яркость", "vex.optical.hue": "Прочитать оттенок", "vex.optical.detected": "Объект рядом с датчиком?", "vex.optical.matches": "Датчик видит заданный цвет?", "vex.optical.led": "Подсветка датчика", "vex.optical.power": "Задать яркость подсветки датчика", "vex.optical.detectedEvent": "При обнаружении объекта", "vex.bumper.pressing": "Датчик нажат?", "vex.bumper.pressed": "При нажатии датчика", "vex.bumper.released": "При отпускании датчика", "vex.gyro.heading": "Прочитать курс", "vex.gyro.rotation": "Прочитать угол поворота", "vex.gyro.calibrating": "Датчик калибруется?", "vex.gyro.calibrate": "Калибровать датчик", "vex.gyro.resetHeading": "Обнулить курс", "vex.gyro.setHeading": "Задать курс", "vex.gyro.setRotation": "Задать угол поворота", "vex.gyro.resetRotation": "Обнулить угол поворота", "vex.gyro.changed": "При изменении курса"};
const catalog=globalThis.RoboMostVexData;
const sections={motorGroup:'Группы моторов',distance:'Расстояние',sonar:'Расстояние',optical:'Линия и цвет',color:'Линия и цвет',bumper:'Касание',touchled:'Касание',gyro:'Курс и наклон',inertial:'Курс и наклон',vision:'Vision',aivision:'AI Vision'};
const excluded=new Set('vex.motor.spinTo vex.drive.turnNow vex.inertial.setRotation vex.inertial.orientation vex.inertial.acceleration vex.inertial.gyroRate vex.optical.detected vex.color.detected vex.color.color vex.vision.snapshotConfigured'.split(' '));
function config(p){
 if(p.vexConfig)return p.vexConfig;
 const robot=p.scene?.robots?.[0]||{};
 const ports={};
 for(let i=1;i<=12;i++){
  const key=String.fromCharCode(i+64),s=robot.sensors?.find(s=>+s.port===i);
  if(robot.motorTypes?.[key]==='large'||[robot.leftPort,robot.rightPort].includes(key))ports[i]={kind:'motor',name:robot.motorNames?.[key]||'motor_'+i,reverse:robot.vexMotorReverse?.[i]??(key===robot.rightPort),group:+Object.keys(robot.vexMotorGroups||{}).find(k=>robot.vexMotorGroups[k].includes(i))||0};
  else if(s){let kind=s.vexDevice||s.kind||s.type;kind=({ultrasonic:'distance',touch:'bumper'})[kind]||kind;if(catalog.devices[kind])ports[i]={kind,name:s.name||kind+'_'+i}}
 }
 if(!Object.keys(ports).length)for(let i of [1,6])ports[i]={kind:'motor',name:'motor_'+i,reverse:i===6};
 return ports
}
function layout(p){
 let py=p.kind==='python',ports=config(p),all=[];
 const add=(kind,name,type,args='',n=0,deps=[])=>{const code=py?name+' = vex.'+type+'('+args+')':'vex::'+type+' '+name+(args?'('+args+')':'')+';';const d={kind,name,code,n,deps,type};all.push(d);return d};
 for(const [i,v] of Object.entries(ports)){
  if(!catalog.devices[v.kind])continue;
  const args=(py?'vex.Ports.PORT':'vex::PORT')+i+(v.kind==='motor'?', '+(py?(v.reverse?'True':'False'):String(!!v.reverse)):'');
  add(v.kind,v.name,catalog.devices[v.kind][py?1:0],args,+i)
 }
 add('controller','controller_1',py?'Controller':'controller');
 if(p.controller==='IQ2')add('inertial','inertial_1',py?'Inertial':'inertial');
 const motors=all.filter(d=>d.kind==='motor'),names=a=>a.map(x=>x.name).join(', ');
 for(let i=1;i<=4;i++){
  const m=motors.filter(d=>+ports[d.n].group===i);
  if(m.length>1)add('motorGroup','motor_group_'+i,py?'MotorGroup':'motor_group',names(m),i,m)
 }
 if(motors.length>=2){
  const pair=motors.slice(0,2),dims=py?', 200, 145.3966, 101.6, vex.MM, 1':', 200, 145.3966, 101.6, vex::mm, 1';
  add('drive','drive',py?'DriveTrain':'drivetrain',names(pair)+dims,0,pair);
  if(p.controller==='IQ2')add('smartdrive','smart_drive',py?'SmartDrive':'smartdrive',names(pair)+', inertial_1'+dims,0,[...pair,all.find(d=>d.kind==='inertial')])
 }
 return all
}
function folder(c,s,short){
 let op=c.id.split('.').pop();
 switch(c.device){
 case 'motor':return short?'':('spin stop spinFor spinTo stopping overTime done spinning timeout'.split(' ').includes(op)?'Вращение и остановка':'Скорость и положение');
 case 'drive':case 'smartdrive':return /speed|\.stop$/i.test(c.id)?'Скорость и остановка':'Прямая и поворот';
 case 'pneumatic':return /pump/i.test(op)?'Насос':'Цилиндры';
 case 'controller':return c.id.includes('.axis')?'Стики':'Кнопки'
 }
 if(c.category==='screen')return /sound|tone|note/i.test(c.id)?'Звук':'Экран';
 return s
}
function arg(a,py){
 let v=a.default;if(['Port','Symbol','Callback','MotorGroup'].includes(a.type))return String(v);
 let e=catalog.enums[a.type]?.find(x=>x[0]===v);
 if(e)return py?e[2]:a.type==='Color'?'colorType::'+v:v;
 if(py&&typeof v==='boolean')return v?'True':'False';
 return JSON.stringify(v)??a.name
}
export function iqTree(p,short){
 const items={},choices={},py=p.kind==='python',all=layout(p),iq2=p.controller==='IQ2',names=new Map(),seen=new Map();
 function append(key,row){(items[key]??=[]).push(row)}
 const groups=k=>catalog.categories.find(x=>x.id===k).name;
 function section(c){let d=c.device;return d==='motor'||d==='pneumatic'?groups(c.category):sections[d]?groups(c.category)+' / '+sections[d]:''}
 const commands=catalog.commands.filter(c=>c[p.kind]&&(!c.generation||+c.generation===(iq2?2:1)));
 for(const c of commands){
  let s=section(c);if(!s)continue;
  let m=names.get(s)||new Map();names.set(s,m);
  for(const d of all)if(c.device===d.kind)m.set(d.name,d)
 }
 for(const [s,m] of names){
  if(!m.size)continue;
  const select=pick([...m.values()].map(d=>[d.name,d.name+(d.n&&d.kind!=='motorGroup'?' · порт '+d.n:'')]),m.has(p.vexSelected?.[s])?p.vexSelected[s]:[...m.keys()][0]);select.ariaLabel=s;choices[s]=select
 }
 for(const c of commands){
  const d=c.device,s=section(c),selector=choices[s],target=all.find(x=>x.kind===d&&(!selector||x.name===selector.value));
  if(selector&&!target)continue;
  let basic=!!c.basic&&d!=='motorGroup'&&d!=='smartdrive'&&!excluded.has(c.id)&&!/(extend|retract)[12]$/.test(c.id)&&(!d||target||!(iq2?['color','sonar','gyro']:['optical','distance']).includes(d));
  if(short&&!basic)continue;
  const name=target?.name||({motorGroup:'motor_group_1',drive:'drive',smartdrive:'smart_drive'}[d])||d+'_'+(catalog.devices[d]?.[4]||1);
  const title=titles[aliases[c.id]||c.id]||c.title,id=aliases[c.id]||c.id,pattern=c[p.kind].replaceAll('@',name);
  const snippet=pattern.replace(/\$(\d+)/g,(_,i)=>arg(c.args[i],py))+(py?'':';');
  let call=pattern.split('(')[0],signature=/^(brain|Brain)\.|^wait$/.test(call)||call.startsWith(name+'.')?call+(pattern.includes('(')?'('+(c.args||[]).filter(a=>!['Port','MotorGroup'].includes(a.type)).map(a=>a.name).join(', ')+')':''):title;
  const path=[groups(c.category),folder(c,sections[d],short)].filter(Boolean).join(' / ');
  const row={id,title,signature,snippet,iq:true,target,unavailable:!!d&&!target,basic:!!basic,example:(target?target.code+'\n':'')+snippet,description:!target&&d?'Настрой устройство в разделе «Порты».':title,path};
  if(!seen.has(id)||basic&&!seen.get(id).basic)seen.set(id,row)
 }
 for(const r of seen.values())append(r.path,r);
 for(const [id,title,a,b] of [['if','Если','if True:\n    pass','if (1) {\n    // ...\n}'],['ifelse','Если — иначе','if True:\n    pass\nelse:\n    pass','if (1) {\n    // ...\n} else {\n    // ...\n}'],['while','Цикл с условием','while False:\n    pass','while (0) {\n    // ...\n}'],['for','Цикл со счётчиком','for i in range(10):\n    pass','for (int i = 0; i < 10; i++) {\n    // ...\n}']])append('Циклы и условия',{id:'control.'+id,title,signature:title,snippet:py?a:b,basic:true,iq:true});
 return {items,choices}
}
function generated(text,p){
 const py=p.kind==='python',tag=(py?'#':'//')+' RoboMost VEX devices ',start=tag+'begin',end=tag+'end';
 let from=text.indexOf(start),to=text.indexOf(end);
 if((from<0)!==(to<0)||from>to||text.lastIndexOf(start)!==from)throw Error('Проверь границы раздела устройств VEX IQ.');
 if(from>=0)text=text.slice(0,from)+text.slice(to+end.length).replace(/^\r?\n/,'');
 let decl=[],used=new Set();
 const emit=d=>{
  if(used.has(d.name))return;used.add(d.name);
  if(new RegExp(py?'^\\s*'+d.name+'\\s*=':'(?:^|\\s)(?:vex::)?'+d.type+'\\s+'+d.name+'\\b','m').test(text))return;
  for(let dep of d.deps)emit(dep);decl.push(d.code)
 };
 for(const d of layout(p))if(/^[a-zA-Z]\w*$/.test(d.name)&&new RegExp('\\b'+d.name+'\\b').test(text))emit(d);
 if(!py&&/\bBrain\./.test(text)&&!/\bbrain\s+Brain\b/.test(text))decl.unshift('vex::brain Brain;');
 if(py&&decl.length&&!/^import vex\b/m.test(text))decl.unshift('import vex');
 if(!decl.length)return text;
 let at=0;for(let m of text.matchAll(py?/^(?:from vex import .*|import vex.*|brain\s*=\s*Brain\(\))\s*$/gm:/^(?:#include.*|using namespace vex;)[ \t]*$/gm))at=m.index+m[0].length;
 return text.slice(0,at).trimEnd()+'\n'+[start,...decl,end].join('\n')+'\n'+text.slice(at).replace(/^\n/,'')
}
export function iqInsert(ed,p,r,configure){
 if(r.unavailable){configure();return}
 let text=ed.state.doc.toString(),{from,to}=ed.state.selection.main,py=p.kind==='python';
 if(from===to&&(from===0||!py&&from===text.length)){
  let i=py?text.length:text.search(/^[ \t]*return\s+0\s*;/m);from=to=i<0?from:i
 }
 let indent=text.slice(0,from).split('\n').pop().match(/^\s*/)[0],snippet=r.snippet.replaceAll('\n','\n'+indent);
 if(!py&&/^[ \t]*return\s+0\s*;/.test(text.slice(to)))snippet='    '+snippet+'\n';
 if(py&&from===text.length&&from&&text[from-1]!=='\n')snippet='\n'+snippet;
 const result=generated(text.slice(0,from)+snippet+'\uE001'+text.slice(to),p),anchor=result.indexOf('\uE001');
 ed.dispatch({changes:{from:0,to:text.length,insert:result.replace('\uE001','')},selection:{anchor},scrollIntoView:true,userEvent:'input'});ed.focus()
}
export function iqSetup(p,ed,onSave){
 const {box,save}=modal('VEX '+p.controller+' · Устройства и порты'),rows=[],ports=config(p);
 box.append(tag('p','Выбери устройства, задай имена и реверс. Для группы назначь двум или более моторам один номер.'));
 for(let i=1;i<=12;i++){
  const r=tag('div',null,'vport'),v=ports[i],k=pick([['','Нет устройства'],...catalog.hardware.filter(h=>catalog.devices[h.id]&&(h.generation!==2||p.controller==='IQ2')).map(h=>[h.id,h.title])],v?.kind||''),n=tag('input'),rev=tag('input'),g=pick([[0,'Без группы'],...[1,2,3,4].map(j=>[j,'Группа '+j])],v?.group||0);
  n.value=v?.name||'';n.placeholder='Имя';rev.type='checkbox';rev.checked=!!v?.reverse;
  const refresh=()=>{n.disabled=!k.value;rev.disabled=g.disabled=k.value!=='motor'};
  k.onchange=()=>{n.value=k.value?k.value+'_'+i:'';refresh()};refresh();
  const label=tag('label','Реверс');label.prepend(rev);r.append(tag('span',i),k,n,label,g);box.append(r);rows.push({i,k,n,rev,g})
 }
 save(()=>{
  let names=new Set(['Brain','brain','drive','smart_drive','controller_1','inertial_1','vex','main','motor','while','for','if','class','def','return','import','int','bool','void','float','True','False','None','motor_group_1','motor_group_2','motor_group_3','motor_group_4']),cfg={};
  for(let {i,k,n,rev,g} of rows)if(k.value){
   let name=n.value.trim();if(!/^[a-zA-Z]\w*$/.test(name)||names.has(name))throw Error('Порт '+i+' — укажи уникальное имя латиницей.');names.add(name);
   cfg[i]={kind:k.value,name,reverse:k.value==='motor'&&rev.checked,group:k.value==='motor'?+g.value:0}
  }
  let text=ed.state.doc.toString();
  text=text.replace(/\b[A-Za-z]\w*(?=\s*\.)/g,x=>{let i=Object.keys(ports).find(i=>ports[i].name===x);return i&&cfg[i]?.kind===ports[i].kind?cfg[i].name:x});
  const result=generated(text,{...p,vexConfig:cfg});
  p.vexConfig=cfg;p.vexSelected={};let robot=p.scene?.robots?.[0];
  if(robot){
   Object.assign(robot,{motorTypes:{},motorNames:{},vexMotorReverse:{},vexMotorGroups:{},sensors:[]});
   for(let [i,d] of Object.entries(cfg)){
    let key=String.fromCharCode(64+Number(i));if(d.kind==='motor'){
     robot.motorTypes[key]='large';robot.motorNames[key]=d.name;robot.vexMotorReverse[i]=d.reverse;
     if(d.group)(robot.vexMotorGroups[d.group]??=[]).push(+i)
    }else robot.sensors.push({port:+i,name:d.name,vexDevice:d.kind,type:catalog.hardware.find(h=>h.id===d.kind)?.sensor||d.kind})
   }
  }
  ed.dispatch({changes:{from:0,to:ed.state.doc.length,insert:result}});onSave()
 })
}
