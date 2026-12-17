'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');

function web(language) {
    let observe;
    const element=(tag,attrs={})=>({tagName:tag,nodeType:1,closest:()=>false,attrs,
        getAttribute:k=>attrs[k]??null,setAttribute:(k,v)=>{attrs[k]=v},hasAttribute:k=>k in attrs});
    const context={location:{search:'?robomostLanguage='+language},URLSearchParams,Node:{ELEMENT_NODE:1,TEXT_NODE:3},
        NodeFilter:{SHOW_ELEMENT:1,SHOW_TEXT:4},document:{documentElement:element('HTML'),
        createTreeWalker:()=>({nextNode:()=>false})},MutationObserver:class{
            constructor(callback){observe=callback} observe(){} }};
    context.window=context;
    for(const file of ['web-catalog.js','web.js'])
        vm.runInNewContext(fs.readFileSync(require.resolve('../resources/i18n/'+file),'utf8'),context);
    return {element,observe,t:context.RoboMostLocalize};
}
test('English 3D editor strings, counters, all field names and dynamic optgroups after reopen',()=>{
    for(let i=0;i<2;i++){
        const {element,observe,t}=web('en');
        const presets=require('../resources/simulator3d/all-presets.json');
        for(const str of ['Выбери полигон…','Препятствия','Новый вариант ралли','Свободное поле','Открыть XML / поле…',
            'Сохранить поле…','Подложить изображение…','Белое поле','Ширина поля, м','Высота поля, м','Применить размер',
            'Камера','Линия','Лабиринты','Кегельринг','Большое путешествие','Командные','Линия и карточки',
            'Карандаш','Многоугольник','Куб','Карточка камеры','↶ Отменить','↷ Повторить','Привязка 1 см',
            ...presets.map(p=>p.title)])assert.doesNotMatch(t(str),/[А-Яа-яЁё]/,str);
        const group=element('OPTGROUP',{label:'Лабиринты'});
        observe([{type:'childList',addedNodes:[group]}]);
        assert.equal(group.attrs.label,t('Лабиринты'));
        group.attrs.label='Командные';
        observe([{type:'attributes',target:group}]);
        assert.equal(group.attrs.label,t('Командные'));
        const title={nodeType:3,parentElement:element('SPAN')};
        for(const count of [0,1,7,23]){
            title.data='Фигур '+count+' · предметов 2';
            observe([{type:'characterData',target:title}]);
            assert.equal(title.data,'Shapes '+count+' · objects 2');
        }
        const literal={nodeType:3,data:'Камера',parentElement:{closest:()=>true}};
        observe([{type:'characterData',target:literal}]);
        assert.equal(literal.data,'Камера');
    }
    assert.equal(web('ru').t,undefined);
});
