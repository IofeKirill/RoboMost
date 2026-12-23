(() => {
  const panel = document.getElementById('work');
  const dock = document.getElementById('rf-dock');
  const labels = {
    ru:['Детали','Модель','Шаги','На главную','Страницы','Свойства'],
    en:['Parts','Model','Steps','Home','Pages','Properties'],
    be:['Дэталі','Мадэль','Крокі','На галоўную','Старонкі','Уласцівасці'],
    kk:['Бөлшектер','Модель','Қадамдар','Басты бет','Беттер','Қасиеттер'],
    'zh-Hans':['零件','模型','步骤','主页','页面','属性']
  };
  function update(){
    const t=labels[document.documentElement.lang]||labels.ru;
    const home=document.querySelector('header a.brand');
    home.title=t[3]; home.setAttribute('aria-label',t[3]);
    [...dock.children].forEach((el,i)=>{
      el.textContent = t[mode==='edit'?i:([4,1,5][i])];
      el.setAttribute('aria-pressed',String(el.dataset.panel===(panel.dataset.tray||'model')));
    });
    const exp=document.querySelector('header [data-act="export"]');
    exp.title=exp.textContent.trim();
  }
  function show(key){
    panel.dataset.tray=key; update();
    requestAnimationFrame(resizeView);
  }
  dock.addEventListener('click',e=>{
    const key=e.target.dataset.panel;
    if(key)show(panel.dataset.tray===key?'model':key);
  });
  document.addEventListener('click',e=>{
    if(e.target.closest('[data-mode],#shelf .tile:not(:disabled),#sequence [data-action]'))show('model');
  },true);
  document.addEventListener('keydown',e=>{if(e.key==='Escape')show('model')});
  new MutationObserver(update).observe(document.documentElement,{attributes:true,attributeFilter:['lang']});
  new MutationObserver(update).observe(document.body,{attributes:true,attributeFilter:['class']});
  update();
})();
(() => {
  try {
    if (localStorage.getItem('rm.account201')||!localStorage.getItem('rf-prefs')) {
      const t=localStorage.getItem('robomost.theme');
      prefs.light = t ? t==='light' : matchMedia('(prefers-color-scheme:light)').matches;
      updateColors();
    }
  } catch {}
  const cancel=document.createElement('button');
  cancel.id='rf-cancel'; cancel.hidden=true;
  document.getElementById('viewport').appendChild(cancel);
  function refreshCancel(){
    cancel.hidden=!(drag && drag.kind==='new');
    if(!cancel.hidden)cancel.textContent=({ru:'Убрать деталь из руки',en:'Cancel placement',be:'Скасаваць размяшчэнне',kk:'Орналастырудан бас тарту','zh-Hans':'取消放置'})[document.documentElement.lang]||'Esc';
  }
  cancel.addEventListener('click',()=>{cancelMove();refreshCancel()});
  document.addEventListener('click',()=>requestAnimationFrame(refreshCancel));
  document.addEventListener('keyup',refreshCancel);
})();
