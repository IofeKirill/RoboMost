(function (root, factory) {
    'use strict';
    const api = factory();
    if (typeof module === 'object' && module.exports) module.exports = api;
    if (root) root.ZMRobotScreen = api;
})(typeof globalThis === 'object' ? globalThis : this, function () {
    'use strict';

    // Screen and hit regions are measured on the unchanged supplied pictures.
    // Only E6's logical dimensions are confirmed by the native SDK; the other
    // profiles use compatible logical canvases until their pixel counts are known.
    const PROFILES = {
        E6: {image:'controller-e6.png', imageWidth:960, imageHeight:1280, width:240, height:320,
            screen:[249,212,465,595], buttons:{left:[286,994,121,77],center:[400,966,167,130],right:[561,994,123,77]}},
        E7: {image:'controller-e7.png', imageWidth:398, imageHeight:607, width:240, height:320,
            screen:[75,82,248,319], buttons:{left:[80,482,59,44],center:[169,473,60,61],right:[258,482,61,44]}},
        M6: {image:'controller-m6.png', imageWidth:1080, imageHeight:1080, width:320, height:240,
            screen:[180,130,707,545], buttons:{left:[214,763,143,92],center:[446,714,176,141],right:[711,763,144,92]}}
    };
    const KEYS = ['left','center','right'];
    const LABELS = {left:'Левая кнопка',center:'Центральная кнопка',right:'Правая кнопка'};
    const FONT_HEIGHT = [16,32,64,128,256];
    const clamp = (value, min, max) => Math.max(min, Math.min(max, value));
    const finite = (value, fallback = 0) => Number.isFinite(Number(value)) ? Number(value) : fallback;
    const controllerName = name => Object.hasOwn(PROFILES, name) ? name : 'E6';

    function rgb565(value) {
        const v = clamp(Math.round(finite(value)), 0, 65535);
        const r = (v >>> 11) & 31, g = (v >>> 5) & 63, b = v & 31;
        return '#' + [(r << 3) | (r >>> 2), (g << 2) | (g >>> 4), (b << 3) | (b >>> 2)]
            .map(channel => channel.toString(16).padStart(2, '0')).join('');
    }
    function cells(character) {
        const c = character.codePointAt(0);
        if (/\p{Mark}/u.test(character)) return 0;
        return c >= 0x1100 && (c <= 0x115f || c === 0x2329 || c === 0x232a ||
            c >= 0x2e80 && c <= 0xa4cf || c >= 0xac00 && c <= 0xd7a3 ||
            c >= 0xf900 && c <= 0xfaff || c >= 0xfe10 && c <= 0xfe6f ||
            c >= 0xff01 && c <= 0xff60 || c >= 0xffe0 && c <= 0xffe6 ||
            c >= 0x1f300) ? 2 : 1;
    }

    function mount(container, options = {}) {
        if (!container?.ownerDocument) throw new TypeError('Нужен контейнер экрана робота.');
        const document = container.ownerDocument, view = document.defaultView;
        const onInput = typeof options.onInput === 'function' ? options.onInput : function () {};
        const host = document.createElement('div');host.className = 'robot-screen-widget';
        const stage = document.createElement('div');stage.className = 'robot-screen-stage';
        stage.setAttribute('role','group');
        const image = document.createElement('img');image.className = 'robot-screen-controller';image.draggable = false;
        const canvas = document.createElement('canvas');canvas.className = 'robot-screen-canvas';
        canvas.setAttribute('aria-label','Цветной экран робота');canvas.tabIndex = 0;
        let context = canvas.getContext('2d');
        if (!context) throw Error('Не удалось открыть экран робота.');
        stage.append(image,canvas);host.append(stage);container.replaceChildren(host);

        let controller, font = 0, foreground = 65535, background = 0, epoch = 0;
        let queued = 0, queue = Promise.resolve(), destroyed = false;
        const sources = new Map(KEYS.map(key => [key, new Set()]));
        const buttons = new Map();
        let touchPointer = null, touch = {pressed:false,x:0,y:0};
        const removers = [];
        const listen = (element, name, callback, settings) => {
            element.addEventListener(name, callback, settings);
            removers.push(() => element.removeEventListener(name, callback, settings));
        };
        const pointerId = event => event.pointerId == null ? 'mouse' : String(event.pointerId);
        const emit = input => {if (!destroyed) onInput(input);};
        function pressed(key, source, value) {
            const set = sources.get(key), previous = set.size > 0;
            if (value) set.add(source);else set.delete(source);
            const current = set.size > 0, button = buttons.get(key);
            button.classList.toggle('pressed', current);button.setAttribute('aria-pressed', String(current));
            if (previous !== current) emit({button:key,pressed:current});
        }
        function releasePointer(event) {
            const source = 'pointer:' + pointerId(event);
            for (const key of KEYS) pressed(key, source, false);
            if (touchPointer === pointerId(event)) releaseTouch();
        }
        function releaseTouch() {
            touchPointer = null;
            if (touch.pressed) {touch = {...touch, pressed:false};emit({touch:{...touch}});}
        }
        function releaseAll() {
            for (const key of KEYS) {
                const set = sources.get(key), wasPressed = set.size > 0;set.clear();
                const button = buttons.get(key);button.classList.remove('pressed');button.setAttribute('aria-pressed','false');
                if (wasPressed) emit({button:key,pressed:false});
            }
            releaseTouch();
        }
        for (const key of KEYS) {
            const button = document.createElement('button');button.type = 'button';button.className = 'robot-screen-button';
            button.dataset.controllerButton = key;button.setAttribute('aria-label', LABELS[key]);button.setAttribute('aria-pressed','false');
            button.title = LABELS[key];buttons.set(key, button);stage.append(button);
            listen(button, 'pointerdown', event => {
                if (event.button != null && event.button !== 0) return;
                event.preventDefault();button.focus({preventScroll:true});
                try {button.setPointerCapture?.(event.pointerId);} catch (_) {}
                pressed(key, 'pointer:' + pointerId(event), true);
            });
            listen(button, 'pointerup', releasePointer);listen(button, 'pointercancel', releasePointer);listen(button, 'lostpointercapture', releasePointer);
            listen(button, 'keydown', event => {
                if (![' ','Enter','Spacebar'].includes(event.key)) return;
                event.preventDefault();pressed(key, 'key:' + event.key, true);
            });
            listen(button, 'keyup', event => {
                if (![' ','Enter','Spacebar'].includes(event.key)) return;
                event.preventDefault();pressed(key, 'key:' + event.key, false);
            });
            listen(button, 'blur', () => {for (const source of [...sources.get(key)])if (source.startsWith('key:')) pressed(key, source, false);});
        }
        const coordinates = event => {
            const box = canvas.getBoundingClientRect();
            return {x:clamp(Math.floor((event.clientX - box.left) / (box.width || 1) * canvas.width), 0, canvas.width - 1),
                y:clamp(Math.floor((event.clientY - box.top) / (box.height || 1) * canvas.height), 0, canvas.height - 1)};
        };
        listen(canvas, 'pointerdown', event => {
            if (event.button != null && event.button !== 0 || touchPointer !== null) return;
            event.preventDefault();canvas.focus({preventScroll:true});touchPointer = pointerId(event);
            try {canvas.setPointerCapture?.(event.pointerId);} catch (_) {}
            touch = {pressed:true,...coordinates(event)};emit({touch:{...touch}});
        });
        listen(canvas, 'pointermove', event => {
            if (touchPointer !== pointerId(event)) return;
            const next = coordinates(event);if (next.x === touch.x && next.y === touch.y) return;
            touch = {pressed:true,...next};emit({touch:{...touch}});
        });
        listen(canvas, 'pointerup', releasePointer);listen(canvas, 'pointercancel', releasePointer);listen(canvas, 'lostpointercapture', releasePointer);
        listen(document, 'pointerup', releasePointer);listen(document, 'pointercancel', releasePointer);
        if (view) listen(view, 'blur', releaseAll);
        listen(document, 'visibilitychange', () => {if (document.hidden) releaseAll();});

        function position(element, rect, profile) {
            const [x,y,w,h] = rect;
            Object.assign(element.style, {left:100*x/profile.imageWidth+'%', top:100*y/profile.imageHeight+'%',
                width:100*w/profile.imageWidth+'%', height:100*h/profile.imageHeight+'%'});
        }
        function resize(width, height) {
            width = clamp(Math.round(finite(width, 240)), 1, 1024);height = clamp(Math.round(finite(height, 320)), 1, 1024);
            if (canvas.width !== width) canvas.width = width;if (canvas.height !== height) canvas.height = height;
            context = canvas.getContext('2d');context.imageSmoothingEnabled = false;
        }
        function clear(color) {
            background = clamp(Math.round(finite(color)), 0, 65535);
            context.save();context.globalCompositeOperation = 'source-over';context.fillStyle = rgb565(background);
            context.fillRect(0,0,canvas.width,canvas.height);context.restore();
        }
        function reset(color = 0) {
            ++epoch;queued = 0;queue = Promise.resolve();releaseAll();font = 0;foreground = 65535;clear(color);
        }
        function setController(value) {
            const next = controllerName(value);if (controller === next) return;
            controller = next;const profile = PROFILES[controller];
            host.dataset.controller = controller;
            stage.style.aspectRatio = profile.imageWidth + ' / ' + profile.imageHeight;
            stage.setAttribute('aria-label','Контроллер ' + controller + ': экран и кнопки');
            image.alt = 'Контроллер ' + controller;
            const base = new URL(options.assetsBase || './', document.baseURI);
            if (!base.pathname.endsWith('/')) base.pathname += '/';image.src = new URL(profile.image, base).href;
            position(canvas, profile.screen, profile);
            for (const key of KEYS) position(buttons.get(key), profile.buttons[key], profile);
            resize(profile.width, profile.height);reset();
        }
        function drawText(command) {
            const selectedFont = clamp(Math.round(finite(command.font, font)),0,4), height = FONT_HEIGHT[selectedFont], unit = height / 2;
            const initialX = finite(command.x), initialY = command.y == null && command.row != null ? (finite(command.row,1)-1)*height : finite(command.y);
            const text = String(command.text ?? '').slice(0,16384), color = command.fg ?? foreground, bg = command.bg ?? background;
            foreground = clamp(Math.round(finite(color,65535)),0,65535);
            context.save();context.font = height + 'px monospace';context.textBaseline = 'top';context.textAlign = 'left';
            const lines = text.split('\n');let y = initialY;
            for (const line of lines) {
                const width = [...line].reduce((n,c) => n + cells(c)*unit,0);
                if (!command.transparent) {context.fillStyle = rgb565(bg);context.fillRect(initialX,y,width,height);}
                context.fillStyle = rgb565(color);let x = initialX;
                for (const character of line) {
                    const count = cells(character), advance = count*unit;
                    if (x < canvas.width && x+advance > 0 && y < canvas.height && y+height > 0) context.fillText(character,x,y,advance || unit);
                    x += advance;
                }
                y += height;if (y >= canvas.height && initialY >= 0) break;
            }
            context.restore();
        }
        function execute(command) {
            if (!command || typeof command !== 'object') return;
            switch (command.op) {
                case 'clear':
                    if (command.width != null || command.height != null) resize(command.width ?? canvas.width,command.height ?? canvas.height);
                    clear(command.color ?? 0);break;
                case 'font':font = clamp(Math.round(finite(command.size)),0,4);break;
                case 'text':drawText(command);break;
                case 'dot':context.fillStyle = rgb565(command.color);context.fillRect(finite(command.x),finite(command.y),1,1);break;
                case 'circle':
                    context.save();context.beginPath();context.arc(finite(command.x),finite(command.y),Math.max(0,finite(command.radius)),0,Math.PI*2);
                    context.fillStyle = context.strokeStyle = rgb565(command.color);context.lineWidth = Math.max(1,finite(command.lineWidth,1));
                    if (command.fill !== false) context.fill();else context.stroke();context.restore();break;
                case 'line':
                    context.save();context.beginPath();context.moveTo(finite(command.x1)+.5,finite(command.y1)+.5);context.lineTo(finite(command.x2)+.5,finite(command.y2)+.5);
                    context.strokeStyle = rgb565(command.color);context.lineWidth = Math.max(1,finite(command.width,1));context.stroke();context.restore();break;
                case 'rect':
                    context.save();context.fillStyle = context.strokeStyle = rgb565(command.color);context.lineWidth = Math.max(1,finite(command.lineWidth,1));
                    if (command.fill !== false) context.fillRect(finite(command.x),finite(command.y),finite(command.width),finite(command.height));
                    else context.strokeRect(finite(command.x)+.5,finite(command.y)+.5,finite(command.width),finite(command.height));
                    context.restore();break;
            }
        }
        function drawPicture(command, token) {
            return new Promise(resolve => {
                const source = command.data || command.src;
                if (!view?.Image || typeof source !== 'string' || !source.startsWith('data:image/')) return resolve();
                const picture = new view.Image();picture.onload = () => {
                    if (!destroyed && token === epoch) {
                        const factor = 2 ** clamp(Math.round(finite(command.scale)),0,3);
                        context.drawImage(picture,finite(command.x),finite(command.y),picture.width/factor,picture.height/factor);
                    }
                    resolve();
                };picture.onerror = () => resolve();picture.src = source;
            });
        }
        function apply(message) {
            if (destroyed || message == null) return Promise.resolve();
            if (Array.isArray(message)) {for (const command of message) apply(command);return queue;}
            const command = message.command || (message.op ? message : {op:'text',row:message.row ?? 1,text:message.text ?? '',fg:message.fg,bg:message.bg,font:message.font});
            if (command.op === 'picture' || queued > 0) {
                const token = epoch;++queued;
                queue = queue.then(() => {
                    if (destroyed || token !== epoch) return;
                    return command.op === 'picture' ? drawPicture(command,token) : execute(command);
                }).finally(() => {if (token === epoch) --queued;});
                return queue;
            }
            execute(command);return Promise.resolve();
        }
        function snapshot() {
            return {version:1,controller,width:canvas.width,height:canvas.height,font,foreground,background,
                pixels:new Uint8ClampedArray(context.getImageData(0,0,canvas.width,canvas.height).data)};
        }
        function restore(state) {
            if (!state || state.version !== 1 || !state.pixels || !Number.isInteger(state.width) || !Number.isInteger(state.height) ||
                state.width < 1 || state.width > 1024 || state.height < 1 || state.height > 1024 || state.pixels.length !== state.width*state.height*4) return false;
            setController(state.controller);reset(state.background ?? 0);resize(state.width,state.height);
            const pixels = context.createImageData(canvas.width,canvas.height);pixels.data.set(state.pixels);context.putImageData(pixels,0,0);
            font = clamp(Math.round(finite(state.font)),0,4);foreground = finite(state.foreground,65535);background = finite(state.background);return true;
        }
        function destroy() {if (destroyed) return;releaseAll();destroyed = true;++epoch;for (const remove of removers) remove();host.remove();}

        setController(options.controller || 'E6');
        return {setController,apply,reset,releaseAll,destroy,snapshot,restore,flush:() => queue,canvas,element:host};
    }

    return {mount,rgb565,profiles:PROFILES};
});
