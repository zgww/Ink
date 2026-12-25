// One invocation per action. Selectors and column names arrive as JSON values.
(cfg => {
  window.__inkRelease?.();
  const all = (root, css) => Array.from(root.querySelectorAll(css));
  const visible = el => !!el.getClientRects().length && getComputedStyle(el).visibility !== 'hidden';
  const text = el => (el?.innerText || '').replace(/\s+/g, ' ').trim();
  const short = (s, n) => s.slice(0, n).replace(/[\uD800-\uDBFF]$/, '');
  const tag = el => CSS.escape(el.localName);
  const classes = el => Array.from(el.classList).filter(x => !/^(active|selected|hover|odd|even)$/i.test(x));
  function path(el, root = document) {
    if (el === root) return ':scope';
    const parts = [];
    while (el && el !== root && el !== document) {
      if (root === document && el.id && document.getElementById(el.id) === el) {
        parts.unshift('#' + CSS.escape(el.id)); break;
      }
      const siblings = Array.from(el.parentNode.children).filter(s => s.localName === el.localName);
      let part = tag(el);
      if (siblings.length > 1) {
        const unique = classes(el).find(c => siblings.every(s => s === el || !s.classList.contains(c)));
        part += unique ? '.' + CSS.escape(unique) : `:nth-of-type(${siblings.indexOf(el) + 1})`;
      }
      parts.unshift(part); el = el.parentElement;
    }
    return parts.join(' > ');
  }
  function group(el) {
    const parent = el.parentElement;
    const peers = Array.from(parent.children).filter(s => s.localName === el.localName && (!el.matches('tr') || s.cells[0]?.localName === 'td'));
    const shared = classes(el).find(c => peers.length > 1 && peers.every(s => s.classList.contains(c))) ||
      classes(el).find(c => peers.some(s => s !== el && s.classList.contains(c)));
    const suffix = shared ? '.' + CSS.escape(shared) : '';
    const items = peers.filter(s => (!shared || s.classList.contains(shared)) && visible(s));
    return {items, selector: path(parent) + ' > ' + tag(el) + suffix};
  }
  function column(el, row, n) {
    const cell = el.closest('td');
    const header = cell?.closest('table')?.querySelector('tr')?.cells[cell.cellIndex];
    const name = el.dataset.label || (header?.tagName === 'TH' && text(header)) ||
      (/^H[1-6]$/.test(el.tagName) ? '标题' : el.localName === 'img' ? '图片' : '字段 ' + n);
    return {name: short(name, 48), css:path(el,row), attr:el.localName === 'img' ? 'src' : 'text'};
  }
  function nextLink() {
    return document.querySelector('a[rel~="next"]') || all(document,'a[href]').find(a =>
      /^(下一页|下页|next|next page|›|»|>)[\s›»>]*$/i.test(text(a) || a.ariaLabel || ''));
  }
  function detect() {
    let best, score = 0;
    const seen = new Set();
    for (const el of all(document,'tr,article,li,section,div,dl,a').slice(0,5000)) {
      if (!el.parentElement || el.closest('nav,footer,header,form,[hidden]') || !visible(el) || !text(el)) continue;
      if (el.parentElement.children.length < 2 || el.matches('tr') && !el.querySelector('td')) continue;
      if (seen.has(el)) continue;
      const g = group(el);
      for (const item of g.items) seen.add(item);
      if (g.items.length < 2) continue;
      const quality = el.matches('tr,article') ? 8 : el.matches('li,dl') ? 4 : 1;
      const weight = quality * Math.min(20,g.items.length) * (1 + Math.min(6,el.querySelectorAll('td,h1,h2,h3,h4,img,p,b,a,span').length));
      if (weight > score) { score = weight; best = g; }
    }
    if (!best) return {error:'未找到重复列表，请点选网页中的字段或填写 CSS 规则'};
    const first = best.items[0];
    let cells = first.matches('tr') ? all(first,':scope > td') : all(first,'*').filter(e =>
      visible(e) && !e.closest('[aria-hidden="true"],script,style,button,form,svg') &&
      (e.localName === 'img' || (text(e) && !Array.from(e.children).some(c => text(c)))));
    if (!cells.length) cells = [first];
    const fields = cells.slice(0,8).map((e,i) => column(e,first,i+1));
    const anchor = first.matches('a[href]') ? first : first.querySelector('a[href]');
    if (anchor && fields.length < 8) fields.push({name:'链接',css:path(anchor,first),attr:'href'});
    const next = nextLink();
    return {row:best.selector, fields, next:next ? nextPath(next) : ''};
  }
  function nextPath(a) {
    if (a.relList.contains('next')) return 'a[rel~="next"]';
    const cls = classes(a).find(c => /next/i.test(c));
    return cls ? 'a.' + CSS.escape(cls) : path(a);
  }
  function read() {
    const rows = [];
    let budget = 500000;
    for (const item of all(document,cfg.row)) {
      if (!visible(item) || item.matches('tr') && !item.querySelector('td')) continue;
      const values = cfg.fields.map(f => {
        let el = f.css === ':scope' ? item : item.querySelector(f.css);
        if (!el || el.closest('input,textarea,select,script,style,[hidden]') || !visible(el)) return '';
        if (f.attr === 'href') el = el.closest('a[href]') || el.querySelector('a[href]');
        if (f.attr === 'src' && !el.matches('img')) el = el.querySelector('img');
        const s = f.attr === 'text' ? text(el) : (f.attr === 'href' ? el?.href : el?.currentSrc || el?.src);
        if (f.attr !== 'text' && !/^https?:\/\//i.test(s)) return '';
        return short(s || '',2048);
      });
      if (values.every(v => !v)) continue;
      budget -= values.join('').length;
      if (budget < 0 || rows.length >= 1000) return {error:'单页数据过多，请缩小列表范围'};
      rows.push(values);
    }
    const next = cfg.next && document.querySelector(cfg.next);
    const a = next && (next.closest('a[href]') || next.querySelector('a[href]'));
    return {rows, next:a && !a.matches('[aria-disabled=true],.disabled') ? a.href : ''};
  }
  function pick() {
    const outline = document.createElement('div');
    outline.style.cssText='position:fixed;pointer-events:none;z-index:2147483647;background:#0eb99c20;border:2px solid #0a997e;box-sizing:border-box';
    document.documentElement.append(outline);
    function move(e) {
      const r=e.target.getBoundingClientRect();
      Object.assign(outline.style,{left:r.x+'px',top:r.y+'px',width:r.width+'px',height:r.height+'px'});
    }
    function click(e) {
      e.preventDefault(); e.stopImmediatePropagation();
      const el=e.target;
      window.__inkRelease();
      const send = data => chrome.webview.postMessage(data);
      if (cfg.mode === 'next') {
        const a = el.closest('a[href]');
        return send(a ? {next:nextPath(a)} : {error:'请点选带有链接的下一页按钮'});
      }
      if (el.closest('input,textarea,select,form,svg')) return send({error:'请选择列表中的文本或图片'});
      let row, selector = cfg.row;
      if (selector) {
        try { row = el.closest(selector); } catch {}
        if (!row) return send({error:'请在当前列表内点选，或先清空规则'});
      } else {
        for (let p = el; p && p !== document.body; p = p.parentElement) {
          if (!p.parentElement || p.matches('td,th,span,b,strong,em,i')) continue;
          const g = group(p);
          if (g.items.length >= 2) { row = p; selector = g.selector; break; }
        }
        if (!row) { row = document.body; selector = 'body'; }
      }
      send({row:selector,field:column(el,row,cfg.fields.length+1)});
    }
    window.addEventListener('mouseover',move,true);
    window.addEventListener('click',click,true);
    window.__inkRelease = () => {
      outline.remove(); window.removeEventListener('mouseover',move,true);
      window.removeEventListener('click',click,true); delete window.__inkRelease;
    };
    return {};
  }
  try {
    if (cfg.mode === 'read') return read();
    if (cfg.mode === 'detect') return detect();
    if (cfg.mode === 'pick' || cfg.mode === 'next') return pick();
    return {};
  } catch (e) { return {error:'规则无效，请检查列表、字段及翻页 CSS 选择器'}; }
})
