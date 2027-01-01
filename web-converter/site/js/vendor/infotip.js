// SPDX-License-Identifier: MPL-2.0
// The i button of the RosettaGM converters (RosettaGM, js/infotip.js)
// The "i" button of TracksDECK and RhythmDECK (Ian, 22 Dec 2026) and, through js/loadstep.js, of
// the converter pages (24 Dec 2026): help text that used to stand on the page, in a box that shows while the mouse is over the button (or the box), and stays open
// after a click until another click, a click elsewhere or Esc.

const GAP = 8;
let count = 0;

/** parent: where the box goes; inside the page's own step when its text belongs to that step.
    @returns {{ btn: HTMLButtonElement, pop: HTMLElement, set(text: string): void, hide(): void }} */
export function infoTip(text = '', label = 'Help for this view', parent = document.body) {
  const pop = document.createElement('div');
  pop.className = 'infopop';
  pop.id = `infopop-${++count}`;
  pop.setAttribute('role', 'note');
  pop.hidden = true;
  const btn = document.createElement('button');
  btn.type = 'button';
  btn.className = 'btn small infobtn';
  btn.textContent = 'i';
  btn.setAttribute('aria-label', label);
  btn.setAttribute('aria-expanded', 'false');
  btn.setAttribute('aria-controls', pop.id);
  parent.append(pop);

  let pinned = false, timer = null;
  // Above the button when the text fits there, else on the side with more room; inside the window.
  function place() {
    const r = btn.getBoundingClientRect();
    if (!r.width) { hide(); return; }   // its panel is no longer shown
    pop.style.maxHeight = '';
    const above = r.top - 2 * GAP, below = window.innerHeight - r.bottom - 2 * GAP;
    const up = pop.offsetHeight <= above || above >= below;
    pop.style.maxHeight = `${Math.max(80, up ? above : below)}px`;
    pop.style.top = `${up ? r.top - GAP - pop.offsetHeight : r.bottom + GAP}px`;
    pop.style.left = `${Math.max(GAP, Math.min(r.left, document.documentElement.clientWidth - pop.offsetWidth - GAP))}px`;
  }
  function show() {
    clearTimeout(timer);
    if (!pop.textContent) return;
    pop.hidden = false;
    btn.setAttribute('aria-expanded', 'true');
    place();
  }
  function hide() {
    clearTimeout(timer);
    pinned = false;
    pop.hidden = true;
    btn.classList.remove('on');
    btn.setAttribute('aria-expanded', 'false');
  }
  // A moment's grace, so the mouse can cross from the button to the box.
  const leave = () => { clearTimeout(timer); if (!pinned) timer = setTimeout(hide, 200); };
  for (const el of [btn, pop]) {
    el.addEventListener('pointerenter', (e) => { if (e.pointerType === 'mouse') show(); });
    el.addEventListener('pointerleave', (e) => { if (e.pointerType === 'mouse') leave(); });
  }
  btn.addEventListener('click', (e) => {
    if (pinned) hide();
    else { pinned = true; btn.classList.add('on'); show(); }
    if (e.detail) btn.blur();   // after a mouse click, Space and Enter still play and edit
  });
  document.addEventListener('pointerdown', (e) => { if (!pop.hidden && !btn.contains(e.target) && !pop.contains(e.target)) hide(); }, true);
  // Esc closes the box first; pressed again it does what it does on the page.
  window.addEventListener('keydown', (e) => { if (e.key === 'Escape' && !pop.hidden) { e.stopPropagation(); hide(); } }, true);
  window.addEventListener('resize', () => { if (!pop.hidden) place(); });
  window.addEventListener('scroll', (e) => { if (!pop.hidden && e.target !== pop) place(); }, true);

  function set(t) {
    if (t === pop.textContent) return;
    pop.textContent = t;
    if (!pop.hidden) place();
  }
  set(text);
  return { btn, pop, set, hide };
}
