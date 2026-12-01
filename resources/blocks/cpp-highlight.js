(function(root) {
    'use strict';
    const escape = text => String(text).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
    const keywords = new Set('alignas alignof and asm auto break case catch class const constexpr continue decltype default delete do else enum explicit export extern false for friend goto if inline mutable namespace new noexcept not nullptr operator or private protected public register reinterpret_cast return sizeof static static_assert struct switch task template this thread_local throw true try typedef typeid typename union using virtual volatile while'.split(' '));
    const types = new Set('bool char double float int long short signed unsigned void wchar_t size_t string MotorPort SensorPort RGB HSV TaskHandle Value SharedValue'.split(' '));
    root.RoboMostCppHighlight = function(source) {
        const tokens = /\/\*[\s\S]*?\*\/|\/\/[^\n]*|^\s*#[^\n]*|(?:u8|u|U|L)?"(?:\\.|[^"\\])*"|(?:u|U|L)?'(?:\\.|[^'\\])*'|\b(?:0[xX][\da-fA-F]+|\d+(?:\.\d*)?(?:[eE][-+]?\d+)?)\b|[A-Za-z_][A-Za-z_\d]*/gm;
        let result = '', offset = 0, match;
        while ((match = tokens.exec(source))) {
            result += escape(source.slice(offset, match.index));
            const word = match[0]; let cls = '';
            if (word.startsWith('//') || word.startsWith('/*')) cls = 'cpp-comment';
            else if (/^\s*#/.test(word)) cls = 'cpp-preprocessor';
            else if (/^(?:u8|u|U|L)?["']/.test(word)) cls = 'cpp-string';
            else if (/^\d/.test(word)) cls = 'cpp-number';
            else if (keywords.has(word)) cls = 'cpp-keyword';
            else if (types.has(word)) cls = 'cpp-type';
            else if (/^[A-D]$|^S[1-4]$/.test(word)) cls = 'cpp-port';
            else if (/^\s*\(/.test(source.slice(tokens.lastIndex))) cls = 'cpp-function';
            result += cls ? '<span class="'+cls+'">'+escape(word)+'</span>' : escape(word);
            offset = tokens.lastIndex;
        }
        return result + escape(source.slice(offset));
    };
})(globalThis);
