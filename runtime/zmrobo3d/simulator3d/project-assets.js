'use strict';
// Immutable GLBs are shared by active options, participant slots, and saved
// course banks. Store each byte string once instead of inflating a project
// fourfold whenever a Studio robot is selected.
function unpackAssets(value){
 if(!value||typeof value!=='object'||!value.robotAssets)return value;
 const assets=value.robotAssets,entries=Object.entries(assets);if(Array.isArray(assets)||entries.length>64||entries.some(([id,glb])=>!/^robot-asset-\d+$/.test(id)||typeof glb!=='string'||glb.length>30000000)||entries.reduce((n,[,glb])=>n+glb.length,0)>40000000)throw Error('Некорректные ресурсы роботов.');
 const walk=(node,root=false)=>{if(!node||typeof node!=='object')return node;if(Array.isArray(node))return node.map(v=>walk(v));const out={};for(const [key,v]of Object.entries(node)){if(root&&key==='robotAssets'||key==='glbRef')continue;out[key]=walk(v);}if(Object.hasOwn(node,'glbRef')){if(typeof node.glbRef!=='string'||!Object.hasOwn(assets,node.glbRef))throw Error('Не найдена геометрия робота.');out.glb=assets[node.glbRef];}return out;};
 return walk(value,true);
}
function packAssets(value){
 const source=value?.robotAssets?unpackAssets(value):value,assets={},seen=new Map();
 const walk=node=>{if(!node||typeof node!=='object')return node;if(Array.isArray(node))return node.map(walk);const out={};for(const [key,v]of Object.entries(node)){if(key==='glb'&&typeof v==='string'){let id=seen.get(v);if(!id){id='robot-asset-'+(seen.size+1);seen.set(v,id);assets[id]=v;}out.glbRef=id;}else out[key]=walk(v);}return out;};
 const packed=walk(source);if(seen.size&&packed&&typeof packed==='object'&&!Array.isArray(packed))packed.robotAssets=assets;return packed;
}
exports.packAssets=packAssets;exports.unpackAssets=unpackAssets;
