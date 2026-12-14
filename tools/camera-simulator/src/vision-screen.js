import * as T from 'three';
import {cameraPose} from './vision-optics.js';
import {E7_MODES,LEGACY_MODES} from './vision.js';

const legacyMenu=Object.keys(LEGACY_MODES).map(Number);
const trainModes=[9,10,12,'color','face','detector','classifier'];
const voices={1025:'Forward',1027:'Backward',1029:'Turn left',1030:'Turn right',1031:'Stop running'};
function el(tag,parent,text){
 const node=document.createElement(tag);if(text!=null)node.textContent=text;
 parent.append(node);return node;
}
function button(parent,text,click){
 const b=el('button',parent,text);b.type='button';b.onclick=click;return b;
}

export function visionScreen({renderer,scene,getRobot,getHidden,onSave}){
 const dialog=el('dialog',document.body);
 dialog.className='vision-screen';
 dialog.setAttribute('aria-labelledby','visionTitle');
 const header=el('header',dialog),title=el('strong',header);title.id='visionTitle';
 button(header,'Закрыть',close);
 const intro=el('h2',dialog,'Для начала работы выберите режим и нажмите кнопку C');intro.className='vision-intro';intro.hidden=true;
 const layout=el('div',dialog);layout.className='vision-layout';
 const display=el('div',layout);display.className='vision-display';
 const image=el('canvas',display),overlay=el('canvas',display);
 image.setAttribute('aria-label','Кадр с объектива');
 overlay.setAttribute('aria-label','Прицел камеры и точки калибровки');
 const menu=el('div',display);menu.className='vision-menu';
 const tools=el('div',layout);tools.className='vision-controls';
 const modeLabel=el('label',tools,'Режим камеры');
 const modeSelect=el('select',modeLabel);
 const ballColorLabel=el('label',tools,'Цвет мяча');
 const ballColor=el('select',ballColorLabel);
 for(const [color,name] of ['Красный','Зелёный','Синий','Жёлтый'].entries())el('option',ballColor,name).value=color;
 const modeTitle=el('strong',tools);
 const action=el('div',tools);action.className='vision-actions';
 const sampleLabel=el('label',tools,'ID образца');
 const sampleId=el('select',sampleLabel);
 const toleranceLabel=el('label',tools,'Допуск цвета, ΔE');
 const tolerance=el('input',toleranceLabel);tolerance.type='range';tolerance.min=5;tolerance.max=70;
 const guide=el('p',tools);guide.className='muted';
 const readings=el('div',tools);readings.className='vision-values';
 const voiceLabel=el('label',tools,'Голосовая команда');
 const voice=el('select',voiceLabel);
 for(const [key,name] of Object.entries({0:'Тишина',...voices}))el('option',voice,name).value=key;
 const status=el('output',dialog);
 status.setAttribute('aria-live','polite');
 const camera=new T.PerspectiveCamera(52,1,.008,4.5);
 let port=0,modeKey='',deviceRef,view,bytes,drawTime=-Infinity,menuOpen=false,cursor=0,error='';
 const current=()=>getRobot()?.vision?.[port];
 function close(){if(!dialog.open)return;if(dialog.close)dialog.close();else{dialog.removeAttribute('open');view?.dispose();view=null;}}
 const updateSaved=()=>{const device=current();if(device)onSave(port,device.settings());};
 function report(text){error=text;status.textContent=text;}
 function perform(fn){
  const v=current();if(!v)return;
  try{error='';fn(v);showControls(true);drawTime=-Infinity;}
  catch(e){report(e.message);}
 }
 function chooseMode(v,mode){
  v.switchMode(mode,0,{manual:true});menuOpen=false;updateSaved();
 }
 function enterLegacy(v){
  if(menuOpen)chooseMode(v,legacyMenu[cursor]);
  else if(trainModes.includes(v.mode))v.learn(+sampleId.value);
 }
 function moveWheel(v,step){
  if(menuOpen)cursor=(cursor+step+legacyMenu.length)%legacyMenu.length;
  else if(!trainModes.includes(v.mode))menuOpen=true;
  else sampleId.selectedIndex=(sampleId.selectedIndex+step+sampleId.options.length)%sampleId.options.length;
 }
 modeSelect.onchange=()=>perform(v=>chooseMode(v,v.legacy?Number(modeSelect.value):modeSelect.value));
 ballColor.onchange=()=>perform(v=>{
  v.switchMode(4,Number(ballColor.value),{manual:true});
  updateSaved();
 });
 tolerance.oninput=()=>{const v=current();if(!v)return;v.setTolerance(+tolerance.value);updateSaved();};
 voice.onchange=()=>{const v=current();if(v)v.voice=+voice.value;};

 function getLimit(v){
  if(v.legacy)return v.mode===10?10:4;
  return v.mode==='classifier'?5:20;
 }
 function textFor(v){
  if(menuOpen)return 'Кнопки A и B перемещают выбор.';
  if(v.mode==='road')return 'Отметь три точки на одной линии. При светлой линии включи инверсию.';
  if(v.mode==='color')return 'Отметь три точки одного цвета, наведи прицел, нажми кнопку обучения и сохрани.';
  if(v.mode===12||v.mode==='classifier')return 'Помести предмет в прицел и запиши образец для выбранного ID. Повтори с других ракурсов.';
  if(trainModes.includes(v.mode))return 'Помести образец в центральный прицел. Выбери ID и запиши образец.';
  return '';
 }
 function showControls(force=false){
  const v=current();
  if(!v)return;
  const key=String(v.mode)+':'+menuOpen+':'+cursor+':'+v.parameter;
  if(!force&&key===modeKey&&deviceRef===v)return;
  const modeChanged=deviceRef!==v||modeKey.split(':')[0]!==String(v.mode);
  modeKey=key;deviceRef=v;
  title.textContent=v.model.name+' · P'+port;
  intro.hidden=!v.legacy||!menuOpen;
  if(modeChanged){
   modeSelect.replaceChildren();
   for(const [mode,name] of Object.entries(v.legacy?LEGACY_MODES:E7_MODES))el('option',modeSelect,name).value=mode;
  }
  modeSelect.value=String(v.mode);
  ballColorLabel.hidden=!v.legacy||v.mode!==4||menuOpen;
  ballColor.value=String(v.parameter);
  voiceLabel.hidden=!v.legacy;voice.value=v.voice in voices?String(v.voice):'0';
  const learning=trainModes.includes(v.mode)&&!menuOpen;
  sampleLabel.hidden=!learning;
  if(learning){
   const previous=modeChanged?1:+sampleId.value;
   sampleId.replaceChildren();
   for(let n=1;n<=getLimit(v);n++)el('option',sampleId,String(n)).value=n;
   sampleId.value=String(previous||1);
  }
  toleranceLabel.hidden=v.legacy||v.mode!=='color';
  tolerance.value=v.saved.tolerance;
  modeTitle.textContent=v.legacy?LEGACY_MODES[v.mode]:E7_MODES[v.mode];
  menu.hidden=!menuOpen;display.classList.toggle('vision-legacy',v.legacy);
  menu.replaceChildren();
  if(menuOpen)for(const [index,mode] of legacyMenu.entries()){
   const item=el('span',menu,LEGACY_MODES[mode]);item.classList.toggle('selected',index===cursor);
  }
  guide.textContent=textFor(v);guide.hidden=!guide.textContent;
  action.replaceChildren();
  if(v.legacy){
   button(action,'A ↑',()=>perform(camera=>{
    if(!menuOpen&&trainModes.includes(camera.mode)){camera.clear();updateSaved();}
    else moveWheel(camera,-1);
   }));
   button(action,'C · нажать',()=>perform(enterLegacy));
   button(action,'B ↓',()=>perform(camera=>moveWheel(camera,1)));
   if(!menuOpen)button(action,'Долгое A · сохранить и выйти',()=>perform(camera=>{
    camera.save();updateSaved();
    camera.switchMode(1);
    menuOpen=true;
   }));
   if(!menuOpen&&trainModes.includes(v.mode))button(action,'Сохранить',()=>perform(camera=>{camera.save();updateSaved();}));
   if(!menuOpen)button(action,v.lamp?'Подсветка вкл.':'Подсветка выкл.',()=>perform(camera=>{camera.lamp=!camera.lamp;}));
  }else{
   if(learning){
    button(action,'Кнопка обучения',()=>perform(camera=>camera.learn(+sampleId.value)));
    button(action,'Сохранить',()=>perform(camera=>{camera.save();updateSaved();}));
   }
   if(v.mode==='road')button(action,v.saved.inverse?'Инверсия вкл.':'Инверсия выкл.',()=>perform(camera=>{camera.toggleInverse();updateSaved();}));
   if(learning||v.mode==='road')button(action,'Очистить',()=>perform(camera=>{camera.clear();updateSaved();}));
  }
  button(action,'Перезапустить камеру',()=>perform(camera=>{camera.powerCycle();menuOpen=camera.legacy&&camera.mode===1;}));
 }

 function drawPixels(v){
  const frameWidth=320,frameHeight=v.legacy?320:240;
  if(!view||view.height!==frameHeight){
   view?.dispose();view=new T.WebGLRenderTarget(frameWidth,frameHeight);
   bytes=new Uint8Array(frameWidth*frameHeight*4);
   image.width=overlay.width=frameWidth;image.height=overlay.height=frameHeight;
  }
  const pose=cameraPose(v.robot,v.port);
  camera.position.copy(pose.origin);camera.up.copy(pose.up);camera.fov=pose.fov;camera.aspect=frameWidth/frameHeight;
  camera.lookAt(camera.position.clone().add(pose.forward));camera.updateProjectionMatrix();
  const target=renderer.getRenderTarget(),shadows=renderer.shadowMap.enabled;
  const hidden=getHidden().filter(o=>o?.visible);
  try{
   for(const object of hidden)object.visible=false;
   renderer.shadowMap.enabled=false;renderer.setRenderTarget(view);renderer.render(scene,camera);
   renderer.readRenderTargetPixels(view,0,0,frameWidth,frameHeight,bytes);
  }finally{
   renderer.setRenderTarget(target);renderer.shadowMap.enabled=shadows;
   for(const object of hidden)object.visible=true;
  }
  const ctx=image.getContext('2d'),pixels=ctx.createImageData(frameWidth,frameHeight);
  const rowLength=frameWidth*4;
  for(let row=0;row<frameHeight;row++)
   pixels.data.set(bytes.subarray(row*rowLength,(row+1)*rowLength),(frameHeight-row-1)*rowLength);
  ctx.putImageData(pixels,0,0);
 }
 function annotate(v,frame){
  const ctx=overlay.getContext('2d'),w=overlay.width,h=overlay.height;
  ctx.clearRect(0,0,w,h);ctx.strokeStyle='#f1f5f6';ctx.lineWidth=1;
  ctx.beginPath();ctx.moveTo(w/2-9,h/2);ctx.lineTo(w/2+9,h/2);
  ctx.moveTo(w/2,h/2-9);ctx.lineTo(w/2,h/2+9);ctx.stroke();
  ctx.strokeStyle='#22df8e';ctx.fillStyle='#22df8e';ctx.lineWidth=2;
  if(frame.line.length){
   ctx.beginPath();frame.line.forEach(([x,y],i)=>i?ctx.lineTo(x*w,y*h):ctx.moveTo(x*w,y*h));ctx.stroke();
  }
  ctx.font='12px sans-serif';
  for(const t of frame.targets){
   const x=t.x*w,y=t.y*h,width=(t.width||0)*w,height=(t.height||0)*h;
   if(width&&height)ctx.strokeRect(x-width/2,y-height/2,width,height);
   else{ctx.beginPath();ctx.arc(x,y,3,0,Math.PI*2);ctx.fill();}
   if(t.id!=null)ctx.fillText(''+t.id,x+4,y-5);
  }
  ctx.fillStyle='#f5ce43';
  for(const [i,{x,y}] of v.samples.entries()){
   ctx.beginPath();ctx.arc(x*w,y*h,4,0,Math.PI*2);ctx.fill();ctx.fillText(''+(i+1),x*w+5,y*h-5);
  }
 }
 overlay.onclick=event=>perform(v=>{
  if(!['road','color'].includes(v.mode))return;
  const box=overlay.getBoundingClientRect();
  v.sample((event.clientX-box.left)/box.width,(event.clientY-box.top)/box.height);
  if(v.mode==='road'&&v.samples.length===3)updateSaved();
 });
 dialog.addEventListener('close',()=>{view?.dispose();view=null;});
 return {
  open(value){
   if(!getRobot()?.vision?.[value])return false;
   port=value;deviceRef=null;menuOpen=current().legacy&&current().mode===1;cursor=0;error='';
   modeKey='';drawTime=-Infinity;showControls(true);
   if(!dialog.open){if(dialog.show)dialog.show();else dialog.setAttribute('open','');}
   return true;
  },
  render(now){
   if(!dialog.open||now-drawTime<115)return;
   const v=current();if(!v){close();return;}
   drawTime=now;
   if(deviceRef!==v)menuOpen=v.legacy&&v.mode===1;
   else if(menuOpen&&v.mode!==1&&modeKey.split(':')[0]!==String(v.mode))menuOpen=false;
   showControls();
   try{
    if(!menuOpen)drawPixels(v);
    const frame=v.capture();annotate(v,frame);
    const summary=v.legacy&&frame.data.length?frame.data.map((value,i)=>(i+1)+' = '+value).join('   '):frame.targets.slice(0,4).map((t,index)=>{
     const [x,y]=v.numeric(t),prefix=v.legacy?'':'Цель '+(index+1)+' · ';
     const name=t.text||((t.id!=null&&Number.isFinite(t.id))?'ID '+t.id:'');
     return (prefix+name).trim()+'  X '+x+'  Y '+y;
    }).join('  /  ');
    if(readings.textContent!==summary)readings.textContent=summary;
    if(!error&&status.textContent!==frame.status)status.textContent=frame.status;
   }catch(e){report(e.message);}
  },
  close
 };
}
