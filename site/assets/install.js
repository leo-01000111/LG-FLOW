// The install page. The page itself names a version that works without any of this; GitHub is
// asked for a newer one.
{
  const $ = s => document.querySelector(s), mb = n => (n / 1e6).toFixed(1) + ' MB', ua = navigator.userAgent;
  // Everything there is to download: its name on GitHub, its link and size on the page, what it is.
  const files = [
    { name: /-setup\.exe$/, link: '#setup', what: 'Windows installer', hash: '175cfbdac9cfd7b324cc75d50eaa229025719ebad3d69a1022894bc04b35d2bf' },
    { name: /windows-x64\.zip$/, link: '#zip', size: '#zipsize', what: 'Windows zip', hash: '36bffff76ca1c45d8061ebc70737cc036f9af8c34aeae771c897b8cee054660f' },
    { name: /mac-arm64\.zip$/, link: '#macfile', size: '#macsize', what: 'Mac zip', hash: '8ae535ae0f6b2121a69260958ebd8a86c0c8db93a61ce76de856b2657b219293' },
    { name: /linux-x64\.tar\.gz$/, link: '#linuxfile', size: '#linuxsize', what: 'Linux archive', hash: 'de2d1197c4e06027227b3f79b66983fbe01e9b6a3dd03950505dd7d2326d525a' },
  ];
  const known = Object.fromEntries(files.map(f => [f.hash, f.what]));
  let mine = files[0];  // the one behind the big button

  const phone = navigator.userAgentData?.mobile || /Android|iPhone|iPad/.test(ua) || (/Mac/.test(navigator.platform) && navigator.maxTouchPoints > 1);
  if (phone) {
    $('#here').textContent = 'LG-Flow runs on Windows, Mac and Linux computers, and this looks like a phone.';
    $('#setup').classList.remove('solid');
    if (navigator.share) {
      $('#send').hidden = false; $('#send').classList.add('solid');
      $('#send').addEventListener('click', () => navigator.share({ title: 'Install LG-Flow', url: location.origin + location.pathname }).catch(() => {}));
    }
  } else if (/Mac/.test(ua)) offer(files[2], '#mac', 'For Macs with an Apple processor (M1 or later). It’s free, and there is no account to make. macOS stops the first start, and <a href="#mac">this gets you past that</a>.');
  else if (/Linux|X11/.test(ua)) offer(files[3], '#linux', 'For 64-bit Linux. It’s free, and there is no account to make. <a href="#linux">What it needs</a> is a short list.');

  // Puts the file for a Mac or for Linux behind the big button, and the Windows steps away.
  function offer(file, section, text) {
    mine = file;
    $('#here').innerHTML = text;
    $('#setup').href = $(file.link).href; $('#setup').textContent = `Download for ${section === '#mac' ? 'Mac' : 'Linux'}`;
    $('#facts').textContent = `Version ${$('#ver').textContent}, ${$(file.size).textContent}`;
    $('#windows').hidden = true; $('#windows').parentElement.after($(section));
    $('#which').textContent = `the ${file.what}`; $('#hash').textContent = file.hash;
  }

  fetch('https://api.github.com/repos/leo-01000111/LG-FLOW/releases/latest').then(r => r.ok ? r.json() : Promise.reject()).then(r => {
    const version = r.tag_name.replace(/^v/, ''), found = files.map(f => r.assets.find(a => f.name.test(a.name)));
    if (!found[files.indexOf(mine)]?.digest) return;
    files.forEach((f, k) => {
      const a = found[k], sum = a?.digest?.replace('sha256:', '');
      if (!a) return;
      if (sum) known[sum] = f.what;
      if (f.size) { $(f.link).href = a.browser_download_url; $(f.size).textContent = mb(a.size); }
      if (f !== mine) return;
      $('#setup').href = a.browser_download_url; $('#hash').textContent = sum;
      $('#facts').textContent = `Version ${version}, ${mb(a.size)}, ${new Date(r.published_at).toLocaleDateString('en-GB', { day: 'numeric', month: 'long', year: 'numeric' })}`;
    });
    $('#ver').textContent = version;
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
