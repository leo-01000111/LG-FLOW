// Colour set and light or dark, on every page. Pictures follow: data-pal ones exist per colour
// set, data-look ones per colour set and light or dark.
const root = document.documentElement, night = matchMedia('(prefers-color-scheme: dark)');
const isDark = () => (root.dataset.mode || (night.matches ? 'dark' : 'light')) === 'dark';
const store = (k, v) => { try { localStorage[k] = v; } catch { /* private window */ } };

function look() {
  const pal = root.dataset.pal, mode = isDark() ? 'dark' : 'light';
  document.querySelector('#mode').textContent = isDark() ? 'Light' : 'Dark';
  document.querySelectorAll('[name=pal]').forEach(i => { i.checked = i.value === pal; });
  document.querySelectorAll('[data-pal]:not(html)').forEach(i => { i.src = `assets/${i.dataset.pal}-${pal}.webp`; });
  document.querySelectorAll('[data-look]').forEach(i => { i.src = `assets/${i.dataset.look}-${pal}-${mode}.webp`; });
  dispatchEvent(new Event('look'));
}
document.querySelectorAll('[name=pal]').forEach(i => i.addEventListener('change', () => { root.dataset.pal = i.value; store('pal', i.value); look(); }));
document.querySelector('#mode').addEventListener('click', () => { root.dataset.mode = isDark() ? 'light' : 'dark'; store('mode', root.dataset.mode); look(); });
night.addEventListener('change', look);
look();
