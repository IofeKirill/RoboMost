(() => {
    const failures = [];
    let checks = 0;
    const check = (condition, name) => { checks++; if (!condition) failures.push(name); };
    const mode = document.querySelector('#vexCodeLanguage');
    check(mode instanceof HTMLSelectElement, 'Language picker present');
    if (mode) {
        check(mode.value === 'cpp', 'C++ selected by default');
        const diagram = !!document.querySelector('#codePanel');
        const controller = document.querySelector('#controller')?.value;
        if (diagram) document.querySelector('#toggleCode').click();
        if (controller!=='IQ1') {
            mode.value='python';
            mode.dispatchEvent(new Event('change'));
            const code = document.querySelector('#code')?.textContent;
            check(code?.includes('from vex import *'), 'Generated Python appears in the preview');
        }
        if (diagram) {
            document.querySelector('#portsTab').click();
            const numbers=[...document.querySelectorAll('#inspector dt')].map(node=>node.textContent);
            check(numbers.slice(0,12).join(',')==='1,2,3,4,5,6,7,8,9,10,11,12','VEX flowchart uses one 12-port inventory');
            if (controller!=='IQ1') check(numbers.includes('Brain'),'Built-in IQ2 IMU is listed without a port');
        } else {
            const all = document.querySelector('#vexAll');
            check(!!all, 'All commands toggle present');
            all?.click();
            check(all?.textContent === 'Только основные команды', 'Full command list is selected');
            check(document.querySelector('#workspace')?.textContent.includes('Пневматика'),'Pneumatic category is visible');
        }
    }
    RoboMostNative.send({type:'qa',failures,checks});
})();
