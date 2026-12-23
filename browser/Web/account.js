const $=id=>document.getElementById(id);
const storage=localStorage,key='rm.profile.v1';
const read=()=>{try{return JSON.parse(storage.getItem(key))||{}}catch{return {}}};
const save=data=>storage.setItem(key,JSON.stringify(data));
const codes=['ru','en','be','kk','zh-Hans'],langs=['Русский','English','Беларуская','Қазақша','简体中文'];
const themes=['system','dark','light'];
if(!codes.includes(storage.getItem('rm.lang')))storage.setItem('rm.lang','ru');
const lang=storage.getItem('rm.lang');
export function setupAccount({changeTheme,atHome,callNative,openRegistration}){
 const btn=$('profile201'),reg=$('register201'),box=document.createElement('dialog');
 const desktop=false;
 const site=!callNative&&!desktop;
 const siteURL='https://iofe-school.ru/robomost/web/#register';
 box.id='account201';box.setAttribute('aria-labelledby','acTitle');
 box.innerHTML=`<div class="acHead"><strong id="acTitle"></strong><button aria-label="Закрыть" id="acClose">×</button></div>
 <section id="acSession"><strong id="acWho" data-locale="literal"></strong>
 <p>Тема и язык синхронизируются между устройствами. Проекты остаются на устройстве.</p>
 <div class="acPrefs"><label>Тема<select id="acTheme"></select></label><label>Язык интерфейса<select id="acLanguage" data-locale="literal"></select></label></div></section>
 <form id="acAuth" method="post">
 <label>Электронная почта<input id="acEmail" type="email" autocomplete="username" required maxlength="254" autocapitalize="none" spellcheck="false"></label>
 <label id="acPassLabel">Пароль<input id="acPass" type="password" maxlength="128" required autocomplete="current-password"></label>
 <small id="acRule">От 4 до 128 символов</small>
 <label id="acStep" hidden>Код подтверждения<input id="acCode" autocomplete="one-time-code" inputmode="numeric" pattern="[0-9]{6}" maxlength="6"></label>
 <button type="button" class="link" id="acReset" hidden>Изменить почту или запросить код повторно</button>
 <button class="primary" id="acSend"></button></form>
 <p role="status" aria-live="polite" id="acStatus"></p>
 <div id="acFoot"><span id="acHint"></span> <a id="acSwitch" href="#register"></a></div>
 <button id="acOffline" hidden>Работать офлайн</button><button id="acOut" hidden>Выйти</button>`;
 document.body.append(box);
 const theme=$('acTheme'),language=$('acLanguage'),status=$('acStatus'),pass=$('acPass'),email=$('acEmail'),code=$('acCode'),link=$('acSwitch');
 themes.forEach((v,i)=>theme.add(new Option(['Системная','Тёмная','Светлая'][i],v)));
 function addLanguages(sel){codes.forEach((v,i)=>sel.add(new Option(langs[i],v)))}
 addLanguages(language);
 const mode=()=>{const v=storage.getItem('rm.mode')||storage.getItem('rm.theme');return themes.includes(v)?v:'dark'};
 const settings=()=>({theme:mode(),language:storage.getItem('rm.lang')||'ru'});
 let registering=false,challenge='',busy=false,updating=false,epoch=0;
 function render(){
  const user=read().email,active=!!user;
  btn.textContent=active?'Личный кабинет':'Вход';btn.title=user||'';
  reg.hidden=!site||active;$('color').hidden=active;
  $('acTitle').textContent=active?'Личный кабинет':registering?'Регистрация':'Вход';
  $('acWho').textContent=user||'';
  $('acAuth').hidden=$('acFoot').hidden=active;
  $('acSession').hidden=$('acOut').hidden=!active;
  email.readOnly=busy||!!challenge;pass.readOnly=busy;
  pass.autocomplete=registering?'new-password':'current-password';
  pass.minLength=registering?4:1;
  $('acRule').hidden=!registering||!!challenge;
  $('acStep').hidden=$('acReset').hidden=!challenge;code.required=!!challenge;code.disabled=!challenge;
  $('acSend').textContent=busy?'Подождите…':registering?(challenge?'Зарегистрироваться':'Получить код'):'Войти';
  $('acSend').disabled=$('acReset').disabled=busy;
  $('acHint').textContent=registering?'Уже есть аккаунт?':'Нет аккаунта?';
  link.textContent=registering?'Войти':'Зарегистрироваться';
  link.href=site?(registering?'#login':'#register'):siteURL;
  if(!site){link.target='_blank';link.rel='noopener noreferrer'}
  theme.value=mode();language.value=settings().language;
 }
 function apply(prefs){
  updating=true;
  try{
   if(themes.includes(prefs.theme)){
    storage.setItem('rm.mode',prefs.theme);
    const light=prefs.theme==='light'||prefs.theme==='system'&&matchMedia('(prefers-color-scheme:light)').matches;
    storage.setItem('robomost.theme',light?'light':'dark');
    if(document.body.classList.contains('light')!==light)changeTheme();
   }
   if(codes.includes(prefs.language)){
    storage.setItem('rm.lang',prefs.language);storage.setItem('rf-language',prefs.language);
   }
  }finally{updating=false}
  render();
 }
 async function call(op,data){
  let r;
  if(callNative)r=await callNative(op,data);
  else{
   const abort=new AbortController(),timer=setTimeout(()=>abort.abort(),op==='watch'?65000:op==='request'?30000:6500);
   try{r=await (await fetch('./account/'+op,{method:'POST',credentials:'same-origin',redirect:'error',headers:{'Content-Type':'application/json','X-RM-Client':'web'},body:JSON.stringify(data),signal:abort.signal})).json()}
   finally{clearTimeout(timer)}
  }
  if(r.error)throw Error(r.error);return r
 }
 function notify(text,offline=false){status.textContent=text;$('acOffline').hidden=!offline}
 function fail(e){
  const messages={email:'Проверь адрес почты.',password:'От 4 до 128 символов',credentials:'Проверьте почту и пароль. Если аккаунта нет, зарегистрируйтесь.',code:'Неверный или просроченный код.',limit:'Слишком много попыток. Попробуйте позже.',smtp:'Проверьте настройки SMTP.',login:'Нужно войти повторно.',exists:'Этот адрес уже зарегистрирован. Войдите с паролем.'};
  const reason=Object.hasOwn(messages,e.message)?messages[e.message]:'';
  notify(reason||(navigator.onLine===false?'Нет подключения к интернету.':'Сервер недоступен. Проверьте подключение.'),!reason)
 }
 function reloadIfSafe(){if(atHome()&&!box.open&&!document.querySelector('dialog[open]')&&settings().language!==lang)location.reload()}
 function reset(){challenge='';pass.value='';code.value='';registering=false}
 let watching=false,retry=0,refreshNeeded=false;
 function scheduleWatch(delay=0){
  clearTimeout(retry);
  if(!read().email || document.hidden)return;
  retry=setTimeout(watch,delay);
 }
 async function watch(){
  const state=read(),stamp=epoch;
  if(!state.email||document.hidden||busy)return;
  if(!state.revision||Object.keys(state.pending||{}).length)return run('sync');
  if(watching)return;
  watching=true;
  let delay=0,changed=false;
  try{
   const result=await call('watch',{owner:state.email,revision:state.revision});
   if(!Number.isInteger(result.revision))throw Error('offline');
   changed=result.revision>(read().revision||0);
  }catch(e){
   if(e.message==='login')changed=true;
   else delay=20000;
  }finally{watching=false}
  if(stamp!==epoch||read().email!==state.email)return scheduleWatch();
  if(changed){
   if(busy)refreshNeeded=true;
   else run('sync');
  }else scheduleWatch(delay)
 }
 async function run(op,data={}){
  if(busy)return;
  const stamp=epoch,start=read(),pending=start.pending||{};
  if(op==='sync'){if(!start.email)return;data={settings:pending,owner:start.email}}
  busy=true;refreshNeeded=false;let failed=false;render();
  try{
   const res=await call(op,data);
   if(stamp!==epoch)return;
   if(op==='request'){
    if(!box.open||!registering)return;
    challenge=res.challenge;notify('Код отправлен на почту. Он действует 10 минут.');
    render();code.focus();return
   }
   const latest=read(),next=op==='sync'?{...latest.pending}:{};
   if(op==='sync'&&latest.email!==start.email)return;
   for(const k in pending)if(next[k]===pending[k])delete next[k];
   if(!res.email||!codes.includes(res.language)||!themes.includes(res.theme))throw Error('offline');
   save({email:res.email,pending:next,revision:res.revision});
   reset();email.value='';
   if((op==='login'||op==='verify')&&box.open)box.close();
   apply({...res,...next});
   notify(settings().language===lang?'Настройки синхронизированы.':'Язык изменится при закрытии окна.');
   reloadIfSafe()
  }catch(e){
   if(stamp!==epoch)return;
   if(e.message==='login'&&read().email===start.email){storage.removeItem(key);reset()}
   failed=true;fail(e)
  }finally{
   busy=false;render();
   if(refreshNeeded&&!failed)run('sync');
   else scheduleWatch(failed?20000:0);
  }
 }
 function edit(k,v){
  if(updating)return;
  const state=read();apply({[k]:v});
  if(state.email){state.pending={...state.pending,[k]:v};save(state);run('sync')}
  if(k==='language'&&lang!==v)notify('Язык изменится при закрытии окна.')
 }
 theme.onchange=()=>edit('theme',theme.value);
 language.onchange=()=>edit('language',language.value);
 $('theme').addEventListener('click',()=>edit('theme',storage.getItem('rm.theme')));
 $('settings').addEventListener('click',()=>{
  if(read().email||!$('size'))return;
  const label=document.createElement('label'),sel=document.createElement('select');
  label.textContent='Язык интерфейса';sel.dataset.locale='literal';addLanguages(sel);
  sel.value=settings().language;sel.onchange=()=>edit('language',sel.value);
  label.append(sel);$('size').parentElement.after(label);
  $('info').addEventListener('close',reloadIfSafe,{once:true})
 });
 function show(signup){
  if(busy&&!read().email){if(!box.open)box.showModal();return;}
  reset();registering=site&&signup&&!read().email;notify('');render();
  if(!box.open)box.showModal();
  if(read().email)run('sync');else email.focus()
 }
 $('acAuth').onsubmit=e=>{
  e.preventDefault();if(busy||read().email)return;
  if(registering&&[...pass.value].length<4)return fail(Error('password'));
  if(!registering)return run('login',{email:email.value.trim(),password:pass.value});
  if(!site)return;
  if(challenge)return run('verify',{challenge,code:code.value,password:pass.value,settings:settings()});
  return run('request',{email:email.value.trim()})
 };
 $('acReset').onclick=()=>{challenge='';code.value='';notify('');render();email.focus()};
 $('acOut').onclick=async()=>{
  ++epoch;storage.removeItem(key);reset();email.value='';notify('');render();box.close();
  try{await call('logout',{})}catch{}
 };
 link.onclick=e=>{
  if(site||callNative||busy)e.preventDefault();
  if(busy)return;
  if(site)show(!registering);
  else if(callNative)openRegistration().catch(fail)
 };
 btn.onclick=()=>show(false);reg.onclick=()=>show(true);
 $('acClose').onclick=$('acOffline').onclick=()=>box.close();
 box.onclose=()=>{reset();reloadIfSafe()};
 // Apply remote language changes only on the start screen.
 const refresh=()=>{if(!document.hidden){reloadIfSafe();run('sync')}};
 window.addEventListener('online',refresh);document.addEventListener('visibilitychange',refresh);
 matchMedia('(prefers-color-scheme:light)').addEventListener('change',()=>apply(settings()));
 window.addEventListener('storage',e=>{if(e.key===key){reset();apply(settings());reloadIfSafe()}});
 apply(settings());
 if(site&&location.hash==='#register'){history.replaceState(null,'',location.pathname+location.search);show(true)}
 else refresh();
 // Server notifications replace the periodic sync loop.
}
