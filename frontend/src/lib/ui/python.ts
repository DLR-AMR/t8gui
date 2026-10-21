// Syntax highlighting of Python code: HTML with a span (class "keyword", "string", "comment", "number", "function"
// or "builtin") around each colored token. Good enough to read code while it is written; not a parser.

const KEYWORDS = new Set(
  'False None True and as assert async await break case class continue def del elif else except finally for from global if import in is lambda match nonlocal not or pass raise return try while with yield'.split(
    ' ',
  ),
);
const BUILTINS = new Set(
  'abs all any bool dict enumerate filter float int isinstance len list map max min open print range reversed round set sorted str sum super tuple type zip'.split(
    ' ',
  ),
);

/** Comments, strings (with prefixes, triple quotes and unterminated ones), numbers and names. */
const TOKEN =
  /(#[^\n]*)|((?:\b[rRbBuUfF]{1,2})?(?:"""[\s\S]*?(?:"""|$)|'''[\s\S]*?(?:'''|$)|"(?:\\.|[^"\\\n])*"?|'(?:\\.|[^'\\\n])*'?))|(\b\d[\d_]*(?:\.[\d_]*)?(?:[eE][+-]?\d+)?j?\b|\.\d+(?:[eE][+-]?\d+)?)|([A-Za-z_]\w*)/g;

function escape(text: string) {
  return text.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
}

export function highlightPython(code: string): string {
  let html = '';
  let last = 0;
  let previous = '';
  for (const match of code.matchAll(TOKEN)) {
    const [text, comment, string, number, name] = match;
    html += escape(code.slice(last, match.index));
    last = match.index + text.length;
    let kind = '';
    if (comment) kind = 'comment';
    else if (string) kind = 'string';
    else if (number) kind = 'number';
    else if (name && KEYWORDS.has(name)) kind = 'keyword';
    else if (name && (previous === 'def' || previous === 'class')) kind = 'function';
    else if (name && BUILTINS.has(name)) kind = 'builtin';
    html += kind ? `<span class="${kind}">${escape(text)}</span>` : escape(text);
    if (!comment) previous = text;
  }
  return html + escape(code.slice(last));
}
