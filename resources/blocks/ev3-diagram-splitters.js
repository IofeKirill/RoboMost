(function () {
    'use strict';

    const savePrefix = 'robomost.layout.';
    for (const handle of document.querySelectorAll('[data-resize-panel]')) {
        const {resizePanel, resizeContainer, resizeAxis, resizeSide, resizeProperty, resizeKey} = handle.dataset;
        const panel = document.getElementById(resizePanel);
        const container = document.getElementById(resizeContainer);
        if (!panel || !container) continue;

        const horizontal = resizeAxis === 'x';
        const dimension = horizontal ? 'width' : 'height';
        const direction = resizeSide === 'end' ? -1 : 1;
        const dragClass = horizontal ? 'resizing-horizontal-panel' : 'resizing-vertical-panel';
        const separateCode = handle.hasAttribute('data-resize-code');
        let drag = null;
        let pending = 0;

        function measure(element) {
            return element.getBoundingClientRect()[dimension];
        }

        function limits() {
            const max = Math.max(0, Math.floor(measure(container) - measure(handle) - Number(handle.dataset.resizeOtherMin)));
            return {min: Math.min(Number(handle.dataset.resizeMin), max), max};
        }

        function key() {
            return savePrefix + resizeKey + (separateCode && document.body.classList.contains('show-code') ? '.code' : '');
        }

        function readPreference() {
            try {
                const saved = localStorage.getItem(key());
                return saved !== null && Number.isFinite(Number(saved)) ? Number(saved) : null;
            } catch {
                return null;
            }
        }

        function storePreference(value) {
            try {
                if (value === null) localStorage.removeItem(key());
                else localStorage.setItem(key(), String(value));
            } catch {
                // Resizing works without browser storage.
            }
        }

        let preferred = readPreference();

        function render() {
            if (!measure(handle)) return;
            const {min, max} = limits();
            if (preferred === null) container.style.removeProperty(resizeProperty);
            else container.style.setProperty(resizeProperty, Math.round(Math.max(min, Math.min(max, preferred))) + 'px');
            handle.setAttribute('aria-valuemin', min);
            handle.setAttribute('aria-valuemax', max);
            handle.setAttribute('aria-valuenow', Math.round(measure(panel)));
        }

        function scheduleRender() {
            if (pending) return;
            pending = requestAnimationFrame(() => {
                pending = 0;
                render();
            });
        }

        function coordinate(event) {
            return horizontal ? event.clientX : event.clientY;
        }

        handle.addEventListener('pointerdown', event => {
            if (!event.isPrimary || event.button !== 0) return;
            event.preventDefault();
            handle.focus({preventScroll:true});
            drag = {id:event.pointerId, coordinate:coordinate(event), size:measure(panel), moved:false};
            handle.setPointerCapture(event.pointerId);
            document.documentElement.classList.add(dragClass);
        });
        handle.addEventListener('pointermove', event => {
            if (!drag || event.pointerId !== drag.id) return;
            const difference = (coordinate(event) - drag.coordinate) * direction;
            if (!drag.moved && Math.abs(difference) < 2) return;
            drag.moved = true;
            const {min, max} = limits();
            preferred = Math.max(min, Math.min(max, drag.size + difference));
            render();
        });
        handle.addEventListener('lostpointercapture', () => {
            if (drag?.moved) storePreference(preferred);
            drag = null;
            document.documentElement.classList.remove(dragClass);
        });

        handle.addEventListener('keydown', event => {
            const decrease = horizontal ? 'ArrowLeft' : 'ArrowUp';
            const increase = horizontal ? 'ArrowRight' : 'ArrowDown';
            const {min, max} = limits();
            const step = event.shiftKey ? 40 : 12;
            let value;
            if (event.key === 'Home') value = min;
            else if (event.key === 'End') value = max;
            else if (event.key === decrease) value = measure(panel) - step * direction;
            else if (event.key === increase) value = measure(panel) + step * direction;
            else return;
            event.preventDefault();
            preferred = Math.max(min, Math.min(max, value));
            render();
            storePreference(preferred);
        });

        handle.addEventListener('dblclick', () => {
            preferred = null;
            render();
            storePreference(preferred);
        });

        if (separateCode) {
            let latestKey = key();
            new MutationObserver(() => {
                if (latestKey === key()) return;
                latestKey = key();
                preferred = readPreference();
                render();
            }).observe(document.body, {attributes:true, attributeFilter:['class']});
        }
        new ResizeObserver(scheduleRender).observe(container);
        render();
    }
})();
