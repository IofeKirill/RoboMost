'use strict';const test=require('node:test'),assert=require('node:assert/strict'),{tokenize,newlineIndent}=require('../resources/blocks/python-highlight.js');
test('Python highlighting preserves multiline strings, escapes, Unicode and numeric literals',()=>{
 const source='def Read(порт):\n    text = r"a\\\\b"\n    doc = """# inside\nstring"""\n    # real comment\n    return 0xFF + .25e-2 + порт\n';const tokens=tokenize(source);
 assert.equal(tokens.map(t=>t.text).join(''),source);assert.equal(tokens.filter(t=>t.kind==='comment').length,1);assert.ok(tokens.some(t=>t.kind==='string'&&t.text.includes('# inside\nstring')));assert.ok(tokens.some(t=>t.kind==='number'&&t.text==='0xFF'));assert.ok(tokens.some(t=>t.kind==='number'&&t.text==='.25e-2'));assert.ok(tokens.some(t=>t.kind==='name'&&t.text==='порт'));
});

test('Python auto indent adds a level after code colons and preserves the current level otherwise',()=>{
 const cases=[
  ['while x:', '    '],
  ['    if x: # comment with a :', '        '],
  ['\tfor x in values:', '\t    '],
  ['    print("a:b")', '    '],
  ['    print("not a suite:', '    '],
  ['if x:\n    # comment:', '    '],
  ['    message = """a\n    not code:', '    '],
  ['    mapping = {\n        "name":', '        '],
  ['if (\n    x\n):', '    '],
 ];
 for(const [code,expected] of cases)assert.equal(newlineIndent(code,code.length),expected,code);
 assert.equal(newlineIndent('    while x:print(x)',12),'        ');
});
