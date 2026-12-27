// SPDX-License-Identifier: MPL-2.0
// The FM-1 over USB (Web MIDI): what is on it read, and a .mtx file sent, as fm1-base's backup page does both (vendor/fm1usb.js).
import { PB, EXTRAS, Link } from './vendor/fm1usb.js';
import * as before from './three/fm1usb.js';

const samplesOf = (extras) => extras.find((x) => x.tag === 'LSMP');
// how each kind of standard version is read (its sample bank's size differs); which one an FM-1 has is in its identity
const READ = { eight: { PB, samples: samplesOf(EXTRAS) }, three: { PB: before.PB, samples: samplesOf(before.EXTRAS) } };
const EIGHT = 200, kindOn = (id) => (versionOf(id) >= EIGHT ? 'eight' : 'three');      // (FM-1_13000200 on)
const EIGHT_KITS = 400, versionOf = (id) => Number(id.split('_')[1].slice(2));      // (0.4 on: a drum kit for every track)
const PICKED = 'fm1-ports';
const fail = (code, text) => Object.assign(new Error(text), { code });

/** 'yes', 'browser' (it has no Web MIDI) or 'page' (this copy of the page may not use it) */
export function usable() {
  const policy = document.permissionsPolicy ?? document.featurePolicy;
  if (policy?.allowsFeature && policy.features?.().includes('midi') && !policy.allowsFeature('midi')) return 'page';
  return navigator.requestMIDIAccess ? 'yes' : 'browser';
}

let access = null, ports = [];
try { ports = JSON.parse(localStorage.getItem(PICKED) ?? '[]').filter((x) => typeof x === 'string'); } catch { /* none kept */ }

async function connect(only = null) {
  if (!access) {
    try { access = await navigator.requestMIDIAccess({ sysex: true }); } catch {
      throw window.top === window ? fail('denied', 'The browser did not allow MIDI. Allow it in the site settings by the address bar, then try again.') : fail('page', '');
    }
  }
  try { return await PB.find(access, (i, o) => new Link(i, o), ports, only); } catch (e) {
    if (e.code === 'notfound') throw Object.assign(fail('notfound', 'No FM-1 with MiniTraxFM was found. Connect it with a USB data cable, close other apps that use its MIDI, and try again.'), { ports: PB.others(access, ports) });
    if (e.code === 'model') throw fail('model', /FM-1_43/.test(e.message) ? 'This FM-1 has the SD version of MiniTraxFM. Pick SD in step 1, or install the standard version.' : 'This FM-1 has other firmware. Install MiniTraxFM standard first.');
    throw e;
  }
}

/** a port the person picked from the list 'notfound' gives: asked, and remembered when an FM-1 answers */
export async function tryPort(name) {
  const { link } = await connect(name);
  link.close();
  if (!ports.includes(name)) ports.push(name);
  try { localStorage.setItem(PICKED, JSON.stringify(ports)); } catch { /* until the page is closed */ }
}

const plain = (e) => (e.code === 'lost' ? 'The FM-1 was disconnected, or a piece went missing on the way. Try again.'
  : e.code === 'stopped' ? 'The FM-1 stopped answering. Turn it off and on, then try again.'
  : e.message.replaceAll("LOOM-8's", "the FM-1's").replaceAll('LOOM-8', 'the FM-1').replace(/Press (Back up|Restore) again/, 'Try again').replace(/^the/, 'The'));

/** everything on the FM-1 as a .mtx file, and which kind it has. on(step, share): 'find', 'song' (share: bytes so far), 'samples' (0 to 1) */
export async function readAll(on = () => {}) {
  on('find');
  const { link, id } = await connect(), kind = kindOn(id), { PB: own, samples } = READ[kind];
  try {
    on('song', 0);
    const { image, flags } = await own.backup(link, (n) => on('song', n));
    on('samples', 0);
    const data = await samples.backup(link, (f) => on('samples', f));
    return { kind, file: PB.join(image, [{ tag: samples.tag, data }]), playing: !!(flags & 1) };
  } catch (e) { throw fail(e.code, plain(e)); } finally { link.close(); }
}

const REFUSED = {
  [PB.PLAYING]: 'The FM-1 is playing. Stop it, then send again. Nothing was changed.',
  [PB.DECLINED]: 'HOME was pressed on the FM-1, so nothing was changed.',
  [PB.TIMEOUT]: 'SEL was not pressed on the FM-1 within a minute, so nothing was changed. Send again when you are ready.',
  14: "The FM-1 doesn't have room for this. Nothing was changed.",
};

/** a .mtx or .mtxpack file, for this kind, onto the FM-1. (An FM-1 with eight takes both.) own: it has a Rhythm song with a track each. on(step, share from 0 to 1): 'find', 'song', 'ask' (the question on its screen), 'samples' */
export async function sendAll(file, kind, on = () => {}, own = false) {
  const { image, sections } = PB.split(file), SAMPLES = READ[kind].samples, data = sections.find((s) => s.tag === SAMPLES.tag)?.data;
  on('find');
  const { link, id } = await connect();
  let code;
  try {
    if (kind === 'eight' && kindOn(id) === 'three') throw fail('three', 'This pack needs the 8-song MiniTraxFM. Your FM-1 has the 3-song version, so nothing was sent. Install the 8-song version first.');
    if (own && versionOf(id) < EIGHT_KITS) throw fail('shared', 'Rhythm songs with a track each need MiniTraxFM 0.4 or newer. Your FM-1 has an older one, so nothing was sent.');
    on('song', 0);
    try { code = await PB.restore(link, image, (what, pct) => (what === 'ask' ? on('ask') : on('song', pct / 100))); } catch (e) { throw fail(e.code, plain(e)); }
    if (code) throw fail('refused', REFUSED[code] ?? `The FM-1 could not take the song: ${PB.ERRORS[code] ?? `error ${code}`}.`);
    if (!data) return;
    on('samples', 0);
    try { await SAMPLES.restore(link, data, (f) => on('samples', f)); } catch (e) { throw fail('samples', `The song is on the FM-1, but not its samples. ${plain(e)} Send it again.`); }
  } finally { link.close(); }
}
