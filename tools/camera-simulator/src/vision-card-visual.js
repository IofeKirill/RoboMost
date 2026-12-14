import * as T from 'three';
import qrcode from 'qrcode-generator';
import tags from '../media/apriltag36h11.json';
import {CAMERA_CARD_TYPES} from './vision-optics.js';

qrcode.stringToBytes=value=>Array.from(new TextEncoder().encode(value));

export const ROAD_SIGN_NAMES={1:'Прямо',2:'Направо',3:'Налево',4:'Разворот',5:'STOP'};

export function roadSignPreview(value){
 const canvas=document.createElement('canvas');canvas.width=canvas.height=256;
 drawSymbol(canvas.getContext('2d'),'sign',value);
 return canvas;
}

function matrix(context,size,isLight){
 const moduleWidth=Math.floor(224/(size+2)),pad=Math.floor((256-size*moduleWidth)/2);
 context.fillStyle='#101010';
 for(let y=0;y<size;y++)for(let x=0;x<size;x++)
  if(!isLight(x,y))context.fillRect(pad+x*moduleWidth,pad+y*moduleWidth,moduleWidth,moduleWidth);
}

function drawSymbol(ctx,type,value){
 ctx.fillStyle='#121b22';ctx.strokeStyle='#121b22';ctx.lineWidth=9;
 ctx.textAlign='center';ctx.textBaseline='middle';
 if(type==='face'){
  ctx.beginPath();ctx.ellipse(128,108,65,74,0,0,Math.PI*2);ctx.stroke();
  for(const x of [106,150]){ctx.beginPath();ctx.arc(x,96,7,0,Math.PI*2);ctx.fill();}
  ctx.beginPath();ctx.arc(128,113,24,.17,Math.PI-.17);ctx.stroke();
 }else if(type==='human'){
  ctx.beginPath();ctx.arc(128,37,19,0,Math.PI*2);ctx.fill();
  ctx.lineCap='round';ctx.beginPath();ctx.moveTo(128,60);ctx.lineTo(128,143);
  ctx.lineTo(73,218);ctx.moveTo(128,143);ctx.lineTo(179,218);
  ctx.moveTo(49,133);ctx.lineTo(90,103);ctx.lineTo(128,91);ctx.lineTo(166,103);ctx.lineTo(207,133);ctx.stroke();
 }else if(type==='sign'){
  const arrows=['↑','→','←','↶','STOP'],label=arrows[Number(value)-1]||'!';
  ctx.fillStyle=label==='STOP'?'#c32229':'#2465b4';
  ctx.beginPath();ctx.arc(128,128,98,0,Math.PI*2);ctx.fill();
  ctx.fillStyle='white';ctx.font=label==='STOP'?'bold 48px sans-serif':'bold 133px sans-serif';ctx.fillText(label,128,130);
 }else{
  const label={tag:'#'+value,gesture:['','Камень','Ножницы','Бумага'][Number(value)]||'Жест '+value,object:value,image:'Образец '+value}[type]||value;
  ctx.font='bold 27px sans-serif';ctx.fillText(label,128,120,216);
 }
 if(type==='face'||type==='object'||type==='image'){
  ctx.fillStyle='#394e57';ctx.font='15px sans-serif';
  ctx.fillText(type==='face'?value:CAMERA_CARD_TYPES[type],128,231,224);
 }
}

export function visionCardMaterial(spec){
 const {type,value}=spec.vision,canvas=document.createElement('canvas');canvas.width=canvas.height=256;
 const ctx=canvas.getContext('2d');ctx.fillStyle='#ffffff';ctx.fillRect(0,0,256,256);
 if(type==='qrcode'){
  const code=qrcode(0,'M');code.addData(value,'Byte');code.make();
  matrix(ctx,code.getModuleCount(),(x,y)=>!code.isDark(y,x));
 }else if(type==='apriltag'){
  const tag=tags[Number(value)];matrix(ctx,8,(x,y)=>tag[y*8+x]==='1');
 }else drawSymbol(ctx,type,value);
 const map=new T.CanvasTexture(canvas);map.colorSpace=T.SRGBColorSpace;
 return new T.MeshBasicMaterial({map});
}
