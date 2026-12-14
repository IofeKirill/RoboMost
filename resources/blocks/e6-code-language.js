(() => {
    'use strict';
    globalThis.RoboMostE6CodeLanguage = (select, output, send, changed) => {
        let generation = 0, pending, result, timer;
        select.addEventListener('change', () => {
            pending = result = undefined;
            clearTimeout(timer);
            changed(select.value);
        });
        return {
            language: () => select.hidden ? 'python' : select.value,
            select(language) { select.value = ['c','cpp'].includes(language) ? language : 'python'; },
            display(source, revision, enabled, visible, hasErrors) {
                select.hidden = !enabled;
                if (!enabled || !visible || !['c','cpp'].includes(select.value) || hasErrors) {
                    pending = result = undefined;
                    clearTimeout(timer);
                    return false;
                }
                if (pending?.source !== source || pending?.revision !== revision) {
                    pending = {source, revision, id:String(++generation)};
                    const message = {type:'e6-preview', revision, requestId:pending.id};
                    result = undefined;
                    clearTimeout(timer);
                    timer = setTimeout(() => send(message), 0);
                }
                output.textContent = result?.error || result?.source || '';
                return true;
            },
            receive(message) {
                if (pending?.id !== message.requestId || !['c','cpp'].includes(select.value)) return;
                result = message;
                output.textContent = message.error || message.source || '';
            }
        };
    };
})();
