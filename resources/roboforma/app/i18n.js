// All labels, examples and catalog entries are in app/locales.js.
// Language changes are presentation-only. Never feed an author's text to this lookup.
const RFText=(()=>{
 const languages={ru:'Русский',en:'English',be:'Беларуская',kk:'Қазақша','zh-Hans':'简体中文'};
 const codes=Object.keys(languages);
 let code='ru',col=0;
 const read=()=>{try{return localStorage.getItem('rf-language')}catch{return null}};
 if(codes.includes(read()))code=read();
 col=codes.indexOf(code);
 function t(id,...args){
  const row=RFStrings[id];
  if(!row)throw Error('Missing translation: '+id);
  const s=row[col]||row[0];
  return args.length?s.replace(/\{(\d+)\}/g,(_,n)=>String(args[n])):s
 }
 function count(id,n){
  const form=new Intl.PluralRules(code).select(n);
  return t(id+'.'+(RFStrings[id+'.'+form]?form:'other'),n);
 }
 const bindings=[];
 function bind(root){
  if(typeof document==='undefined'||!document.createTreeWalker)return;
  // Only process marked, static HTML once, before the document gets any user input.
  const scan=document.createTreeWalker(root,5);
  for(let n=scan.nextNode();n;n=scan.nextNode()){
   if(n.nodeType===3&&n.data.includes('[[rf.'))bindings.push([n,'data',n.data]);
   if(n.attributes)for(const a of n.attributes)if(a.value.includes('[[rf.'))bindings.push([a,'value',a.value]);
  }
  render();
 }
 function render(){
  document.documentElement.lang=code;
  for(let [obj,k,template] of bindings)obj[k]=template.replace(/\[\[rf\.([\w.-]+)\]\]/g,(_,id)=>t(id));
 }
 function set(next,persist=true){
  if(!codes.includes(next))return;
  code=next;col=codes.indexOf(next);
  if(typeof document!=='undefined'&&document.documentElement)render();
  if(persist)try{localStorage.setItem('rf-language',code)}catch{return false}
  return true
 }
 const keys=new Map(Object.entries({"нет":"engine.ced07fd14","низ":"engine.d8baed5ab","верх":"engine.84c426034","слева":"engine.d9c3e7f16","справа":"engine.da06756d9","Стандартный":"engine.c341df4f1","Контроллеры":"engine.1255c9305","Моторы":"engine.bb781571a","Датчики":"engine.d429e13b9","Прочее":"engine.2ade33f37","Электроника":"ui.e55d152fd","Балки и рамы":"ui.000f0a8fd","Оси и втулки":"ui.ad1f4ef00","Штифты":"ui.cc723096d","Соединители":"ui.40e01c537","Передачи":"ui.98aeaac13","Колёса":"ui.cf8ed2b27","Тяги и шарниры":"ui.3e70fb164","Кирпичики и пластины":"ui.286d60a38","Панели":"ui.0370bddca","Минифигурки":"ui.3afd25c1c","Разное":"ui.46edf10e7"}));
 function kit(id,fallback){return RFStrings['kit.'+id]?t('kit.'+id):fallback}
 function label(s){const id=keys.get(s);return id?t(id):s}
 function choices(){return codes.map(k=>'<option value="'+k+'" lang="'+k+'" '+(code===k?'selected':'')+'>'+languages[k]+'</option>').join('')}
 return {languages,t,set,bind,choices,label,kit,count,get code(){return code}}
})();
const rfT=RFText.t;
if(typeof document!=='undefined')RFText.bind(document.documentElement);
