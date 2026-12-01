/* Shared vector language for native Scratch palettes and workspace actions. */
(function(root,factory){
    const icons=factory();
    if(typeof module==='object'&&module.exports)module.exports=icons;
    root.RoboMostIcons=icons;
})(typeof globalThis!=='undefined'?globalThis:this,function(){
    'use strict';
    const shapes={
        motor:'<circle cx="12" cy="12" r="6.5"/><circle cx="12" cy="12" r="2.4"/><path d="M12 3v2.5M12 18.5V21M3 12h2.5M18.5 12H21M5.6 5.6l1.8 1.8m9.2 9.2 1.8 1.8m0-12.8-1.8 1.8m-9.2 9.2-1.8 1.8"/>',
        screen:'<rect x="3" y="4" width="18" height="13" rx="2"/><path d="M8 21h8m-4-4v4"/>',
        sound:'<path d="M4 9h4l5-4v14l-5-4H4zM16 8q4 4 0 8m3-11q7 7 0 14"/>',
        sensor:'<rect x="6" y="6" width="12" height="12" rx="2"/><circle cx="12" cy="12" r="2.5"/><path d="M9 3v3m6-3v3M9 18v3m6-3v3M3 9h3m-3 6h3m12-6h3m-3 6h3"/>',
        wireless:'<path d="M3 8q9-8 18 0M6 12q6-5 12 0m-9 4q3-3 6 0"/><circle cx="12" cy="20" r="1"/>',
        controller:'<rect x="5" y="2.5" width="14" height="19" rx="3"/><rect x="8" y="5.5" width="8" height="6" rx="1"/><path d="M9 16h6m-3-3v6"/>',
        control:'<path d="M5 3v13q0 4 4 4h10M5 9h7q4 0 4-4V3m-3 3 3-3 3 3m-3 11 3 3-3 3"/>',
        math:'<path d="M18 4H6l7 8-7 8h12"/>',
        variables:'<path d="M5 7l7 10M12 7 5 17m10-8h6m-6 6h6"/>',
        procedures:'<path d="M8 4H5v16h3m8-16h3v16h-3M9 8h6m-6 4h4m-4 4h6"/>',
        tasks:'<path d="M7 5h14M7 12h14M7 19h14M3 4v2m0 5v2m0 5v2"/>',
        files:'<path d="M4 3h10l6 6v12H4zM14 3v6h6M8 13h8m-8 4h6"/>',
        time:'<circle cx="12" cy="12" r="9"/><path d="M12 6v6l4 3"/>',
        camera:'<rect x="3" y="6" width="18" height="14" rx="2"/><path d="m7 6 2-3h6l2 3"/><circle cx="12" cy="13" r="3.5"/>',
        line:'<path d="M3 6h18v12H3zM7 10v4m5-4v4m5-4v4"/>',
        devices:'<path d="M9 3v6m6-6v6M6 9h12v3a6 6 0 0 1-12 0zM12 18v4"/>',
        servo:'<rect x="3" y="7" width="13" height="11" rx="2"/><path d="M8 3h9m-4.5 0v7M16 11h5v4h-5"/>',
        buttons:'<rect x="3" y="4" width="18" height="16" rx="3"/><path d="M7 12h6m-3-3v6"/><circle cx="17" cy="9" r="1"/><circle cx="17" cy="15" r="1"/>'
    };
    const aliases={motors:'motor',drive:'motor',wheel:'motor',screen:'screen',display:'screen',eye:'screen',
        sensors:'sensor',extra:'sensor',communication:'wireless',bluetooth:'wireless',radio:'wireless',wifi:'wireless',
        brick:'controller',rcu:'controller',hub:'controller',ports:'controller',operators:'math',operatorsMath:'math',
        data:'variables',blocks:'procedures',ai:'camera',cameraE7:'camera',gear:'servo',bolt:'devices',play:'sound'};
    function svg(id,colour){
        const name=aliases[id]||id, ink=/^#[0-9a-f]{6}$/i.test(colour||'')?colour:'#90a4be';
        return '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="24" height="24">'+
            '<rect x=".8" y=".8" width="22.4" height="22.4" rx="5" fill="'+ink+'" opacity=".12"/>'+
            '<g fill="none" stroke="'+ink+'" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round">'+
            (shapes[name]||shapes.sensor)+'</g></svg>';
    }
    function category(id,colour){
        const source=svg(id,colour);
        return 'data:image/svg+xml;base64,'+(typeof btoa==='function'?btoa(source):Buffer.from(source).toString('base64'));
    }
    function attribute(id,colour){return ' iconURI="'+category(id,colour)+'"';}
    return{svg,category,attribute};
});
