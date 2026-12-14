/* Controller-owned commands for the native Scratch documents. */
(function(root){
'use strict';
root.NativePlatformBlocks=function(profile){
 let B,options={};const catalog=profile.commands,byType=new Map(catalog.map(c=>[c.type,c]));
 const esc=v=>String(v).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&apos;'}[c]));
 const colour=id=>profile.categories.find(c=>c.id===id)?.colour||'#855cd6';
 const choices=type=>[...(profile.enums?.[type]||[]),...Object.entries(options.aliases||{}).filter(([name,value])=>(profile.enums?.[type]||[]).some(o=>o[1]===value)).map(([name,value])=>[name,name])];
 function register(blockly,settings={}){B=blockly;options={...options,...settings};
  for(const c of catalog)B.Blocks[c.type]={init(){
   const heading=this.appendDummyInput();
   if(profile.controller.startsWith('IQ') && root.RoboMostIcons) {
    const shape=root.RoboMostVexCode.hardware[c.device]?.icon || c.category;
    heading.appendField(new B.FieldImage(root.RoboMostIcons.category(shape,'#ffffff'),16,16,''));
   }
   heading.appendField(c.title||c.label||c.id);
   for(const a of c.args){
    if(profile.enums?.[a.type])this.appendDummyInput().appendField(a.label||a.name).appendField(new B.FieldDropdown(()=>choices(a.type)),a.key);
    else if(a.type==='Callback'||a.type==='Symbol')this.appendDummyInput().appendField(a.label).appendField(new B.FieldTextInput(a.default),a.key);
    else this.appendValueInput(a.key).appendField(a.label||a.name).setCheck(a.type==='Boolean'?'Boolean':a.type==='Number'?'Number':null);
   }
   this.setColour(colour(c.category));this.setColourSecondary?.(colour(c.category));this.setInputsInline(true);this.setTooltip((c.signature||c.id)+'\n'+(c.description||''));
   if(c.returnType==='Void'||c.output===false){this.setPreviousStatement(true);this.setNextStatement(true);}
   else{this.setOutput(true,c.returnType==='Any'?null:c.returnType);this.setOutputShape?.(c.returnType==='Boolean'?B.OUTPUT_SHAPE_HEXAGONAL:B.OUTPUT_SHAPE_ROUND);}
   for(const a of c.args)if(profile.enums?.[a.type]&&choices(a.type).some(o=>o[1]===String(a.default)))this.setFieldValue(String(a.default),a.key);
  }};
  B.Blocks.platform_print={init(){this.appendValueInput('VALUE').appendField('вывести');this.setPreviousStatement(true);this.setNextStatement(true);this.setColour('#5e80b5');}};
  B.Blocks.platform_boolean={init(){this.appendDummyInput().appendField(new B.FieldDropdown([['да','true'],['нет','false']]),'VALUE');this.setOutput(true,'Boolean');this.setOutputShape?.(B.OUTPUT_SHAPE_HEXAGONAL);this.setColour('#59c059');}};
  B.Blocks.platform_list={init(){this.appendDummyInput().appendField('список').appendField(new B.FieldTextInput('[0, 0, 0]'),'VALUES');this.setOutput(true);this.setOutputShape?.(B.OUTPUT_SHAPE_ROUND);this.setColour('#ff8c1a');}};
  for(const type of Object.keys(profile.enums||{}))B.Blocks['platform_'+type]={init(){this.appendDummyInput().appendField(new B.FieldDropdown(()=>choices(type)),'VALUE');this.setOutput(true);this.setOutputShape?.(B.OUTPUT_SHAPE_ROUND);this.setColour('#855cd6');}};
 }
 function shadow(a){
  if(profile.enums?.[a.type]||a.type==='Callback'||a.type==='Symbol')return '<field name="'+a.key+'">'+esc(a.default)+'</field>';
  const list=Array.isArray(a.default),type=list?'platform_list':a.type==='String'?'text':a.type==='Boolean'?'platform_boolean':'math_number';
  const field=list?'VALUES':a.type==='String'?'TEXT':a.type==='Boolean'?'VALUE':'NUM';
  return '<value name="'+a.key+'"><shadow type="'+type+'"><field name="'+field+'">'+esc(list?JSON.stringify(a.default):a.default??0)+'</field></shadow></value>';
 }
 function blockXml(c){return '<block type="'+c.type+'" gap="16">'+c.args.map(shadow).join('')+'</block>';}
 function categoryXml(id, visible=()=>true){return catalog.filter(c=>c.category===id && visible(c)).map(blockXml).join('');}
 function toAst(block,input){const c=byType.get(block.type);
  if(c)return{type:'command',id:c.id,args:c.args.map(a=>{
   if(profile.enums?.[a.type])return{type:'enum',enumType:a.type,value:String(block.getFieldValue(a.key))};
   if(a.type==='Callback'||a.type==='Symbol')return{type:'literal',value:String(block.getFieldValue(a.key))};
   return input(a.key,a.default);
  })};
  if(block.type==='platform_print')return{type:'print',value:input('VALUE','')};
  if(block.type==='platform_boolean')return{type:'literal',value:block.getFieldValue('VALUE')==='true'};
  if(block.type==='platform_list'){const values=JSON.parse(block.getFieldValue('VALUES'));if(!Array.isArray(values)||values.length>1000||values.some(v=>!['number','string','boolean'].includes(typeof v)))throw Error('Введи список чисел, строк или логических значений.');return{type:'list',items:values.map(value=>({type:'literal',value}))};}
  if(block.type.startsWith('platform_')){const type=block.type.slice(9);if(profile.enums?.[type])return{type:'enum',enumType:type,value:block.getFieldValue('VALUE')};}
 }
 function setOptions(next={}){options={...options,...next};}
 return{register,toAst,blockXml,categoryXml,setOptions,catalog:profile,enums:profile.enums,escape:esc};
};
})(globalThis);
