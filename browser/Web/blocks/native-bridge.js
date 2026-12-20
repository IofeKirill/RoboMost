/* Offline transport shared by WebView2, Qt WebEngine and visual test pages. */
(function(root) {
    'use strict';
    const listeners = new Set(), pendingIncoming = [], pendingOutgoing = [];
    const documentSession = new URLSearchParams(root.location?.search || '').get('robomostSession') || '';
    let transport = null;
    const native = {
        receive(message) {
            if (!message || typeof message !== 'object') return;
            if (!listeners.size) { pendingIncoming.push(message); return; }
            for (const listener of listeners) listener(message);
        },
        onMessage(listener) {
            listeners.add(listener);
            for (const message of pendingIncoming.splice(0)) listener(message);
            return () => listeners.delete(listener);
        },
        send(message) {
            message = {...message, documentSession};
            if (transport) transport(message);
            else if (native.embedded) pendingOutgoing.push(message);
            root.dispatchEvent(new CustomEvent('robomost-outgoing', {detail: message}));
        },
        embedded: window.parent!==window || !!(root.chrome?.webview || root.qt?.webChannelTransport)
    };
    function ready(send) {
        transport = send;
        for (const message of pendingOutgoing.splice(0)) send(message);
    }
    root.RoboMostNative = native;
    if (native.embedded)
        for (const control of document.querySelectorAll('[data-standalone-simulation]'))
            control.hidden = true;
    // Install before the renderer scripts: an early script/bootstrap failure
    // must leave the native loading page with an actionable error.
    root.addEventListener('error', event => {
        const element = event.target;
        const script = element?.tagName==='SCRIPT' && element.src ? element.src.split('/').pop().split('?')[0] : '';
        if (script) {
            if (!(root.location?.pathname || '').endsWith('/diagram.html') || /^(vex-|web\b|settings-wheel|ev3-diagram-splitters)/.test(script)) return;
            native.send({type:'error',fatal:true,message:'Блок-схема · '+script+' · '+(document.title||'RoboMost')});
            return;
        }
        if (!event.message) return;
        const file = (event.filename || '').split('/').pop().split('?')[0];
        const where = file ? ' (' + file + (event.lineno ? ':' + event.lineno : '') + ')' : '';
        native.send({type:'error', fatal:!root.RoboMostEditor,
            message:((root.location?.pathname || '').endsWith('/diagram.html')?'Блок-схема: ':'Блочный редактор: ') + event.message + where});
    },true);
    root.addEventListener('unhandledrejection', event => native.send({
        type:'error', fatal:!root.RoboMostEditor,
        message:'Блочный редактор: ' + String(event.reason?.message || event.reason || 'неизвестная ошибка')
    }));
    if(window.parent!==window){
        window.addEventListener('message',e=>{if(e.origin===location.origin && e.source===parent && e.data?.rmIn)native.receive(e.data.rmIn)});
        ready(payload=>parent.postMessage({rmOut:payload},location.origin));
    }else if (root.chrome?.webview) {
        root.chrome.webview.addEventListener('message', event => native.receive(event.data));
        ready(message => root.chrome.webview.postMessage(message));
    } else if (root.qt?.webChannelTransport) {
        const script = document.createElement('script');
        script.src = 'qrc:///qtwebchannel/qwebchannel.js';
        script.onload = () => new QWebChannel(root.qt.webChannelTransport, channel =>
            ready(message => channel.objects.robomostBridge.postMessage(JSON.stringify(message))));
        script.onerror = () => native.receive({type:'error', message:'Не удалось открыть канал блочного редактора.'});
        document.head.appendChild(script);
    }
})(globalThis);
