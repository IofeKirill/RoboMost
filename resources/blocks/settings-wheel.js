(() => {
    'use strict';

    document.addEventListener('wheel', event => {
        const input = event.target;
        if (event.ctrlKey || !event.deltaY || !input.matches?.('input[type=number]:focus, input[type=range]:focus'))
            return;

        // Chromium steps focused numeric controls instead of scrolling their form.
        event.preventDefault();
        const scrollable = element => element.scrollHeight > element.clientHeight &&
            ['auto', 'scroll'].includes(getComputedStyle(element).overflowY);
        for (let parent = input.parentElement; parent; parent = parent.parentElement) {
            if (!scrollable(parent) && parent !== document.scrollingElement) continue;
            const unit = event.deltaMode === 2 ? parent.clientHeight : event.deltaMode === 1 ? 16 : 1;
            const before = parent.scrollTop;
            parent.scrollTop += event.deltaY * unit;
            if (parent.scrollTop !== before) break;
        }
    }, {passive: false, capture: true});
})();
