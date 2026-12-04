/* Workspace navigation for the original Scratch renderer. No generated code
 * participates here: the mini-map clones only the visible SVG block outlines. */
(function(root) {
    'use strict';
    root.RoboMostNavigation = function(workspace, B, layout) {
        const host = document.getElementById('workspace'), ns='http://www.w3.org/2000/svg';
        const toolbar=document.createElement('div');toolbar.className='blockNavigation';
        toolbar.setAttribute('role','toolbar');toolbar.setAttribute('aria-label','Навигация по блокам');
        const icons={undo:'<path d="M9 5 4 10l5 5M4 10h9a6 6 0 0 1 0 12"/>',redo:'<path d="m15 5 5 5-5 5m5-5h-9a6 6 0 0 0 0 12"/>',plus:'<circle cx="10" cy="10" r="6"/><path d="m15 15 6 6M7 10h6m-3-3v6"/>',minus:'<circle cx="10" cy="10" r="6"/><path d="m15 15 6 6M7 10h6"/>',fit:'<path d="M6 8h12M6 16h12"/>',map:'<path d="m3 19 5-12 5 12H3Zm10-3 4-12 5 15h-7"/>'};
        function button(id,title,icon,callback) {
            const item=document.createElement('button');item.type='button';item.id=id;item.title=title;item.setAttribute('aria-label',title);
            item.innerHTML='<svg viewBox="0 0 24 24" aria-hidden="true">'+icons[icon]+'</svg>';
            item.addEventListener('click',event=>{event.stopPropagation();callback();schedule();});toolbar.appendChild(item);return item;
        }
        const undo=button('blocksUndo','Отменить · Ctrl+Z','undo',()=>workspace.undo(false));
        const redo=button('blocksRedo','Вернуть · Ctrl+Y','redo',()=>workspace.undo(true));
        button('blocksZoomIn','Увеличить','plus',()=>workspace.zoomCenter(1));
        button('blocksZoomOut','Уменьшить','minus',()=>workspace.zoomCenter(-1));
        button('blocksZoomFit','Вписать программу','fit',()=>workspace.zoomToFit());
        const mapButton=button('blocksOverview','Обзор проекта','map',()=>setVisible(panel.hidden));
        const panel=document.createElement('section');panel.className='projectOverview';panel.id='projectOverview';panel.hidden=true;panel.setAttribute('aria-label','Обзор проекта');
        const title=document.createElement('div');title.className='overviewTitle';title.appendChild(document.createTextNode('Обзор проекта'));
        const close=document.createElement('button');close.type='button';close.title='Закрыть обзор';close.setAttribute('aria-label','Закрыть обзор');close.textContent='×';close.onclick=()=>setVisible(false);title.appendChild(close);
        const svg=document.createElementNS(ns,'svg');svg.setAttribute('aria-label','Миникарта программы');
        panel.append(title,svg);host.append(toolbar,panel);
        let scheduled=false, viewBox={x:0,y:0,width:1,height:1}, drag=null;
        function setVisible(value){panel.hidden=!value;mapButton.classList.toggle('active',value);mapButton.setAttribute('aria-pressed',String(value));schedule();}
        function visibleRectangle(){
            const rect=host.getBoundingClientRect(), palette=workspace.getFlyout();
            const left=(layout.prefs.category||180)+(palette?.isVisible()?palette.getWidth():0);
            return {left:Math.min(rect.left+left,rect.right-40),top:rect.top,right:rect.right-14,bottom:rect.bottom-14};
        }
        function pointInCanvas(x,y){
            const canvas=workspace.getCanvas(),matrix=canvas.getScreenCTM();if(!matrix)return {x:0,y:0};
            const point=canvas.ownerSVGElement.createSVGPoint();point.x=x;point.y=y;return point.matrixTransform(matrix.inverse());
        }
        function draw(){
            scheduled=false;
            undo.disabled=!workspace.undoStack_?.length;redo.disabled=!workspace.redoStack_?.length;
            const available=visibleRectangle(),rect=host.getBoundingClientRect();
            const left=Math.max(8,Math.min(available.left-rect.left+12,host.clientWidth-toolbar.offsetWidth-12));
            toolbar.style.left=left+'px';
            if(panel.hidden)return;
            if(!panel.dataset.moved)panel.style.left=Math.max(8,Math.min(left,host.clientWidth-panel.offsetWidth-8))+'px';
            const a=pointInCanvas(available.left,available.top),c=pointInCanvas(available.right,available.bottom),bounds=workspace.getBlocksBoundingBox();
            const minX=Math.min(bounds.width?bounds.x:a.x,a.x),minY=Math.min(bounds.height?bounds.y:a.y,a.y);
            const maxX=Math.max(bounds.width?bounds.x+bounds.width:c.x,c.x),maxY=Math.max(bounds.height?bounds.y+bounds.height:c.y,c.y);
            const margin=Math.max(maxX-minX,maxY-minY,80)*.055;
            viewBox={x:minX-margin,y:minY-margin,width:Math.max(1,maxX-minX+2*margin),height:Math.max(1,maxY-minY+2*margin)};
            svg.setAttribute('viewBox',[viewBox.x,viewBox.y,viewBox.width,viewBox.height].join(' '));
            svg.setAttribute('preserveAspectRatio','xMidYMid meet');
            svg.replaceChildren();
            const clone=workspace.getCanvas().cloneNode(true);clone.removeAttribute('transform');clone.style.pointerEvents='none';
            for(const item of clone.querySelectorAll('[id]'))item.removeAttribute('id');
            svg.appendChild(clone);
            const viewport=document.createElementNS(ns,'rect');viewport.classList.add('overviewViewport');
            viewport.setAttribute('x',a.x);viewport.setAttribute('y',a.y);viewport.setAttribute('width',Math.max(1,c.x-a.x));viewport.setAttribute('height',Math.max(1,c.y-a.y));viewport.style.pointerEvents='none';svg.appendChild(viewport);
        }
        function schedule(){if(!scheduled){scheduled=true;requestAnimationFrame(draw);}}
        function center(event){
            const matrix=svg.getScreenCTM();if(!matrix)return;
            const point=svg.createSVGPoint();point.x=event.clientX;point.y=event.clientY;
            const local=point.matrixTransform(matrix.inverse()),canvas=workspace.getCanvas(),target=canvas.ownerSVGElement.createSVGPoint();target.x=local.x;target.y=local.y;
            const actual=target.matrixTransform(canvas.getScreenCTM()),area=visibleRectangle();
            workspace.startDragMetrics=workspace.getMetrics();
            workspace.scroll(workspace.scrollX+(area.left+area.right)/2-actual.x,workspace.scrollY+(area.top+area.bottom)/2-actual.y);
            schedule();
        }
        svg.addEventListener('pointerdown',event=>{if(event.button!==0)return;event.preventDefault();svg.setPointerCapture(event.pointerId);center(event);});
        svg.addEventListener('pointermove',event=>{if(svg.hasPointerCapture(event.pointerId)){event.preventDefault();center(event);}});
        title.addEventListener('pointerdown',event=>{
            if(event.button!==0||event.target.closest('button'))return;
            event.preventDefault();const rect=panel.getBoundingClientRect(),base=host.getBoundingClientRect();
            drag={x:event.clientX,y:event.clientY,left:rect.left-base.left,top:rect.top-base.top};title.setPointerCapture(event.pointerId);panel.dataset.moved='true';
        });
        title.addEventListener('pointermove',event=>{
            if(!drag)return;event.preventDefault();panel.style.bottom='auto';
            panel.style.left=Math.max(0,Math.min(host.clientWidth-panel.offsetWidth,drag.left+event.clientX-drag.x))+'px';
            panel.style.top=Math.max(0,Math.min(host.clientHeight-panel.offsetHeight,drag.top+event.clientY-drag.y))+'px';
        });
        for(const name of ['pointerup','pointercancel','lostpointercapture'])title.addEventListener(name,()=>{drag=null;});
        document.addEventListener('keydown',event=>{if(event.key==='Escape'&&!panel.hidden){setVisible(false);event.preventDefault();}});
        workspace.addChangeListener(schedule);window.addEventListener('resize',schedule);host.addEventListener('pointerup',schedule);host.addEventListener('click',schedule);
        const interval=setInterval(()=>{if(!panel.hidden)schedule();},150);
        schedule();
        return {update:schedule,setVisible,dispose(){clearInterval(interval);toolbar.remove();panel.remove();}};
    };
})(globalThis);
