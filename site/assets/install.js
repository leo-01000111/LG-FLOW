// The install page. The page itself names a version that works without any of this; GitHub is
// asked for a newer one.
{
  const $ = s => document.querySelector(s), mb = n => (n / 1e6).toFixed(1) + ' MB', ua = navigator.userAgent;
  const known = { [$('#hash').textContent]: 'installer', 'c638cff51aacee937a5e6e16bf0364c8d1d9ec672703c146bcf39287241823fb': 'zip' };

  const phone = navigator.userAgentData?.mobile || /Android|iPhone|iPad/.test(ua) || (/Mac/.test(navigator.platform) && navigator.maxTouchPoints > 1);
  if (phone) {
    $('#here').textContent = 'LG-Flow runs on Windows computers, and this looks like a phone.';
    $('#setup').classList.remove('solid');
    if (navigator.share) {
      $('#send').hidden = false; $('#send').classList.add('solid');
      $('#send').addEventListener('click', () => navigator.share({ title: 'Install LG-Flow', url: location.origin + location.pathname }).catch(() => {}));
    }
  } else if (/Mac/.test(ua)) $('#here').textContent = 'This looks like a Mac, and there is no Mac version yet. The file below is for Windows.';
  else if (/Linux|X11/.test(ua)) $('#here').innerHTML = 'This looks like Linux, where you have to <a href="#linux">build it</a>. The file below is for Windows.';

  fetch('https://api.github.com/repos/leo-01000111/LG-FLOW/releases/latest').then(r => r.ok ? r.json() : Promise.reject()).then(r => {
    const setup = r.assets.find(a => /-setup\.exe$/.test(a.name)), zip = r.assets.find(a => /windows-x64\.zip$/.test(a.name));
    if (!setup || !zip || !setup.digest) return;
    const version = r.tag_name.replace(/^v/, ''), sum = a => a.digest?.replace('sha256:', '');
    $('#setup').href = setup.browser_download_url; $('#zip').href = zip.browser_download_url;
    $('#facts').textContent = `Version ${version}, ${mb(setup.size)}, ${new Date(r.published_at).toLocaleDateString('en-GB', { day: 'numeric', month: 'long', year: 'numeric' })}`;
    $('#zipsize').textContent = mb(zip.size); $('#ver').textContent = version; $('#hash').textContent = sum(setup);
    known[sum(setup)] = 'installer'; if (zip.digest) known[sum(zip)] = 'zip';
  }).catch(() => { /* the version written on the page stays */ });

  $('#copy').addEventListener('click', () => navigator.clipboard.writeText($('#hash').textContent).then(() => {
    $('#copy').textContent = 'Copied'; setTimeout(() => { $('#copy').textContent = 'Copy'; }, 1500);
  }));

  const drop = $('#drop'), say = (text, state) => { $('#verdict').textContent = text; drop.dataset.state = state; };
  async function check(file) {
    if (!file) return;
    say(`Reading ${file.name}`, '');
    try {
      const bits = await crypto.subtle.digest('SHA-256', await file.arrayBuffer());
      const which = known[Array.from(new Uint8Array(bits), b => b.toString(16).padStart(2, '0')).join('')];
      if (which) say(`Yes, ${file.name} is the ${which} from GitHub.`, 'good');
      else say(`No, ${file.name} is something else. It may be an older version, or the download broke off. Get it again and don’t open this one.`, 'bad');
    } catch { say('The browser could not read that file.', 'bad'); }
  }
  $('#file').addEventListener('change', e => { check(e.target.files[0]); e.target.value = ''; });
  drop.addEventListener('dragover', e => { e.preventDefault(); drop.dataset.state = 'over'; });
  drop.addEventListener('dragleave', () => { drop.dataset.state = ''; });
  drop.addEventListener('drop', e => { e.preventDefault(); check(e.dataTransfer.files[0]); });
}
