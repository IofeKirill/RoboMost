/* Pane preferences are separate from the robot program. */
(function(root){
'use strict';
root.RoboLayout = function(ws, B, vscode) {
    root.RoboMostBlockPlacement(ws, B);
    const $ = id => document.getElementById(id), clamp = (v,min,max) => Math.max(min,Math.min(max,v));
    let saved = {};
    try { saved = vscode?.getState?.()?.layout || JSON.parse(localStorage.getItem('robomost-blocks-layout') || '{}'); } catch {}
    const prefs = {category:180,palette:320,code:330,codeVisible:false,dark:true,blue:false,pinned:true,...saved};
    for(const key of ['category','palette','code']) if(!Number.isFinite(prefs[key])) prefs[key] = key === 'category' ? 180 : 330;
    function save(){try{if(vscode?.setState) vscode.setState({...vscode.getState?.(),layout:prefs});else localStorage.setItem('robomost-blocks-layout',JSON.stringify(prefs));}catch{}}
    const toolbox = ws.getToolbox(), flyout = ws.getFlyout();
    let effectivePalette = prefs.palette;
    // Keep the normal palette viewport, with a second clip rectangle for just
    // the card under the pointer. Removing the whole clip reveals every row.
    const paletteClip = flyout.clipRect_.parentNode;
    const hoverClip = B.utils.createSvgElement('rect',{width:0,height:0},paletteClip);
    let hoveredBlock = null;
    function clearHover(){hoveredBlock=null;hoverClip.setAttribute('width',0);hoverClip.setAttribute('height',0);}
    function revealBlock(block){
        if(block===hoveredBlock)return;
        clearHover();
        const root=block?.getSvgRoot(),workspaceRoot=flyout.getWorkspace().svgGroup_;
        if(!root)return;
        const bounds=root.getBoundingClientRect(),matrix=workspaceRoot.getScreenCTM();
        if(!matrix)return;
        const point=ws.getParentSvg().createSVGPoint();
        point.x=bounds.left;point.y=bounds.top;
        const start=point.matrixTransform(matrix.inverse());
        point.x=bounds.right;point.y=bounds.bottom;
        const end=point.matrixTransform(matrix.inverse());
        const top=Math.max(0,start.y-2),bottom=Math.min(flyout.height_,end.y+2);
        if(end.x<=effectivePalette||bottom<=top)return;
        hoveredBlock=block;
        hoverClip.setAttribute('x',0);hoverClip.setAttribute('y',top);
        hoverClip.setAttribute('width',Math.ceil(end.x+2));hoverClip.setAttribute('height',bottom-top);
    }
    flyout.svgGroup_.addEventListener('mousemove',event=>{
        if(event.buttons){clearHover();return;}
        const block=flyout.getWorkspace().getTopBlocks(false).find(block=>block.getSvgRoot()?.contains(event.target)||block.flyoutRect_===event.target);
        revealBlock(block);
    });
    flyout.svgGroup_.addEventListener('mouseleave',clearHover);
    flyout.svgGroup_.addEventListener('wheel',clearHover);
    flyout.svgGroup_.addEventListener('mousedown',clearHover);
    const originalHide=flyout.hide;
    flyout.hide=function(){clearHover();return originalHide.call(this);};
    flyout.getWidth = () => effectivePalette;
    const originalSetPin = flyout.setPin;
    flyout.setPin = function(value){originalSetPin.call(this,value);prefs.pinned=!!value;apply();save();};
    flyout.ispin = prefs.pinned;
    flyout.position = function() {
        if(!this.isVisible()) return;
        const m = this.targetWorkspace_.getMetrics(); if(!m) return;
        this.width_ = this.getWidth(); this.height_ = Math.max(0,m.viewHeight);
        this.setBackgroundPath_(this.width_,this.height_);
        this.svgGroup_.setAttribute('width',this.width_); this.svgGroup_.setAttribute('height',this.height_);
        this.svgGroup_.style.overflow='visible';
        this.workspace_.svgGroup_.setAttribute('clip-path','url(#'+paletteClip.id+')');
        this.clipRect_.setAttribute('width',Math.max(0,this.width_-this.SCROLLBAR_PADDING));
        this.clipRect_.setAttribute('height',this.height_);
        B.utils.setCssTransform(this.svgGroup_,`translate(${categoryWidth()}px,0px)`);
        if(this.scrollbar_){this.scrollbar_.setOrigin(categoryWidth(),0);this.scrollbar_.resize();}
        this.svgGroup_.style.opacity=1;
    };
    const mobile=()=>document.documentElement.classList.contains('compact');
    const library=()=>document.documentElement.dataset.drawer==='library';
    function categoryWidth(){return mobile()?Math.min(140,Math.ceil(innerWidth*.33)):prefs.category}
    function apply(){
        clearHover();
        prefs.category=clamp(prefs.category,130,300); prefs.palette=clamp(prefs.palette,200,800);prefs.code=clamp(prefs.code,200,900);
        document.documentElement.style.setProperty('--category-width',prefs.category+'px');
        document.documentElement.style.setProperty('--code-width',prefs.code+'px');
        const available = $('workspace').clientWidth || 900;
        effectivePalette = mobile()?Math.min(370,available-categoryWidth()):clamp(prefs.palette, 200, Math.max(200, available-prefs.category-200));
        if(mobile()){
            document.documentElement.style.setProperty('--category-width',categoryWidth()+'px');
            flyout.ispin=false;
        }else flyout.ispin=prefs.pinned;
        document.documentElement.style.setProperty('--palette-width',effectivePalette+'px');
        document.documentElement.style.setProperty('--nav-left',(prefs.category+(flyout.isVisible()?effectivePalette:0)+12)+'px');
        const canvasWidth=available-prefs.category-(flyout.isVisible()?effectivePalette:0);
        const actionsWidth=document.querySelector('.actionToolbar')?.offsetWidth||216;
        const navigationWidth=document.querySelector('.blockNavigation')?.offsetWidth||251;
        document.documentElement.style.setProperty('--nav-bottom',canvasWidth<actionsWidth+navigationWidth+36?'82px':'18px');
        document.body.classList.toggle('code-hidden',!prefs.codeVisible);
        document.body.classList.toggle('dark',!!prefs.dark);
        document.body.dataset.accent = prefs.blue ? 'blue' : 'green';
        $('codePane').hidden=!prefs.codeVisible; $('codeResize').hidden=!prefs.codeVisible;
        $('toggleCode').classList.toggle('active',prefs.codeVisible);$('toggleCode').setAttribute('aria-pressed',String(prefs.codeVisible));
        $('toggleTheme').textContent=prefs.dark ? 'Светлая тема' : 'Тёмная тема';
        toolbox.width=mobile()?0:prefs.category+(flyout.getPin()?effectivePalette:0);
        toolbox.HtmlDiv.style.width=categoryWidth()+'px';
        $('categoryResize').style.left=(prefs.category-3)+'px';
        $('paletteResize').style.left=(prefs.category+effectivePalette-3)+'px';
        $('paletteResize').hidden=!flyout.isVisible();
        const styles = getComputedStyle(document.body);
        const color = name => styles.getPropertyValue(name).trim();
        Object.assign(B.Colours, {workspace:color('--canvas'), flyout:color('--flyout'), toolbox:color('--surface'),
            toolboxText:color('--text'), scrollbar:color('--scrollbar')});
        const pattern=ws.grid_?.gridPattern_;
        if(pattern) for(const line of pattern.querySelectorAll('line'))line.setAttribute('stroke',color('--grid'));
        B.svgResize(ws); flyout.position(); ws.resizeContents?.();
    }
    function handle(id,key,direction=1){
        const el=$(id);let drag;
        el.onpointerdown=e=>{if(e.button!==0)return;e.preventDefault();e.stopPropagation();ws.cancelCurrentGesture?.();drag={x:e.clientX,width:prefs[key]};el.setPointerCapture?.(e.pointerId);document.body.classList.add('resizing');};
        el.onpointermove=e=>{if(!drag)return;prefs[key]=drag.width+direction*(e.clientX-drag.x);apply();};
        function done(){if(!drag)return;drag=null;document.body.classList.remove('resizing');save();}
        el.onpointerup=done;el.onpointercancel=done;el.onlostpointercapture=done;
        el.setAttribute('aria-valuenow',String(prefs[key]));
        el.onkeydown=e=>{if(!['ArrowLeft','ArrowRight'].includes(e.key))return;e.preventDefault();prefs[key]+=(e.key==='ArrowRight'?16:-16)*direction;apply();save();};
    }
    handle('categoryResize','category');handle('paletteResize','palette');handle('codeResize','code',-1);
    function toggleCode(){prefs.codeVisible=!prefs.codeVisible;apply();save();}
    $('toggleCode').onclick=toggleCode;$('closeCode').onclick=()=>{prefs.codeVisible=false;apply();save();};
    $('toggleTheme').onclick=()=>{prefs.dark=!prefs.dark;apply();save();globalThis.RoboMostNative?.send({type:'theme-toggle'});};
    // A tap on a flyout block must work even when the palette spans the viewport.
    let pendingTap=null;
    const findSource=target=>flyout.getWorkspace().getTopBlocks(false).find(b=>b.getSvgRoot()?.contains(target)||b.flyoutRect_===target);
    document.addEventListener('pointerdown',e=>{
        pendingTap=null;
        if(!mobile()||!library()||e.pointerType!=='touch'||!e.isPrimary)return;
        const source=findSource(e.target);
        if(!source||source.disabled||source.isShadow())return;
        pendingTap={id:e.pointerId,x:e.clientX,y:e.clientY,source,total:ws.getAllBlocks(false).length}
    },true);
    document.addEventListener('pointermove',e=>{
        if(e.pointerId===pendingTap?.id&&Math.hypot(e.clientX-pendingTap.x,e.clientY-pendingTap.y)>9)pendingTap=null
    },true);
    document.addEventListener('pointercancel',()=>pendingTap=null,true);
    document.addEventListener('pointerup',e=>{
        if(e.pointerId!==pendingTap?.id)return;
        const {source,total,x,y}=pendingTap;pendingTap=null;
        if(Math.hypot(e.clientX-x,e.clientY-y)>9)return;
        const xml=B.Xml.blockToDom(source,true);
        setTimeout(()=>{
            if(!library()||!mobile()||!ws.getCanvas()||ws.getAllBlocks(false).length!==total||ws.isDragging())return;
            const bounds=ws.getParentSvg().getBoundingClientRect(),matrix=ws.getCanvas().getScreenCTM();
            if(!matrix)return;
            xml.setAttribute('x',Math.round((bounds.left+18-matrix.e)/matrix.a));
            xml.setAttribute('y',Math.round((bounds.top+Math.min(170,bounds.height*.4)-matrix.f)/matrix.d));
            parent.document.getElementById('mobileDock')?.querySelector('[data-panel=""]')?.click();
            flyout.hide();ws.paste(xml)
        },70);
    },true);

    let wasMobile=false;
    function adapt(){
        if(mobile()){
            if(!wasMobile)prefs.codeVisible=false;
            wasMobile=true;
            if(!library())flyout.hide()
        }else wasMobile=false;
        apply()
    }
    const observer=new MutationObserver(adapt);
    observer.observe(document.documentElement,{attributes:true,attributeFilter:['class','data-drawer']});
    ws.addChangeListener(e=>{
        if(mobile()&&library()&&(e.type===B.Events.BLOCK_CREATE||e.type==="create")&&e.recordUndo!==false)
            parent.document.getElementById('mobileDock')?.querySelector('[data-panel=""]')?.click()
    });
    adapt();
    function setTheme(dark, blue = prefs.blue) {
        prefs.dark = !!dark;
        prefs.blue = !!blue;
        apply();
        save();
    }
    return {apply,prefs,setTheme,setDark:setTheme,setCodeVisible(value){prefs.codeVisible=!!value;apply();save();}};
};
})(globalThis);
