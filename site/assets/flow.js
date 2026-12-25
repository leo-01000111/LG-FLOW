// The solved flow on the front page. cavity.bin holds u, v and p of LG-Flow's own
// 128 x 128 run (site/make_field.py), as 16-bit integers from the floor upwards.
const N = 128, root = document.documentElement, $ = s => document.querySelector(s);
const MAP = { cool: ['#0d1b3e', '#173f6b', '#1d6a86', '#3f9490', '#7fba95', '#c5dba2', '#fbf6cf'], warm: ['#1b1112', '#4d1b20', '#8b2d22', '#bf5222', '#e18733', '#f3c066', '#fff3cf'] };
const DIV = { cool: ['#123a63', '#4b86a8', '#a9c6cf', '#eceee9', '#d9c08f', '#a97a2c', '#5e3c06'], warm: ['#0f4f4a', '#4f9a90', '#aed3cb', '#f1f0ec', '#e3b995', '#b8683a', '#6b2c12'] };
const NAMES = { speed: 'Speed, m/s', u: 'Horizontal, m/s', v: 'Vertical, m/s', p: 'Pressure, Pa' };
// Ghia, Ghia and Shin (1982), Table I, Re = 1000: height, horizontal velocity.
const GHIA = [[0, 0], [.0547, -.18109], [.0625, -.20196], [.0703, -.2222], [.1016, -.2973], [.1719, -.38289], [.2813, -.27805], [.4531, -.10648], [.5, -.0608], [.6172, .05702], [.7344, .18719], [.8516, .33304], [.9531, .46604], [.9609, .51117], [.9688, .57492], [.9766, .65928], [1, 1]];
const calm = matchMedia('(prefers-reduced-motion: reduce)'), night = matchMedia('(prefers-color-scheme: dark)');
let F = null, shown = 'speed', x = 0.5;

const isDark = () => (root.dataset.mode || (night.matches ? 'dark' : 'light')) === 'dark';
const store = (k, v) => { try { localStorage[k] = v; } catch { /* private window */ } };

function look() {
  $('#mode').textContent = isDark() ? 'Light' : 'Dark';
  $('#shot').src = `assets/app-${root.dataset.pal}-${isDark() ? 'dark' : 'light'}.webp`;
  document.querySelectorAll('[name=pal]').forEach(i => { i.checked = i.value === root.dataset.pal; });
  if (F) paint();
}
document.querySelectorAll('[name=pal]').forEach(i => i.addEventListener('change', () => { root.dataset.pal = i.value; store('pal', i.value); look(); }));
$('#mode').addEventListener('click', () => { root.dataset.mode = isDark() ? 'light' : 'dark'; store('mode', root.dataset.mode); look(); });
night.addEventListener('change', look);

// Bilinear between cell centres; outside the first centre it holds the nearest cell.
function sample(a, px, py) {
  const i = Math.min(N - 1.001, Math.max(0, px * N - .5)), j = Math.min(N - 1.001, Math.max(0, py * N - .5));
  const i0 = i | 0, j0 = j | 0, s = i - i0, t = j - j0, k = j0 * N + i0;
  return (a[k] * (1 - s) + a[k + 1] * s) * (1 - t) + (a[k + N] * (1 - s) + a[k + N + 1] * s) * t;
}
function ramp(stops) {
  const c = stops.map(h => [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16)));
  return t => { const q = Math.min(.9999, Math.max(0, t)) * (c.length - 1), i = q | 0; return c[i].map((v, k) => v + (c[i + 1][k] - v) * (q - i)); };
}
function paint() {
  const cv = $('#field'), g = cv.getContext('2d'), a = F[shown], signed = shown !== 'speed';
  const top = shown === 'speed' ? 1 : shown === 'p' ? .12 : .5, col = ramp((signed ? DIV : MAP)[root.dataset.pal]);
  const small = new OffscreenCanvas(N, N), sg = small.getContext('2d'), im = sg.createImageData(N, N);
  for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) {
    const v = a[(N - 1 - j) * N + i], rgb = col(signed ? .5 + v / top / 2 : v / top), k = (j * N + i) * 4;
    im.data[k] = rgb[0]; im.data[k + 1] = rgb[1]; im.data[k + 2] = rgb[2]; im.data[k + 3] = 255;
  }
  sg.putImageData(im, 0, 0); cv.width = cv.height = 768; g.imageSmoothingQuality = 'high'; g.drawImage(small, 0, 0, 768, 768);
  $('#cut').style.borderColor = signed ? '#171c1f' : '#fff';
  $('#fname').textContent = NAMES[shown];
  still();
}

const T = $('#tracers'), tg = T.getContext('2d');
let dots = [];
const seed = d => { d.x = Math.random(); d.y = Math.random(); d.age = Math.random() * 260 | 0; d.path = []; return d; };
const ink = () => shown === 'speed' ? '255,255,255' : '23,28,31';
function step(d) {
  const h = .0042, u = sample(F.u, d.x, d.y), v = sample(F.v, d.x, d.y);   // midpoint rule
  const mx = d.x + u * h / 2, my = d.y + v * h / 2;
  d.x += sample(F.u, mx, my) * h; d.y += sample(F.v, mx, my) * h;
  d.path.push(d.x, d.y); if (d.path.length > 180) d.path.splice(0, 2);
  if (++d.age > 420 || d.x < 0 || d.x > 1 || d.y < 0 || d.y > 1) { seed(d); d.age = 0; }
}
function draw() {
  const w = T.width; tg.clearRect(0, 0, w, w); tg.lineWidth = w / 420; tg.strokeStyle = `rgba(${ink()},.6)`;
  tg.beginPath();
  for (const d of dots) { const p = d.path; if (p.length < 4) continue; tg.moveTo(p[0] * w, (1 - p[1]) * w); for (let i = 2; i < p.length; i += 2) tg.lineTo(p[i] * w, (1 - p[i + 1]) * w); }
  tg.stroke();
}
// Reduced motion: the same paths, drawn once and left alone.
function still() { if (!calm.matches || !F) return; for (const d of dots) { d.path = []; for (let i = 0; i < 90; i++) step(d); } draw(); }
let seen = true;
function loop() { if (calm.matches) return; if (seen && !document.hidden) { dots.forEach(step); draw(); } requestAnimationFrame(loop); }

function section() {
  const box = $('.view').getBoundingClientRect(), svg = $('#plot'), W = svg.clientWidth || 300, H = box.height;
  svg.setAttribute('viewBox', `0 0 ${W} ${H}`); svg.style.height = H + 'px';
  const X = u => 28 + (u + .5) / 1.5 * (W - 40), Y = h => H - h * H, at = Math.abs(x - .5) < .001;
  const pts = [[0, 0]]; for (let j = 0; j < N; j++) { const y = (j + .5) / N; pts.push([y, sample(F.u, x, y)]); } pts.push([1, x > 0 && x < 1 ? 1 : 0]);
  const grid = [-.5, 0, .5, 1].map(u => `<path d="M${X(u)} 0V${H}" stroke="var(--line)" ${u ? '' : 'stroke-width="2"'}/><text x="${X(u)}" y="${H + 20}" text-anchor="middle">${u}</text>`).join('')
    + [0, .5, 1].map(h => `<text x="18" y="${Y(h) + 5}" text-anchor="end">${h}</text>`).join('');
  svg.innerHTML = grid + `<path d="M${pts.map(([h, u]) => X(u).toFixed(1) + ' ' + Y(h).toFixed(1)).join('L')}" fill="none" stroke="var(--ink)" stroke-width="2.5"/>`
    + (at ? GHIA.map(([h, u]) => `<circle cx="${X(u)}" cy="${Y(h)}" r="5" fill="var(--field)" stroke="var(--dye)" stroke-width="2.5"/>`).join('') : '');
  $('#cut').style.left = x * 100 + '%';
  $('#where').textContent = `Section at x = ${x.toFixed(2)} m`;
  const lerp = h => { let i = 1; while (pts[i][0] < h) i++; const [a, b] = [pts[i - 1], pts[i]]; return a[1] + (b[1] - a[1]) * (h - a[0]) / (b[0] - a[0]); };
  const rms = Math.sqrt(GHIA.reduce((s, [h, u]) => s + (lerp(h) - u) ** 2, 0) / GHIA.length);
  $('#note').textContent = at ? `Circles: Ghia et al. (1982), RMS difference ${rms.toFixed(4)} m/s.` : 'Published points exist at x = 0.5.';
}
function move(v) { x = Math.abs(v - .5) < .015 ? .5 : Math.min(1, Math.max(0, v)); section(); }
$('#x').addEventListener('input', e => { const v = +e.target.value; x = v; section(); });
$('#x').addEventListener('change', e => { move(+e.target.value); });
$('.view').addEventListener('pointerdown', e => {
  const el = e.currentTarget, go = q => { if (!F) return; const b = el.getBoundingClientRect(); move((q.clientX - b.left) / b.width); $('#x').value = x; };
  el.setPointerCapture(e.pointerId); go(e); el.onpointermove = go; el.onpointerup = el.onpointercancel = () => { el.onpointermove = null; };
});
document.querySelectorAll('[data-f]').forEach(b => b.addEventListener('click', () => {
  shown = b.dataset.f; document.querySelectorAll('[data-f]').forEach(o => o.setAttribute('aria-pressed', o === b)); if (F) paint();
}));

// Rotating title. A click shows the next one and stops the timer; it waits while pointed at.
const TITLES = [
  "*water sounds*",
  "so it's a washing machine",
  "does the water get tired",
  "you said you were doing planes",
  "soup, seen from the side",
  "the small ones live downstairs",
  "sorry, wrong chat. nice vortex",
  "do not put fish in this",
  "who keeps moving the lid",
  "tea, after the spoon left",
  "[lid slides, indefinitely]",
  "[corner vortex, barely audible]",
  "(exit fluid, pursued by a lid)",
  "I was told there'd be an outlet",
  "[same vortex, slightly later]",
  "a lid nobody has ever met",
  "sir, this is a square cavity",
  "consider a spherical duck",
  "final_final_\u200bv7_\u200bconverged",
  "reviewer 2 wants a finer mesh",
  "Lost particle, last seen turning",
  "Tomorrow: the same vortex",
  "Please do not tap the fluid",
  "Contains no actual water",
];
const title = $('#title'), line = title.firstElementChild;
let deck = [], timer = 0;
function next() {
  if (!deck.length) deck = TITLES.filter(t => t !== line.textContent).sort(() => Math.random() - .5);
  const text = deck.pop();
  if (calm.matches) { line.textContent = text; return; }
  title.className = 'out';
  setTimeout(() => { title.className = 'in'; line.textContent = text; void title.offsetWidth; title.className = ''; }, 290);
}
line.textContent = TITLES[Math.random() * TITLES.length | 0];
title.addEventListener('click', () => { clearInterval(timer); next(); });
if (!calm.matches) timer = setInterval(() => { if (!document.hidden && !title.matches(':hover,:focus-visible')) next(); }, 6000);

look();
fetch('assets/cavity.bin').then(r => { if (!r.ok) throw new Error(r.status); return r.arrayBuffer(); }).then(buf => {
  const raw = new Int16Array(buf), part = k => Float32Array.from(raw.subarray(k * N * N, (k + 1) * N * N), v => v / 30000);
  F = { u: part(0), v: part(1), p: part(2) }; F.speed = F.u.map((u, i) => Math.hypot(u, F.v[i]));
  T.width = T.height = 840; dots = Array.from({ length: innerWidth < 700 ? 110 : 220 }, () => seed({}));
  for (let i = 0; i < 90; i++) dots.forEach(step);   // trails are there from the first frame
  draw();
  paint(); section(); new ResizeObserver(section).observe($('.view'));
  new IntersectionObserver(e => { seen = e[0].isIntersecting; }).observe($('.view'));
  calm.addEventListener('change', () => calm.matches ? still() : loop()); loop();
}).catch(() => { $('#note').textContent = 'The flow data could not be loaded.'; });

// Cool and Warm over one animation. shedding.mp4 has the Cool window above the Warm one,
// so both halves always show the same moment.
{
  const box = $('#wipe'), W = 1600, H = 966;
  const [range, button, c] = [box.querySelector('input'), box.querySelector('button'), box.querySelector('canvas').getContext('2d')];
  const film = Object.assign(document.createElement('video'), { muted: true, loop: true, playsInline: true, preload: 'none' });
  const still = new Image();
  let wanted = !calm.matches && !navigator.connection?.saveData, near = false, moving = false;

  const draw = () => {
    const from = film.readyState > 1 ? film : still.naturalWidth ? still : null, cut = Math.round(range.value / 100 * W);
    if (!from) return;
    if (cut > 0) c.drawImage(from, 0, 0, cut, H, 0, 0, cut, H);
    if (cut < W) c.drawImage(from, cut, H, W - cut, H, cut, 0, W - cut, H);
  };
  const next = () => { if (film.paused) { moving = false; return; } draw(); requestAnimationFrame(next); };
  const update = () => {
    if (wanted && near) film.play().catch(() => { wanted = false; update(); }); else film.pause();
    button.textContent = wanted ? 'Pause' : 'Play';
  };
  still.onload = draw;
  film.src = 'assets/shedding.mp4';
  film.addEventListener('playing', () => { if (!moving) { moving = true; next(); } });
  range.addEventListener('input', () => { box.style.setProperty('--pos', range.value + '%'); draw(); });
  button.addEventListener('click', () => { wanted = !wanted; update(); });
  new IntersectionObserver(([e]) => { near = e.isIntersecting; if (near && !still.src) still.src = 'assets/shedding.webp'; update(); }, { rootMargin: '200px' }).observe(box);
}
