// Search on the settings page: hides the rows that don't match, and the sections left empty.
(() => {
  const input = document.querySelector('#find'), found = document.querySelector('#found');
  const sections = [...document.querySelectorAll('.ref')];
  if (!sections.length) return;
  input.parentElement.hidden = false;
  const update = () => {
    const words = input.value.trim().toLowerCase().split(/\s+/).filter(Boolean);
    let count = 0;
    for (const section of sections) {
      let here = 0;
      for (const table of section.querySelectorAll('.scroll')) {
        let rows = 0;
        for (const row of table.querySelectorAll('tbody tr')) {
          const text = row.textContent.toLowerCase();
          row.hidden = !words.every(word => text.includes(word));
          rows += !row.hidden;
        }
        table.hidden = !rows;
        here += rows;
      }
      // Paragraphs explain the tables; while searching they would only be in the way.
      section.querySelectorAll(':scope > :not(h2):not(.scroll)').forEach(e => { e.hidden = words.length > 0; });
      section.hidden = !here;
      count += here;
    }
    found.textContent = !words.length ? '' : count === 0 ? 'Nothing. Try a shorter word.' : count === 1 ? '1 match' : count + ' matches';
  };
  input.addEventListener('input', update);
  update();
})();
