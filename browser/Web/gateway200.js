(() => {
 const card=document.querySelector('a.webmost');
 if(!card)return;
 const text={ru:['Открыть RoboMost в браузере','Программируй в браузере без установки и собирай роботов в RoboForma.'],en:['Open RoboMost in your browser','Program in your browser without installing anything and build robots in RoboForma.'],be:['Адкрыць RoboMost у браўзеры','Праграмуй у браўзеры без усталявання і збірай робатаў у RoboForma.'],kk:['RoboMost қолданбасын браузерде ашу','Ештеңе орнатпай браузерде бағдарлама жаз және RoboForma арқылы робот құрастыр.'],zh:['在浏览器中打开 RoboMost','无需安装，即可在浏览器中编程并使用 RoboForma 搭建机器人。']};
 const update=()=>{const v=text[document.documentElement.lang.split('-')[0]]||text.ru;
 card.setAttribute('aria-label',v[0]);const p=card.querySelector('p');if(p.textContent!==v[1])p.textContent=v[1]};
 new MutationObserver(update).observe(document.documentElement,{attributes:true,attributeFilter:['lang']});update()
})();
