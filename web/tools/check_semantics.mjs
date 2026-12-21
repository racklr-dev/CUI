// Checks the hidden DOM mirror and window.__cui without a wasm module: a stub
// api feeds a known tree, a minimal DOM stands in for the page.
import { ensureSemantics } from '../site/js/runtime.js';

let checks = 0, failed = 0;
const ok = (cond, msg) => { checks++; if (!cond) { failed++; console.error('FAIL: ' + msg); } };

function el(tag) {
  const e = { tag, attrs: {}, style: {}, children: [],
    setAttribute(k, v) { this.attrs[k] = v; },
    appendChild(c) { this.children.push(c); return c; },
    set textContent(v) { this.children = []; },
    get textContent() { return ''; } };
  return e;
}
const container = { root: el('div'),
  querySelector(sel) { return this.root.children.find((c) => c.id === sel.slice(1)) || null; },
  appendChild(c) { this.root.children.push(c); return c; } };

const tree = [
  { id: '7', role: 3, state: 8, bounds: [0, 0, 58, 36], name: 'Save', value: null, test_id: 'save-btn' },
  { id: '9', role: 5, state: 9, bounds: [0, 36, 69, 18], name: 'Enable', value: null, test_id: null },
  { id: '11', role: 4, state: 0, bounds: [0, 54, 320, 36], name: null, value: 'hello', test_id: null },
];
let clicked = null, filled = null;
const api = { semantics: () => tree,
  click: (inst, id) => { clicked = id; return true; },
  fill: (inst, id, t) => { filled = [id, t]; return true; } };

globalThis.window = {};
globalThis.document = { createElement: (tag) => el(tag) };
const root = ensureSemantics(api, 'inst1', container);
ok(root && root.attrs.role === 'application', 'mirror root has role=application');
ok(root.children.length === 3, 'one DOM node per semantic node');
const btn = root.children[0], chk = root.children[1], txt = root.children[2];
ok(btn.tag === 'button' && btn.attrs.role === 'button', 'button mirror is a button');
ok(btn.attrs['aria-label'] === 'Save', 'button has aria-label');
ok(btn.attrs['data-testid'] === 'save-btn', 'button has data-testid');
ok(btn.attrs['aria-disabled'] === 'false', 'enabled button is not aria-disabled');
ok(chk.attrs['aria-checked'] === 'true', 'checked checkbox reports aria-checked');
ok(txt.tag === 'input' && txt.attrs.value === 'hello', 'text field mirrors its value');
ok(typeof window.__cui === 'object', 'window.__cui installed');
ok(window.__cui.tree().length === 3, '__cui.tree returns the tree');
ok(window.__cui.click('7') === true && clicked === '7', '__cui.click dispatches');
ok(window.__cui.fill('11', 'x') === true && filled[1] === 'x', '__cui.fill dispatches');
ok(typeof window.__cui.enableSemantics === 'function', '__cui.enableSemantics present');

console.log(`${checks} semantics mirror checks, ${failed} failed`);
process.exit(failed ? 1 : 0);
