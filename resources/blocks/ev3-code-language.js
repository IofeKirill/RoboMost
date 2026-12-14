(() => {
    'use strict';
    globalThis.RoboMostEv3CodeLanguage = (select, output, send, changed, report) => {
        let snapshot = null, result = null, request = 0, timer = null;
        const alternate = () => !select.hidden && select.value !== 'cpp';
        select.addEventListener('change', () => {
            snapshot = null;
            result = null;
            clearTimeout(timer);
            changed();
        });
        return {
            language: () => alternate() ? select.value : 'cpp',
            display(cpp, revision, enabled, visible, hasErrors) {
                select.hidden = !enabled;
                if (!alternate() || !visible || hasErrors) {
                    snapshot = null;
                    result = null;
                    clearTimeout(timer);
                    return false;
                }
                const language = select.value;
                if (!snapshot || snapshot.cpp !== cpp || snapshot.revision !== revision || snapshot.language !== language) {
                    snapshot = {cpp, revision, language};
                    result = null;
                    const requestId = String(++request);
                    clearTimeout(timer);
                    // The editor publishes its current C++ snapshot first.
                    timer = setTimeout(() => send({type:'ev3-preview', language, revision, requestId}), 0);
                }
                output.textContent = result?.error || result?.source || '';
                report?.(result?.error || '');
                return true;
            },
            receive(message) {
                if (!snapshot || message.requestId !== String(request) || message.language !== select.value) return;
                result = message;
                output.textContent = message.error || message.source || '';
                report?.(message.error || '');
            }
        };
    };
})();
