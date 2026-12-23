(() => {
    'use strict';

    const language = new URLSearchParams(location.search).get('robomostLanguage')||localStorage.getItem('rm.lang');
    const messages = window.RoboMostTranslations?.[language];
    if (!messages) return;
    messages["Координатная сетка"] = {"en": "Coordinate grid", "be": "Каардынатная сетка", "kk": "Координаталық тор", "zh-Hans": "坐标网格"}[language] || "Координатная сетка";

    document.documentElement.lang = language;
    const isRussian = /[А-Яа-яЁё]/;
    const slot = /(%(?:L?\d{1,2}|n))/g;
    const escapeRegExp = part => part.replace(/[.*+?^$\{\}()|[\]\\]/g, '\\$&');
    const patterns = [];
    for (const [source, translated] of Object.entries(messages)) {
        const parts = source.split(slot);
        if (parts.length < 3 || parts.join('').replace(slot, '').length < 9 || source.includes('\n')) continue;
        const fields = [];
        const fragments = parts.map((part, index) => {
            if (index % 2 === 0) return escapeRegExp(part);
            fields.push(part);
            return '(.+?)';
        });
        patterns.push({expression: new RegExp('^' + fragments.join('') + '$'), translated, fields, size: source.length});
    }
    patterns.sort((a, b) => b.size - a.size);

    const renderedTexts=new Set(Object.values(messages));
    const translatedText = (value) => {
        if(typeof value==='string' && renderedTexts.has(value.trim()) && !Object.hasOwn(messages,value.trim()))return value;
        if (typeof value !== 'string' || value.length > 5000 || !isRussian.test(value)) return value;
        return value.replace(/^(\s*)([\s\S]*?)(\s*)$/, (original, before, body, after) => {
            if (Object.hasOwn(messages, body)) return before + messages[body] + after;
            const unit = body.match(/^(-?\d+(?:[.,]\d+)?\s+)(мс|с|град\/с|мм|см|мм\/с)$/u);
            if (unit && Object.hasOwn(messages, unit[2])) return before + unit[1] + messages[unit[2]] + after;

            for (const {expression, translated, fields} of patterns) {
                const match = body.match(expression);
                if (!match) continue;
                return before + translated.replace(slot, (field) => {
                    const index = fields.indexOf(field);
                    return index < 0 ? field : match[index + 1];
                }) + after;
            }
            return original;
        });
    };

    window.RoboMostLocalize = translatedText;

    const attrs = ['title', 'aria-label', 'placeholder', 'alt', 'label'];
    const protectedElements = 'script,style,pre:not(#log):not(#sendStatus),code,textarea,#last,#console,.cm-editor,#found,#sendName,[contenteditable],.monaco-editor,[data-locale="literal"]';
    const localize = (node) => {
        if (node.nodeType === Node.TEXT_NODE) {
            const parent = node.parentElement;
            if (!parent || parent.closest(protectedElements)) return;
            const value = translatedText(node.data);
            if (value === node.data || node.rmTranslated === node.data) return;
            node.rmTranslated=value;
            if (parent.tagName === 'OPTION' && !parent.hasAttribute('value')) parent.value = parent.value;
            node.data = value;
        } else if (node.nodeType === Node.ELEMENT_NODE && !node.closest(protectedElements)) {
            for (const attribute of attrs) {
                if (attribute === 'label' && !['OPTGROUP','OPTION'].includes(node.tagName)) continue;
                const current = node.getAttribute(attribute);
                const rendered = translatedText(current);
                if (rendered !== current) node.setAttribute(attribute, rendered);
            }
        }
    };

    const subtree = root => {
        localize(root);
        const walker = document.createTreeWalker(root, NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT);
        while (walker.nextNode()) localize(walker.currentNode);
    };

    const updateBlockly = () => {
        const labels = window.Blockly?.Msg;
        if (!labels) return;
        for (const key of Object.keys(labels)) labels[key] = translatedText(labels[key]);
    };

    const start = () => {
        subtree(document.documentElement);
        updateBlockly();
        const observer = new MutationObserver(records => {
            for (const record of records) {
                if (record.type === 'childList') for (const node of record.addedNodes) subtree(node);
                else localize(record.target);
            }
        });
        observer.observe(document.documentElement, {
            attributes: true,
            attributeFilter: attrs,
            characterData: true,
            childList: true,
            subtree: true
        });
    };

    if (window.CanvasRenderingContext2D) {
        for (const method of ['fillText', 'strokeText', 'measureText']) {
            const prototype = CanvasRenderingContext2D.prototype;
            const original = prototype[method];
            prototype[method] = function (text, ...args) {
                return original.call(this, translatedText(text), ...args);
            };
        }
    }
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start, {once: true});
    else start();
})();
