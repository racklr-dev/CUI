// Loads a CUI wasm module and drives its instances. Works in the browser and
// in Node (for smoke tests). No dependencies.

const enc = new TextEncoder();
const dec = new TextDecoder();

function fmtFloat(v, conv, prec, alt) {
  const upper = conv === 70 || conv === 69 || conv === 71 || conv === 65; // F E G A
  let s;
  if (!Number.isFinite(v)) s = Number.isNaN(v) ? 'nan' : 'inf';
  else {
    const fixed = (x, p) => {
      if (x >= 1e21) {               // toFixed switches to exponent form here
        let int = BigInt(Math.trunc(x)).toString();
        return p > 0 ? int + '.' + '0'.repeat(p) : int;
      }
      return x.toFixed(Math.min(p, 100));
    };
    const expo = (x, p) => {
      let t = x.toExponential(Math.min(p, 100));
      return t.replace(/e([+-])(\d)$/, 'e$10$2');   // C prints at least two exponent digits
    };
    const c = String.fromCharCode(conv).toLowerCase();
    if (c === 'f') s = fixed(v, prec);
    else if (c === 'e') s = expo(v, prec);
    else if (c === 'a') s = v.toString(16);
    else {                            // %g
      const P = prec === 0 ? 1 : prec;
      const X = v === 0 ? 0 : Number(v.toExponential(P - 1).split('e')[1]);
      if (P > X && X >= -4) s = fixed(v, P - 1 - X);
      else s = expo(v, P - 1);
      if (!alt && s.includes('.')) s = s.replace(/\.?0+(e|$)/, '$1');
    }
    if (alt && prec === 0 && !s.includes('.') && c !== 'g') s = s.replace(/^(\d+)/, '$1.');
  }
  return upper ? s.toUpperCase() : s;
}

const compiled = new Map();
// Compiles a module once per URL; each preview then gets its own instance.
export function compileModule(url) {
  if (!compiled.has(url)) {
    compiled.set(url, (async () => {
      const r = await fetch(url);
      if (!r.ok) throw new Error(`${url}: ${r.status}`);
      if (WebAssembly.compileStreaming) {
        try { return await WebAssembly.compileStreaming(r.clone()); } catch (e) { /* wrong MIME type: fall back */ }
      }
      return WebAssembly.compile(await r.arrayBuffer());
    })());
  }
  return compiled.get(url);
}

export async function loadModule(source, hooks = {}) {
  let mem, emojiCanvas = null, emojiCtx = null;
  const owners = new Map();
  const u8 = () => new Uint8Array(mem.buffer);
  const str = (p, n) => dec.decode(u8().subarray(p, n === undefined ? u8().indexOf(0, p) : p + n));
  const lines = { 1: '', 2: '' };
  const env = {
    js_write(fd, p, n) {
      lines[fd] += str(p, n);
      let i;
      while ((i = lines[fd].indexOf('\n')) >= 0) {
        const line = lines[fd].slice(0, i);
        lines[fd] = lines[fd].slice(i + 1);
        (fd === 2 ? console.warn : console.log)('[cui]', line);
      }
    },
    js_fmt_float(v, conv, prec, alt, buf, cap) {
      const b = enc.encode(fmtFloat(v, conv, prec, alt));
      const n = Math.min(b.length, cap);
      u8().set(b.subarray(0, n), buf);
      return n;
    },
    js_parse_float: (p, n) => parseFloat(str(p, n)),
    js_date_now: () => Date.now(),
    js_perf_now: () => performance.now(),
    js_tz_offset: (ms) => -new Date(ms).getTimezoneOffset(),
    js_abort(p) { throw new Error('CUI aborted: ' + str(p)); },
    js_tex_create(owner, w, h, fmt, p) {
      return owners.get(owner).createTexture(w, h, fmt, p ? new Uint8Array(mem.buffer, p, w * h * fmt) : null);
    },
    js_tex_update(owner, tex, x0, y0, w, h, p, stride) {
      const r = owners.get(owner), e = r && r.textures.get(tex);
      if (!e) return;
      r.updateTexture(tex, x0, y0, w, h, new Uint8Array(mem.buffer, p, (h - 1) * stride + w * e.fmt), stride);
    },
    js_tex_destroy(owner, tex) { const r = owners.get(owner); if (r) r.destroyTexture(tex); },
    js_draw_emoji(p, n, px, out) {
      // the browser's color emoji, drawn on a canvas and copied back with straight alpha
      if (!emojiCanvas) {
        emojiCanvas = typeof OffscreenCanvas !== 'undefined' ? new OffscreenCanvas(px, px) : document.createElement('canvas');
        emojiCtx = emojiCanvas.getContext('2d', { willReadFrequently: true });
      }
      if (!emojiCtx) return 0;
      if (emojiCanvas.width < px) { emojiCanvas.width = px; emojiCanvas.height = px; }
      const c = emojiCtx;
      c.clearRect(0, 0, emojiCanvas.width, emojiCanvas.height);
      c.font = `${Math.round(px * 0.84)}px "Apple Color Emoji", "Segoe UI Emoji", "Noto Color Emoji", "Twemoji Mozilla", sans-serif`;
      c.textAlign = 'center';
      c.textBaseline = 'middle';
      c.fillStyle = '#000';
      c.fillText(str(p, n), px / 2, px * 0.54);
      const d = c.getImageData(0, 0, px, px).data;
      let ink = 0;
      for (let i = 3; i < d.length; i += 4) if (d[i]) { ink = 1; break; }
      if (!ink) return 0;
      u8().set(d, out);
      return 1;
    },
    js_clipboard_set(p, n) {
      const text = str(p, n);
      if (hooks.clipboardSet) hooks.clipboardSet(text);
    },
  };
  for (const f of ['sin', 'cos', 'tan', 'asin', 'acos', 'atan', 'sinh', 'cosh', 'tanh', 'exp', 'expm1', 'log', 'log10', 'log2', 'log1p', 'cbrt'])
    env['math_' + f] = Math[f];
  env.math_atan2 = Math.atan2;
  env.math_pow = Math.pow;
  env.math_hypot = Math.hypot;
  env.math_fmod = (x, y) => x % y;

  let instance;
  if (source instanceof WebAssembly.Module) instance = await WebAssembly.instantiate(source, { env });
  else if (source instanceof ArrayBuffer || ArrayBuffer.isView(source)) instance = (await WebAssembly.instantiate(source, { env })).instance;
  else instance = await WebAssembly.instantiate(await compileModule(source), { env });
  const x = instance.exports;
  mem = x.memory;
  if (x.web_boot) x.web_boot();

  const cstr = (s) => {           // caller frees
    const b = enc.encode(s);
    const p = x.web_alloc(b.length + 1);
    u8().set(b, p); u8()[p + b.length] = 0;
    return p;
  };
  const contents = [];
  for (let i = 0; i < x.content_count(); i++)
    contents.push({ index: i, name: str(x.content_name(i)), width: x.content_width(i), height: x.content_height(i),
                    accent: x.content_accent(i), theme: x.content_theme(i) });
  return {
    exports: x,
    contents,
    find: (name) => contents.find((c) => c.name === name),
    memory: () => mem,
    registerOwner(id, renderer) { owners.set(id, renderer); },
    unregisterOwner(id) { owners.delete(id); },
    cstr,
    text(inst, s) { const p = cstr(s); x.inst_text(inst, p); x.web_free(p); },
    setClipboardCache(s) {
      const b = enc.encode(s);
      const p = x.web_clipboard_buffer(b.length);
      u8().set(b, p); u8()[p + b.length] = 0;
    },
    pixels(inst) {
      const p = x.inst_pixels(inst), w = x.inst_pixel_width(inst), h = x.inst_pixel_height(inst);
      return { w, h, data: new Uint8ClampedArray(mem.buffer, p, w * h * 4) };
    },
    /* The semantic tree of one instance, as plain objects. Empty when the
     * module was built without CUI_ACCESSIBILITY. */
    dbgpoll() { return x.web_dbg_poll ? x.web_dbg_poll() : -9; },
    dbgperf() { return x.web_dbg_perform ? x.web_dbg_perform() : -9; },
    dbgpa() { return x.web_dbg_pollarg ? x.web_dbg_pollarg() : -9; },
    dbgsid0() { return x.web_dbg_sid0 ? x.web_dbg_sid0() : -9; },
    dbgscr() { return x.web_dbg_screen ? x.web_dbg_screen() : -9; },
    dbgph() { return x.web_dbg_pollhit ? x.web_dbg_pollhit() : -9; },
    dbgcount(inst) { return { sem: x.inst_sem_count ? x.inst_sem_count(inst) : -1, cc: x.web_content_count ? x.web_content_count() : -2 }; },
    semantics(inst) {
      if (!x.inst_sem_count) { console.log("dbg no inst_sem_count"); return []; }
      console.log("dbg sem_count", x.inst_sem_count(inst));
      const n = x.inst_sem_count(inst), out = [];
      for (let i = 0; i < n; i++) {
        const name = x.inst_sem_name(inst, i), value = x.inst_sem_value(inst, i), test = x.inst_sem_test_id(inst, i);
        const b = x.inst_sem_bounds(inst, i);
        out.push({ id: x.inst_sem_id(inst, i).toString(), role: x.inst_sem_role(inst, i), state: x.inst_sem_state(inst, i),
                   bounds: b ? [b[0], b[1], b[2], b[3]] : [0, 0, 0, 0],
                   name: name ? str(name) : null, value: value ? str(value) : null, test_id: test ? str(test) : null });
      }
      return out;
    },
    /* Drive the tree through CUI's own handlers: action 0 activate, 1 focus,
     * 2 set value, 3 text edit. Returns false when the node is unknown or disabled. */
    semPerform(inst, id, action, text, value) {
      if (!x.inst_sem_perform) return false;
      return x.inst_sem_perform(inst, BigInt(id), action, text ? cstr(text) : 0, value || 0) !== 0;
    },
    click(inst, id) { const r = this.semPerform(inst, id, 0, null, 0); if (window.__cui && window.__cui.poke) window.__cui.poke(); return r; },
    fill(inst, id, text) { const r = this.semPerform(inst, id, 3, text, 0); if (window.__cui && window.__cui.poke) window.__cui.poke(); return r; },
  };
}

/* CUI roles as ARIA roles for the hidden DOM mirror. */
const ARIA_ROLE = { 1: 'group', 2: 'label', 3: 'button', 4: 'textbox', 5: 'checkbox', 6: 'switch',
                    7: 'slider', 8: 'tab', 9: 'tabpanel', 10: 'combobox', 11: 'listitem', 12: 'dialog',
                    13: 'menuitem', 14: 'separator', 15: 'link', 16: 'table', 17: 'row', 18: 'cell' };

/* Builds (or refreshes) the hidden DOM mirror of one instance's semantic tree
 * inside container, so screen readers and Playwright see real roles, names and
 * test ids, and installs window.__cui for deterministic dispatch. The mirror
 * is not aria-hidden: it is the accessibility surface. Call it after each
 * frame, or when the tree changes. */
export function ensureSemantics(api, inst, container) {
  let root = container.querySelector('#cui-a11y');
  if (!root) {
    root = document.createElement('div');
    root.id = 'cui-a11y';
    root.setAttribute('role', 'application');
    container.appendChild(root);
  }
  root.textContent = '';
  for (const n of api.semantics(inst)) {
    const tag = n.role === 4 ? 'input' : n.role === 3 ? 'button' : 'div';
    const el = document.createElement(tag);
    el.setAttribute('role', ARIA_ROLE[n.role] || 'generic');
    if (n.name) el.setAttribute('aria-label', n.name);
    if (n.test_id) el.setAttribute('data-testid', n.test_id);
    el.setAttribute('aria-disabled', (n.state & 8) ? 'false' : 'true');
    if (n.role === 5 && (n.state & 1)) el.setAttribute('aria-checked', 'true');
    if (n.value !== null) el.setAttribute('value', n.value);
    el.style.position = 'absolute';
    el.style.left = n.bounds[0] + 'px';
    el.style.top = n.bounds[1] + 'px';
    el.style.width = n.bounds[2] + 'px';
    el.style.height = n.bounds[3] + 'px';
    if (n.role === 3) el.addEventListener('click', () => window.__cui.click(n.id));
    if (n.role === 4) el.addEventListener('input', () => window.__cui.fill(n.id, el.value));
    root.appendChild(el);
  }
  if (typeof window !== 'undefined') {
    window.__cui = window.__cui || {};
    window.__cui.tree = () => api.semantics(inst);
    window.__cui.dbg = () => api.dbgcount(inst);
    window.__cui.dbgpoll = () => api.dbgpoll();
    window.__cui.dbgperf = () => api.dbgperf();
    window.__cui.dbgpa = () => api.dbgpa();
    window.__cui.dbgsid0 = () => api.dbgsid0();
    window.__cui.dbgscr = () => api.dbgscr();
    window.__cui.dbgph = () => api.dbgph();
    window.__cui.click = (id) => api.click(inst, id);
    window.__cui.fill = (id, text) => api.fill(inst, id, text);
    window.__cui.enableSemantics = () => ensureSemantics(api, inst, container);
  }
  return root;
}
