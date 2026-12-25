// The cube that can be turned. cube.bin holds u, v and w of an LG-Flow run on 40³ cells
// (site/make_gallery.py), x fastest, then y, then z. The view is parallel, so a slice is a
// picture put through one affine transform, and it splits every streamline into a part behind
// it and a part in front.
{
  const N = 40, SHADES = 8, box = document.querySelector('#cube'), cv = box.querySelector('canvas'), g = cv.getContext('2d');
  const at = document.querySelector('#cut3'), where = document.querySelector('#where3'), still = matchMedia('(prefers-reduced-motion: reduce)');
  const TOP = .8;   // m/s at the light end of the colours
  let V = null, lines = [], axis = 2, yaw = -.62, pitch = .42, turned = false, asked = false;

  // Trilinear between cell centres, falling to the wall's own speed at the walls.
  function speedAt(p) {
    const lo = [], f = [], out = [0, 0, 0];
    for (let a = 0; a < 3; a++) { const s = Math.min(N - 1.001, Math.max(0, p[a] * N - .5)); lo[a] = s | 0; f[a] = s - lo[a]; }
    for (let c = 0; c < 8; c++) {
      const [i, j, k] = [c & 1, c >> 1 & 1, c >> 2];
      const w = (i ? f[0] : 1 - f[0]) * (j ? f[1] : 1 - f[1]) * (k ? f[2] : 1 - f[2]);
      const n = ((lo[2] + k) * N + lo[1] + j) * N + lo[0] + i;
      for (let a = 0; a < 3; a++) out[a] += w * V[a][n];
    }
    return out;
  }
  const size = v => Math.hypot(v[0], v[1], v[2]);

  // Streamlines with steps of equal length (midpoint rule), both ways from each start.
  function trace(start) {
    const h = .012, path = [];
    for (const way of [-1, 1]) {
      let p = start, part = [];
      for (let n = 0; n < 170; n++) {
        const a = speedAt(p), m = size(a); if (m < 1e-4) break;
        const b = speedAt(p.map((x, i) => x + way * h / 2 * a[i] / m)), q = size(b); if (q < 1e-4) break;
        p = p.map((x, i) => x + way * h * b[i] / q);
        if (p.some(x => x < 0 || x > 1)) break;
        part.push([...p, Math.min(SHADES - 1, q / TOP * SHADES | 0)]);
      }
      if (way < 0) path.push(...part.reverse(), [...start, Math.min(SHADES - 1, size(speedAt(start)) / TOP * SHADES | 0)]); else path.push(...part);
    }
    return path;
  }

  let colour = null;   // of the current set; ramp and MAP are in flow.js

  // To the screen: right, up, and towards the reader.
  const turn = p => {
    const [x, y, z] = p.map(v => v - .5), c = Math.cos(yaw), s = Math.sin(yaw), a = Math.cos(pitch), b = Math.sin(pitch);
    const X = c * x + s * z, Z = -s * x + c * z;
    return [X, a * y - b * Z, b * y + a * Z];
  };
  const slice = new OffscreenCanvas(N, N), sg = slice.getContext('2d');
  function paintSlice() {
    colour = ramp(MAP[root.dataset.pal]);
    const im = sg.createImageData(N, N), [a, b] = [[2, 1], [0, 2], [0, 1]][axis], p = [0, 0, 0];
    p[axis] = +at.value;
    for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) {
      p[a] = (i + .5) / N; p[b] = 1 - (j + .5) / N;
      im.data.set([...colour(size(speedAt(p)) / TOP), 255], (j * N + i) * 4);
    }
    sg.putImageData(im, 0, 0);
    where.textContent = `${'xyz'[axis]} = ${(+at.value).toFixed(2)} m`;
  }

  function draw() {
    if (!V) return;
    const W = cv.width, H = cv.height, S = Math.min(W, H) * .6, style = getComputedStyle(cv), cut = +at.value;
    const put = p => { const [x, y, z] = turn(p); return [W / 2 + S * x, H / 2 - S * y, z]; };
    const edges = [], far = [0, 0, 0].map((_, a) => { const e = [.5, .5, .5]; e[a] = 1; return turn(e)[2] > 0 ? 0 : 1; });
    for (let a = 0; a < 3; a++) for (const u of [0, 1]) for (const v of [0, 1]) {
      const p = [0, 0, 0], q = [0, 0, 0], [b, c] = [(a + 1) % 3, (a + 2) % 3];
      p[b] = q[b] = u; p[c] = q[c] = v; q[a] = 1;
      edges.push([p, q, u === far[b] && v === far[c]]);
    }
    const frame = behind => {
      g.strokeStyle = style.color; g.lineWidth = Math.min(W, H) / 420; g.beginPath();
      for (const [p, q, back] of edges) if (back === behind) { g.moveTo(...put(p).slice(0, 2)); g.lineTo(...put(q).slice(0, 2)); }
      g.stroke();
    };
    const front = far[axis] === 0;   // the larger side of the cut faces the reader
    const flow = near => {
      const strokes = Array.from({ length: SHADES }, () => new Path2D());
      for (const l of lines) for (let i = 1; i < l.length; i++) {
        const [p, q] = [l[i - 1], l[i]]; if ((p[axis] > cut === front) !== near) continue;
        const s = strokes[q[3]]; s.moveTo(p.at[0], p.at[1]); s.lineTo(q.at[0], q.at[1]);
      }
      g.lineWidth = Math.min(W, H) / 330; g.lineCap = 'round';
      strokes.forEach((s, k) => { g.strokeStyle = `rgb(${colour((k + .5) / SHADES)})`; g.stroke(s); });
    };
    for (const l of lines) for (const p of l) p.at = put([p[0], p[1], p[2]]);
    g.clearRect(0, 0, W, H);
    // The lid, drawn first when it is seen from below and last when from above.
    const lid = () => { g.fillStyle = style.borderTopColor; g.globalAlpha = .28; g.beginPath(); [[0, 1, 0], [1, 1, 0], [1, 1, 1], [0, 1, 1]].forEach((p, i) => g[i ? 'lineTo' : 'moveTo'](...put(p).slice(0, 2))); g.fill(); g.globalAlpha = 1; };
    if (pitch < 0) lid();
    frame(true); flow(false);
    const corner = (i, j) => { const [a, b] = [[2, 1], [0, 2], [0, 1]][axis], p = [0, 0, 0]; p[axis] = cut; p[a] = i; p[b] = j; return put(p); };
    const [o, r, d] = [corner(0, 1), corner(1, 1), corner(0, 0)];
    g.save(); g.setTransform((r[0] - o[0]) / N, (r[1] - o[1]) / N, (d[0] - o[0]) / N, (d[1] - o[1]) / N, o[0], o[1]);
    g.imageSmoothingQuality = 'high'; g.beginPath(); g.rect(0, 0, N, N); g.clip(); g.drawImage(slice, 0, 0); g.restore();
    flow(true); if (pitch >= 0) lid(); frame(false);
  }
  let queued = false;
  const redraw = () => { if (!queued) { queued = true; requestAnimationFrame(() => { queued = false; draw(); }); } };

  function load() {
    if (asked) return; asked = true;
    fetch('assets/cube.bin').then(r => { if (!r.ok) throw new Error(r.status); return r.arrayBuffer(); }).then(buf => {
      const raw = new Int16Array(buf), M = N ** 3;
      V = [0, 1, 2].map(k => Float32Array.from(raw.subarray(k * M, (k + 1) * M), v => v / 30000));
      // Starts spread evenly by the golden ratio family (R3 sequence), the same on every visit.
      lines = Array.from({ length: innerWidth < 700 ? 24 : 36 }, (_, n) => trace([.8191725, .6710436, .5497005].map(a => .04 + .92 * ((.5 + a * n) % 1))));
      paintSlice(); draw();
      if (!still.matches) sway();
    }).catch(() => { where.textContent = 'The flow data could not be loaded.'; });
  }
  // One slow turn on arrival shows that it is a solid thing; a touch ends it.
  function sway() {
    const from = yaw, begin = performance.now();
    const go = now => { const t = Math.min(1, (now - begin) / 2600); if (turned) return; yaw = from + .5 * Math.sin(Math.PI * t) ** 2; draw(); if (t < 1) requestAnimationFrame(go); };
    requestAnimationFrame(go);
  }

  const by = (dx, dy) => { turned = true; yaw += dx; pitch = Math.max(-1.4, Math.min(1.4, pitch + dy)); redraw(); };
  cv.addEventListener('pointerdown', e => {
    let [x, y] = [e.clientX, e.clientY]; cv.setPointerCapture(e.pointerId);
    cv.onpointermove = q => { by((q.clientX - x) * .009, (q.clientY - y) * .009); [x, y] = [q.clientX, q.clientY]; };
    cv.onpointerup = cv.onpointercancel = () => { cv.onpointermove = null; };
  });
  cv.addEventListener('keydown', e => {
    const d = { ArrowLeft: [-.12, 0], ArrowRight: [.12, 0], ArrowUp: [0, -.12], ArrowDown: [0, .12] }[e.key];
    if (d) { e.preventDefault(); by(...d); }
  });
  at.addEventListener('input', () => { if (V) { paintSlice(); redraw(); } });
  box.querySelectorAll('[data-axis]').forEach(b => b.addEventListener('click', () => {
    axis = +b.dataset.axis; box.querySelectorAll('[data-axis]').forEach(o => o.setAttribute('aria-pressed', o === b)); if (V) { paintSlice(); redraw(); }
  }));
  addEventListener('look', () => { if (V) { paintSlice(); redraw(); } });
  new ResizeObserver(() => { const r = Math.min(2, devicePixelRatio), b = cv.getBoundingClientRect(); cv.width = b.width * r; cv.height = b.height * r; draw(); }).observe(cv);
  new IntersectionObserver(([e]) => { if (e.isIntersecting) load(); }, { rootMargin: '300px' }).observe(box);
}
