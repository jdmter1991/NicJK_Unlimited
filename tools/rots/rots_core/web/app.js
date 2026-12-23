// The page of "rots.py serve". Four areas: the characters of the game, how they fight (fights.js), the combat tables, the porting tool.
'use strict';
import {View, parts} from './view.js';
import {fights} from './fights.js';
import {bonesOf, skeletonTree} from './jamap.js';

const hash = new URLSearchParams(location.hash.slice(1));
const key = hash.get('key') || sessionStorage.getItem('rots-key') || '';
sessionStorage.setItem('rots-key', key);
const $ = id => document.getElementById(id);

function node(kind, more = {}, ...inside) {
  const out = document.createElement(kind);
  for (const [name, value] of Object.entries(more)) {
    if (name.startsWith('on')) out.addEventListener(name.slice(2), value);
    else if (name in out && name !== 'list') out[name] = value;
    else out.setAttribute(name, value);
  }
  out.append(...inside.flat().filter(x => x !== null && x !== undefined && x !== false));
  return out;
}

async function answer(what, ask, post) {
  const query = post || !ask ? '' : '?' + new URLSearchParams(ask);
  const reply = await fetch('/api/' + what + query, {headers: {'X-Rots-Key': key}, ...(post ? {method: 'POST', body: JSON.stringify(ask || {})} : {})});
  if (reply.ok) return reply;
  if (reply.status === 403) throw new Error('This page has lost its key. Open the address that the tool printed when it started.');
  let text = reply.statusText;
  try { text = (await reply.json()).error; } catch { /* no JSON */ }
  throw new Error(text);
}
const get = async (what, ask) => (await answer(what, ask)).json();
const post = async (what, ask) => (await answer(what, ask, true)).json();
const file = (what, ask) => '/api/' + what + '?' + new URLSearchParams({...ask, key});

function tell(text, kind = '') {                     // a line for the user; a table or a report that covers the view carries it as well
  const line = () => node('span', {className: kind}, text);
  $('caption').replaceChildren(line());
  $('told')?.remove();
  if (!$('sheet').hidden) { $('sheet').prepend(node('p', {id: 'told'}, line())); $('sheet').scrollTop = 0; }
}
function fail(error) { tell(error.message || String(error), 'error'); }
const guard = work => async (...a) => { try { return await work(...a); } catch (e) { fail(e); } };

// ------------------------------------------------------------------------------------------------------------- the view
let view = null, status = {}, shownTab = '';
const seconds = ticks => (ticks / 60).toFixed(2) + ' s';

function startView() {
  view = new View($('view'));
  view.onTime = t => {
    $('time').value = Math.round(1000 * t / view.seconds);
    $('tick').value = 'tick ' + Math.round(t * 60) + ' of ' + Math.round(view.seconds * 60);
    if (!view.loop && view.playing && t >= view.seconds) hold();
  };
  const hold = () => { view.playing = false; $('play').textContent = 'Play'; };
  $('play').onclick = () => {
    if (view.playing) return hold();
    if (view.time >= view.seconds) view.time = 0;
    view.playing = true; $('play').textContent = 'Pause';
  };
  $('stop').onclick = () => { hold(); view.time = 0; view.onTime(0); };
  $('loop').onchange = () => { view.loop = $('loop').checked; };
  $('time').oninput = () => {
    view.playing = false; $('play').textContent = 'Play';
    view.time = $('time').value / 1000 * view.seconds; view.onTime(view.time);
  };
  $('speed').onchange = () => { view.speed = Number($('speed').value); };
  $('front').onclick = () => frame();
  for (const box of document.querySelectorAll('[data-option]')) box.onchange = () => { view.options[box.dataset.option] = box.checked; };
  document.addEventListener('keydown', e => {
    if (e.key === ' ' && !/INPUT|SELECT|BUTTON|TEXTAREA/.test(e.target.tagName)) { e.preventDefault(); $('play').click(); }
  });
}

function frame() {
  const height = Math.max(20, ...view.figures.filter(Boolean).map(f => f.height));
  view.turn = 0; view.lift = 0.1; view.centre = [0, 0, height * 0.52];
  view.far = Math.max(height * 1.35, view.figures[1] ? 130 : 0, ...view.figures.filter(Boolean).map(f => f.wide));
}

function sheet(...inside) {                          // something else in the middle, or nothing: the view
  $('sheet').hidden = !inside.length; $('stage').style.visibility = inside.length ? 'hidden' : '';
  $('sheet').replaceChildren(...inside);
}

function listOf(entries, chosen, choose, empty = 'Nothing matches.') {
  const box = node('div', {className: 'list'});
  if (!entries.length) box.append(node('p', {className: 'soft', style: 'padding:0 8px'}, empty));
  for (const e of entries) {
    box.append(node('button', {'aria-current': String(e.id === chosen), onclick: ev => {
      box.querySelectorAll('[aria-current=true]').forEach(b => b.setAttribute('aria-current', 'false'));
      ev.currentTarget.setAttribute('aria-current', 'true'); choose(e);
    }}, e.title, e.more ? node('small', {}, e.more) : null));
  }
  return box;
}

const matches = (text, wanted) => wanted.toLowerCase().split(/\s+/).every(w => text.toLowerCase().includes(w));

// ---------------------------------------------------------------------------------------------------------- characters
const people = {all: [], sets: null, who: null, side: 'original', clip: null, clips: [], filter: '', list: 'clips', profiles: {}, asked: 0};
const short = clip => clip.split('/').pop();

function setOf(who) { return people.sets && people.sets.find(s => s.bodies.includes(who)); }

async function showPerson(who, side = people.side) {
  const mine = ++people.asked, clip = people.clip;
  people.who = who; people.side = side;
  $('caption').textContent = side === 'original' ? 'Loading ...' : 'Making the version for Jedi Academy ...';
  view.clear();
  const wanted = side === 'both' ? ['original', 'ja'] : [side];
  if (side !== 'original' && !people.sets) people.sets = await get('ja/sets');
  people.clips = await get('clips', {name: who});
  for (const [slot, one] of wanted.entries()) {
    const data = await parts(await answer(one === 'ja' ? 'ja/model' : 'model', {name: who}));
    if (mine !== people.asked) return;
    view.setModel(slot, data, path => file(one === 'ja' ? 'ja/texture' : 'texture', {path}));
  }
  frame(); drawPeople();
  const own = people.clips.map(c => c.name), set = setOf(who);
  const first = own.includes(clip) ? clip : own.find(n => set ? short(n) === set.moves.find(m => m.name === 'BOTH_STAND2')?.clip : n.endsWith('_nav_idle_combat')) || own[0];
  await playClip(first);
}

async function playClip(name, move) {
  const mine = ++people.asked;
  people.clip = name;
  const texts = [];
  for (const [slot, f] of view.figures.entries()) {
    const ja = people.side === 'ja' || slot === 1;
    try {
      const data = await parts(await (ja ? answer('ja/clip', {name: people.who, clip: short(name), low: move && move.lifted ? 1 : 0}) : answer('clip', {name: people.who, clip: name})));
      if (mine !== people.asked) return;
      view.setClip(slot, data);
      const root = {place: 'stays in place', bones: 'its way lies in the bones', controller: 'its way moves the player', hybrid: 'its way and flight move the player'}[data.header.root] || 'root motion "' + data.header.root + '"';
      texts.push((ja ? 'On Jedi Academy\'s skeleton' : 'Original') + ': ' + data.header.ticks + ' ticks, ' + root + (data.partner ? ', for two' : ''));
    } catch (e) {
      if (mine !== people.asked) return;
      f.clip = null; texts.push((ja ? 'On Jedi Academy\'s skeleton: ' : 'Original: ') + e.message);
    }
  }
  $('caption').textContent = [name + (move ? ' as ' + move.name + (move.to !== undefined ? ', ticks ' + move.from + ' to ' + move.to : '') : ''), ...texts].join('\n');
}

function drawPeople() {
  if (shownTab !== 'characters') return;
  const set = setOf(people.who), info = people.all.find(p => p.name === people.who);
  $('left').replaceChildren(node('h2', {}, 'Characters'),
    listOf(people.all.map(p => ({id: p.name, title: p.title, more: p.name + ', fights as ' + p.rules})), people.who, guard(e => showPerson(e.id))),
    node('h2', {}, 'Export for NicJK'), exportBox(), cacheBox());
  const sides = [['original', 'Original'], ['ja', 'Jedi Academy'], ['both', 'Compare']];
  const list = node('div', {});
  const fill = () => {
    const moves = people.list === 'moves' && set;
    const entries = moves ? set.moves.map(m => ({id: m.name, title: m.name, more: m.clip + ' - ' + (m.why || ''), move: m}))
      : people.clips.map(c => ({id: c.name, title: c.name, more: seconds(c.ticks) + ', root motion "' + c.root + '"' + (c.paired ? ', for two' : '')}));
    list.replaceChildren(listOf(entries.filter(e => matches(e.title + ' ' + e.more, people.filter)), people.clip, guard(e => {
      if (!e.move) return playClip(e.id);
      const whole = people.clips.find(c => short(c.name) === e.move.clip);
      return playClip(whole ? whole.name : e.move.clip, e.move);
    })));
    list.firstChild.style.maxHeight = 'calc(100vh - 330px)';
  };
  $('right').replaceChildren(
    node('h2', {}, info ? info.title : 'No character chosen'),
    info && node('p', {className: 'soft'}, 'Skeleton ' + info.rig + ', lightsabers ' + info.hilts.join(', ')),
    node('div', {className: 'group', role: 'group', 'aria-label': 'Version'}, sides.map(([id, text]) => node('button', {
      'aria-pressed': String(people.side === id), disabled: id !== 'original' && !status.ja, title: id !== 'original' && !status.ja ? 'Start the tool with --ja for this' : '',
      onclick: guard(() => showPerson(people.who, id))}, text))),
    node('h2', {}, 'Animations'),
    set ? node('div', {className: 'group'}, [['clips', 'All of the character'], ['moves', 'Moves of Jedi Academy']].map(([id, text]) => node('button', {
      'aria-pressed': String(people.list === id), onclick: () => { people.list = id; drawPeople(); }}, text))) : '',
    ...skeletonBoxes(),
    node('p', {}, node('input', {type: 'search', placeholder: 'Filter, for example atk fo', value: people.filter, 'aria-label': 'Filter the animations', oninput: e => { people.filter = e.target.value; fill(); }})),
    list);
  fill();
}

let mapping = null;
function skeletonBoxes() {                           // the trees of the shown skeletons, and which of their bones belong together
  if (!view || !view.figures.length) return [];
  const out = view.figures.map((f, slot) => fold(f.header.bones.length + ' bones' + (people.side === 'ja' || slot ? ' of Jedi Academy' : ' of the original'), skeletonTree(node, view, slot)));
  if (people.side === 'original') return out;
  mapping ??= bonesOf({node, get, post, guard, view, folder: () => people.folder ?? status.output ?? '', say: text => { $('caption').textContent = text; }, again: () => showPerson(people.who)});
  const {box, fill} = mapping(people.who), whole = fold('Which bones belong together', box);
  whole.addEventListener('toggle', () => { if (whole.open) fill(); });
  if (whole.open) fill();
  return [...out, whole];
}

function cacheBox() {
  const box = node('div', {});
  const whole = fold('What lies in the cache', box);
  const fill = guard(async () => {
    const c = await get('cache');
    box.replaceChildren(node('p', {className: 'soft'}, c.folder ? c.folder + '. Every file is made again when it is missing.' : 'Started without --cache: nothing is kept between two starts.'),
      node('table', {}, c.files.map(f => node('tr', {title: f.time}, node('td', {}, f.name, node('small', {className: 'soft', style: 'display:block'}, f.what)), node('td', {}, (f.size / 1e6).toFixed(1) + ' MB')))));
  });
  whole.addEventListener('toggle', () => { if (whole.open) fill(); });
  if (whole.open) fill();
  return whole;
}

function exportBox() {
  const rows = people.all.map(p => node('tr', {}, node('td', {}, p.title, node('br'), node('span', {className: 'soft'}, p.name)), node('td', {}, node('select', {'aria-label': 'Version of ' + p.title, onchange: e => { people.profiles[p.name] = e.target.value; }},
    [['', 'no'], ['native', 'original'], ['ja', 'Jedi Academy'], ['both', 'both']].map(([v, t]) => node('option', {value: v, selected: (people.profiles[p.name] || '') === v}, t))))));
  const all = value => { for (const p of people.all) people.profiles[p.name] = value; drawPeople(); };
  const folder = node('input', {type: 'text', value: people.folder ?? status.output ?? '', placeholder: 'Folder for the files', 'aria-label': 'Folder for the files', oninput: e => { people.folder = e.target.value; }});
  return node('div', {},
    node('p', {className: 'soft'}, 'Original: own skeleton and combat of the game. Jedi Academy: its skeleton, moves and combat. Both can be installed side by side.'),
    node('div', {className: 'scroll', style: 'max-height:180px'}, node('table', {}, rows)),
    node('p', {className: 'group'}, node('button', {onclick: () => all('both')}, 'All, both'), node('button', {onclick: () => all('')}, 'None')),
    node('p', {}, folder),
    node('button', {className: 'main', onclick: guard(async () => {
      const profiles = Object.fromEntries(Object.entries(people.profiles).filter(([, v]) => v));
      if (!Object.keys(profiles).length) throw new Error('Choose a version for at least one character.');
      follow(await post('export', {profiles, folder: folder.value}));
    })}, 'Export'));
}

// ------------------------------------------------------------------------------------------------------- combat tables
const combat = {all: [], name: null, filter: '', rows: []};

async function showTable(name) {
  combat.name = name; combat.rows = (await get('table', {name})).rows;
  drawTable();
}

function drawTable() {
  const [head, ...rows] = combat.rows;
  const used = head ? head.map((h, i) => h || rows.some(r => r[i])) : [];
  const keep = row => row.filter((_, i) => used[i]);
  sheet(node('table', {}, node('thead', {}, node('tr', {}, keep(head || []).map(h => node('th', {}, h)))),
    node('tbody', {}, rows.filter(r => matches(r.join(' '), combat.filter)).map(r => node('tr', {}, keep(head.map((_, i) => r[i] || '')).map(c => node('td', {}, c)))))));
}

async function drawCombat() {
  if (!combat.all.length) combat.all = await get('tables');
  if (shownTab !== 'combat') return;
  $('left').replaceChildren(node('h2', {}, 'Tables of the game'), listOf(combat.all.map(t => ({id: t.name, title: t.name.slice(2), more: t.kind})), combat.name, guard(e => showTable(e.id))));
  $('right').replaceChildren(node('h2', {}, 'Find in the table'),
    node('input', {type: 'search', value: combat.filter, 'aria-label': 'Find in the table', oninput: e => { combat.filter = e.target.value; drawTable(); }}),
    node('h2', {}, 'What this is'),
    node('p', {className: 'soft'}, 'These are the game\'s own tables: damage and force of every attack, what a hit does to whom, and which part of the body a blow meets. The ROTS fighters of NicJK use them unchanged.'));
  await showTable(combat.name || 'a_anakin');
}

// ------------------------------------------------------------------------------------------------------------- porting
const port = {models: null, problems: [], about: null, model: null, fighter: '', filter: '', only: true, settings: null, state: null, batch: new Set(), classes: {}, sheet: '', title: '',
  look: null, skeletons: null, skin: '', view: 'original', kept: {}, folds: new Set()};
const fresh = () => structuredClone(port.about.settings);

async function drawPort() {
  if (!status.ja) {
    $('left').replaceChildren(node('h2', {}, 'Porting tool'), node('p', {}, 'Start the tool with --ja and the base folder of Jedi Academy to choose one of its models.'));
    $('right').replaceChildren(); return;
  }
  if (!port.about) { port.about = await get('port/targets'); port.settings ??= port.about.settings; }
  if (!port.models) {
    $('left').replaceChildren(node('p', {}, 'Looking for player models ...')); $('caption').textContent = '';
    port.models = await get('port/models'); port.problems = await get('port/problems');
  }
  if (shownTab !== 'port') return;
  if (!port.model) {
    const s = await get('port/state');
    if (s.model) {
      Object.assign(port, {state: s, model: s.model, settings: s.settings, fighter: s.fighter, view: 'result', look: await get('port/look', {model: s.model})});
      port.skeletons = await get('port/skeletons', {model: s.model});
    }
  }
  drawModels(); drawSteps();
  if (port.model) await showPort(); else $('caption').textContent = 'Choose a model of Jedi Academy. Nothing is converted until you ask for it.';
}

function drawModels() {
  const box = node('div', {style: 'flex:1;min-height:0;display:flex'});
  const fill = () => {
    const shown = port.models.filter(m => matches(m.name + ' ' + m.pack, port.filter) && (!port.only || m.portable));
    const list = node('div', {className: 'list'});
    for (const m of shown) {
      list.append(node('div', {className: 'row'},
        node('input', {type: 'checkbox', className: 'fixed', style: 'margin-left:8px', checked: port.batch.has(m.name), disabled: !m.portable, 'aria-label': m.name + ' for the batch', onchange: guard(async e => {
          e.target.checked ? port.batch.add(m.name) : port.batch.delete(m.name);
          if (e.target.checked && !port.classes[m.name]) port.classes[m.name] = (port.kept[m.name] || {}).fighter || (await get('port/suggest', {model: m.name})).class;
          drawSteps();
        })}),
        node('button', {'aria-current': String(m.name === port.model), disabled: !m.bones_id, onclick: guard(() => lookAt(m.name))}, m.name,
          node('small', {}, m.portable ? m.bones + ' bones, ' + m.triangles + ' triangles, ' + m.shown_height + ' units high' : m.reason))));
    }
    if (!shown.length) list.append(node('p', {className: 'soft', style: 'padding:0 8px'}, 'Nothing matches.'));
    box.replaceChildren(list);
  };
  const more = node('input', {type: 'text', placeholder: 'Folder or .pk3', 'aria-label': 'Further folder or pack', list: 'beside'});
  $('left').replaceChildren(node('h2', {}, '1. Model of Jedi Academy'),
    node('input', {type: 'search', value: port.filter, placeholder: 'Filter ' + port.models.length + ' models', 'aria-label': 'Filter the models', oninput: e => { port.filter = e.target.value; fill(); }}),
    node('label', {}, node('input', {type: 'checkbox', checked: port.only, onchange: e => { port.only = e.target.checked; fill(); }}), ' only those that can be ported'), box,
    ...(port.problems.length ? [fold('Files that cannot be read: ' + port.problems.length, ...port.problems.map(p => node('p', {className: 'look'}, p)))] : []),
    fold('Models from another folder', node('datalist', {id: 'beside'}, port.about.beside.map(f => node('option', {value: f}))), more,
      node('p', {}, node('button', {onclick: guard(async () => {
        const name = port.model, again = port.state;
        port.about.more = (await post('port/add', {path: more.value})).more; port.state = null;             // the tool has let go of the open model
        port.models = await get('port/models'); port.problems = await get('port/problems'); drawModels();
        if (name && port.model === name) await lookAt(name);
        if (again && port.model === name) await convert();
      })}, 'Add')), port.about.more.length ? node('p', {className: 'soft'}, 'Added: ' + port.about.more.join(', ')) : null));
  fill();
}

function fold(title, ...inside) {                    // stays open when the page is drawn again
  const id = title.replace(/\d+/g, '');
  return node('details', {open: port.folds.has(id), ontoggle: e => { e.target.open ? port.folds.add(id) : port.folds.delete(id); }}, node('summary', {}, title), inside);
}

async function lookAt(name) {                        // the model as it is; what was set for another one is kept
  if (name !== port.model) {
    if (port.model) port.kept[port.model] = {settings: port.settings, fighter: port.fighter, title: port.title};
    const kept = port.kept[name] || {};
    Object.assign(port, {model: name, settings: kept.settings || fresh(), fighter: kept.fighter || '', title: kept.title || '', state: null, look: null, skeletons: null, skin: '', sheet: ''});
  }
  port.view = 'original';
  drawModels(); drawSteps(); view.clear(); $('caption').textContent = 'Loading ...';
  port.look = await get('port/look', {model: name});
  if (port.model !== name) return;
  drawSteps(); await showPort();
  const found = await get('port/skeletons', {model: name});
  if (port.model === name) { port.skeletons = found; drawSteps(); }
}

async function convert() {                           // in memory only, nothing is written
  const name = port.model, {size, ...rest} = port.settings;
  follow(await post('port/open', {model: name, class: port.fighter, folder: folder(), settings: size ? {...rest, size} : rest}), async state => {
    if (port.model !== name) return;
    port.state = state; port.settings = state.settings; port.fighter = state.fighter; port.sheet = '';
    if (port.batch.has(name)) port.classes[name] = state.fighter;
    if (!['result', 'after'].includes(port.view)) port.view = 'result';
    drawSteps(); if (shownTab === 'port') await showPort();
  });
}

async function showPort(which = port.view) {
  const mine = ++people.asked, model = port.model;
  port.view = which; port.sheet = ''; sheet(); drawSteps(); view.clear(); view.pick = [];
  const load = async (slot, what, ask, start) => {
    const data = await parts(await answer(what, ask));
    if (mine !== people.asked) return false;
    view.setModel(slot, data, path => file('port/texture', {path: start + path}));
    return true;
  };
  const converted = which === 'result' || which === 'after';
  if (!await (converted ? load(0, 'port/model', {marks: which === 'after' ? 1 : 0}, '') : load(0, 'port/original', {model, skin: port.skin}, 'original/'))) return;
  if ((which === 'before' || which === 'after') && !await load(1, 'port/target', {rest: which === 'before' ? 1 : 0}, '')) return;
  const box = document.querySelector('[data-option=bones]');
  if (which === 'before' || which === 'after') { box.checked = view.options.bones = true; }
  frame();
  if (converted) { const all = port.state.clips; await playPorted(all.some(c => c.name === port.clip) ? port.clip : all[0].name); }
  else $('caption').textContent = which === 'original' ? model + ' as it is, not converted' : model + ' with its own bones, left; ' + port.state.title + ' with the skeleton of the game, right\nBones that belong together have one colour.';
}

async function playPorted(name) {
  const mine = ++people.asked;
  port.clip = name;
  const data = await parts(await answer('port/clip', {clip: name}));
  if (mine !== people.asked) return;
  view.figures.forEach((_, slot) => view.setClip(slot, data));
  $('caption').textContent = port.state.model + ' as ' + port.state.fighter + (port.view === 'after' ? ', left with the bones it had; ' + port.state.title + ', right' : '') + '\n' + name;
}

function showSheet(what) {                           // a picture or the report instead of the view
  port.sheet = port.sheet === what ? '' : what; drawSteps();
  if (!port.sheet) return sheet();
  if (what === 'picture') return sheet(node('img', {src: file('port/picture', {at: Date.now()}), alt: 'The original and the result side by side in several poses'}));
  const text = node('pre', {}, port.report || 'Loading ...');
  sheet(text);
  if (!port.report) guard(async () => { text.textContent = await (await answer('port/report')).text(); })();
}

const swatch = region => node('span', {className: 'swatch', style: 'background:rgb(' + (port.about.tints[region] || [0, 0, 0]).map(v => Math.round(v * 255)).join() + ')'});
const outline = bones => node('pre', {}, bones.map(b => '  '.repeat(b.depth) + b.name).join('\n'));

function lookBox(l) {
  const missing = [...new Set(l.shaders.flatMap(x => x.missing))];
  return [node('h2', {}, '2. The model as it is'),
    node('p', {className: 'soft'}, l.pack + ', skeleton ' + l.skeleton.split('/').slice(-2).join('/') + ' from ' + l.skeleton_pack),
    l.skins.length ? node('select', {'aria-label': 'Skin', onchange: guard(e => { port.skin = e.target.value; return showPort('original'); })},
      node('option', {value: ''}, 'skin that it wears first'), l.skins.map(n => node('option', {value: n, selected: n === port.skin}, n))) : node('p', {className: 'look'}, 'It has no skin file.'),
    fold(l.bones.length + ' bones', outline(l.bones)),
    fold(l.surfaces.length + ' surfaces', node('div', {className: 'scroll'}, node('table', {}, l.surfaces.map(x => node('tr', {title: x.shader}, node('td', {}, x.name), node('td', {className: 'soft'}, x.kind),
      node('td', {}, x.kind === 'bolt' ? '' : x.triangles[0] + ' triangles')))))),
    fold(l.shaders.length + ' shaders and their packs', node('pre', {}, l.shaders.map(x => x.name + '\n    ' + ([...new Set(x.textures.map(t => t.pack))].join(', ') || 'no picture')
      + (x.missing.length ? '\n    missing: ' + x.missing.join(', ') : '')).join('\n'))),
    fold(l.others.length + ' other files', node('pre', {}, l.others.join('\n') || 'none')),
    missing.length ? node('p', {className: 'look'}, 'Missing: ' + missing.join(', ')) : null];
}

function bonesBox(mapping, regions, known) {
  const mine = port.settings.bones;
  return [node('div', {className: 'scroll', onmouseleave: () => { view.pick = []; }}, node('table', {}, mapping.map(m => node('tr', {title: m.why, onmouseenter: () => { view.pick = [m.bone, m.to]; }},
      node('td', {className: m.confidence >= 0.9 ? '' : m.confidence >= 0.6 ? 'look' : 'soft'}, swatch(regions[m.bone]), m.bone),
      node('td', {}, node('select', {'aria-label': 'Goes to, for ' + m.bone, onchange: e => { e.target.value ? mine[m.bone] = e.target.value : delete mine[m.bone]; }},
        node('option', {value: '', selected: !mine[m.bone]}, (m.to || 'nothing') + (mine[m.bone] ? '' : ' (found)')),
        known.map(k => node('option', {value: k, selected: mine[m.bone] === k}, k)))))))),
    node('p', {className: 'soft'}, 'Yellow: worth a look. Grey: moves with its parent. The view marks the bones of the line below the mouse.')];
}

function skeletonBox() {
  const chosen = port.fighter || (port.look && port.look.suggestion[0]), found = (port.skeletons || []).find(k => k.classes.some(c => c.name === chosen));
  if (!found) return [node('p', {className: 'soft'}, port.skeletons ? '' : 'Reading the skeletons of the game ...')];
  const c = found.classes.find(x => x.name === chosen);
  return [node('p', {className: 'soft'}, found.rig + ': ' + found.bones.length + ' bones, root ' + found.root + '; for ' + found.characters.join(', ') + '. ' + c.title + ' has ' + c.clips + ' animations and '
      + (c.hilts.length === 1 ? 'one hilt' : c.hilts.length + ' hilts') + (c.cape ? ', moves a cape' : '') + (c.face ? '' : ', does not move the face') + '.' + (found.lacks.length ? ' Without ' + found.lacks.join(', ') + '.' : '')),
    found.match && node('p', {className: {ready: 'ok', look: 'look', no: 'bad'}[found.match.state]}, found.match.text),
    fold(found.bones.length + ' bones of the skeleton', outline(found.bones))];
}

function drawSteps() {
  if (shownTab !== 'port') return;
  const s = port.state, set = port.settings, inside = [];
  if (!port.model) inside.push(node('p', {className: 'soft'}, 'The steps appear here when a model is chosen.'));
  else {
    const kinds = [['original', 'Original', 'The model as it is'], ['before', 'Skeletons', 'Both skeletons at rest, before anything is moved'],
      ['result', 'Result', 'The converted model in the original animations'], ['after', 'Compare', 'The converted model with the bones it had, beside the original character']];
    inside.push(node('div', {className: 'group', role: 'group', 'aria-label': 'What is shown'}, kinds.map(([id, text, about]) => node('button', {
      'aria-pressed': String(port.view === id && !port.sheet), disabled: id !== 'original' && !s, title: id !== 'original' && !s ? 'Convert the model first' : about, onclick: guard(() => showPort(id))}, text))));
    if (port.view !== 'original' || !s) inside.push(node('div', {className: 'legend'}, Object.keys(port.about.tints).filter(r => r !== 'other').map(r => node('span', {}, swatch(r), port.about.meaning[r] || r))));
    if (port.look) inside.push(...lookBox(port.look));
    inside.push(node('h2', {}, '3. Fighter whose skeleton and combat it gets'),
      node('select', {'aria-label': 'Fighter', onchange: guard(e => { port.fighter = e.target.value; drawSteps(); return s && convert(); })},
        node('option', {value: '', selected: !port.fighter}, 'as proposed'),
        port.about.targets.map(t => node('option', {value: t.name, selected: t.name === port.fighter}, t.title))));
    if (port.look) inside.push(node('p', {className: 'soft'}, 'Proposed: ' + port.look.suggestion[0] + ' (' + port.look.suggestion[1] + ')'));
    inside.push(...skeletonBox());
    if (!s && port.look) inside.push(fold('Bones by hand', ...bonesBox(port.look.mapping, port.look.regions, port.about.parts)));
    if (!s) inside.push(node('button', {className: 'main', onclick: guard(convert)}, 'Convert and try'), node('p', {className: 'soft'}, 'This writes nothing. The model of Jedi Academy stays as it is.'));
  }
  if (s) {
    inside.push(node('h2', {}, '4. Bones'), ...bonesBox(s.mapping, s.regions, [...port.about.parts, ...s.bones]),
    s.profile ? node('p', {className: 'soft'}, 'With the mapping kept in ' + s.profile + '. "Start over" comes back to it; delete this file to forget it.') : null,
    fold(s.alone.length + ' bones of the skeleton without a partner', node('pre', {}, s.alone.map(b => b.name + ': ' + b.why).join('\n') || 'none')));
    const start = f => set.fit[f] ?? s.start[f] ?? 1;
    inside.push(node('h2', {}, '5. Fit'), node('p', {className: 'soft'}, '1: the joints move to those of the fighter. 0: they stay as in the model.'),
      node('table', {}, port.about.sliders.map(f => {
        const shown = node('output', {}, String(start(f)));
        return node('tr', {}, node('td', {}, f), node('td', {}, node('input', {type: 'range', min: 0, max: 1, step: 0.05, value: start(f), 'aria-label': f, oninput: e => { set.fit[f] = Number(e.target.value); shown.value = e.target.value; }})), node('td', {}, shown));
      })),
      node('div', {className: 'row'}, node('label', {}, 'Size'), node('input', {type: 'text', value: set.size ?? '', placeholder: 'found: ' + s.facts.size, 'aria-label': 'Size', onchange: e => { const v = e.target.value.trim().replace(',', '.'); set.size = v === '' ? null : v; }})),
      turnBox(set, s),
      node('p', {}, node('label', {}, node('input', {type: 'checkbox', checked: set.face, onchange: e => { set.face = e.target.checked; }}), ' the face moves')),
      node('p', {}, node('label', {}, 'Cape ', node('input', {type: 'text', value: set.cape, title: 'auto, off, or names of surfaces with commas', onchange: e => { set.cape = e.target.value || 'auto'; }}))),
      node('p', {}, node('label', {}, node('input', {type: 'checkbox', checked: set.textures === 'copy', onchange: e => { set.textures = e.target.checked ? 'copy' : 'keep'; }}), ' put the textures into the new pack')),
      node('div', {className: 'group'}, node('button', {className: 'main', onclick: guard(convert)}, 'Apply'),
        node('button', {onclick: guard(() => { port.settings = fresh(); return convert(); })}, 'Start over'),
        node('button', {title: 'Keeps the bones and the fit for all models on the same skeleton', onclick: guard(async () => { s.profile = (await post('port/keep', {folder: folder()})).path; drawSteps(); tell('Kept in ' + s.profile); })}, 'Keep')));
    const tried = s.clips.filter(c => c.kind), others = s.clips.filter(c => !c.kind), option = c => node('option', {value: c.name, selected: c.name === port.clip}, (c.kind ? c.kind + ': ' : '') + short(c.name));
    inside.push(node('h2', {}, '6. Try it'), node('select', {'aria-label': 'Animation', onchange: guard(e => ['result', 'after'].includes(port.view) ? playPorted(e.target.value) : (port.clip = e.target.value, showPort('result')))},
        node('optgroup', {label: 'Used for the checks'}, tried.map(option)), node('optgroup', {label: 'All others of ' + s.title}, others.map(option))),
      node('div', {className: 'group', style: 'margin-top:6px'}, node('button', {'aria-pressed': String(port.sheet === 'picture'), onclick: () => showSheet('picture')}, 'Picture of all steps'),
        node('button', {'aria-pressed': String(port.sheet === 'report'), onclick: () => { port.report = ''; showSheet('report'); }}, 'Report')),
      node('h2', {}, '7. Checks'), ...s.checks.map(c => node('div', {className: c.level.toLowerCase()}, c.what + ': ', node('span', {style: 'color:var(--text)'}, c.text))),
      s.every ? null : node('p', {}, node('button', {title: 'Takes about a minute', onclick: guard(async () => follow(await post('port/check'), state => { if (port.model === state.model) { port.state = state; drawSteps(); } }))}, 'Try all ' + s.clips.length + ' animations')));
    const name = node('input', {type: 'text', value: s.result, 'aria-label': 'Name of the new model'}), title = node('input', {type: 'text', value: port.title, placeholder: 'Name that players see', 'aria-label': 'Name that players see', oninput: e => { port.title = e.target.value; }});
    const accept = node('input', {type: 'checkbox'});
    inside.push(node('h2', {}, '8. Export'), node('p', {}, name), node('p', {}, title), node('p', {}, folderBox()),
      node('p', {}, node('label', {}, accept, ' also when a check says it does not fit')),
      node('button', {className: 'main', onclick: guard(async () => follow(await post('port/export', {name: name.value, title: title.value, folder: folder(), accept: accept.checked}),
        done => { if (shownTab === 'port' && port.model === s.model) { port.report = done.report; port.sheet = ''; showSheet('report'); } }))}, 'Export ' + s.model));
  }
  if (port.batch.size) {
    const own = m => m === port.model ? port.settings : (port.kept[m] || {}).settings;
    const rows = [...port.batch].sort().map(m => node('tr', {}, node('td', {}, m, own(m) && JSON.stringify(own(m)) !== JSON.stringify(port.about.settings) ? node('div', {className: 'soft'}, 'with its own settings') : null),
      node('td', {}, node('select', {'aria-label': 'Fighter for ' + m, onchange: e => { port.classes[m] = e.target.value; }},
        port.about.targets.map(t => node('option', {value: t.name, selected: port.classes[m] === t.name}, t.title))))));
    if (rows.length > 1) rows.push(node('tr', {}, node('td', {}, 'all of them'), node('td', {}, node('select', {'aria-label': 'Fighter for all of them',
      onchange: e => { for (const m of port.batch) port.classes[m] = e.target.value; drawSteps(); }},
      node('option', {value: '', disabled: true, selected: true}, 'choose'), port.about.targets.map(t => node('option', {value: t.name}, t.title))))));
    inside.push(node('h2', {}, 'Several models at once'), node('div', {className: 'scroll'}, node('table', {}, rows)), s ? '' : node('p', {}, folderBox()),
      node('p', {className: 'soft'}, 'What you set for a model above counts here too. Models that fail a check are left out.'),
      node('button', {onclick: guard(async () => follow(await post('port/export', {folder: folder(), models: [...port.batch].sort().map(m => ({model: m, class: port.classes[m], settings: own(m) || {}}))})))}, 'Export ' + (port.batch.size > 1 ? port.batch.size + ' models' : [...port.batch][0])));
  }
  const at = $('right').scrollTop;
  $('right').replaceChildren(...inside.filter(Boolean)); $('right').scrollTop = at;
}

const folder = () => port.folder ?? status.output ?? '';
const folderBox = () => node('input', {type: 'text', value: folder(), placeholder: 'Folder for the files', 'aria-label': 'Folder for the files', oninput: e => { port.folder = e.target.value; }});

function turnBox(set, s) {
  const limbs = Object.keys(s.facts.pose || {});
  const which = node('select', {'aria-label': 'Limb to turn'}, limbs.map(l => node('option', {value: l}, l + (set.turns[l] ? ' *' : ''))));
  const angles = [0, 1, 2].map(i => node('input', {type: 'text', 'aria-label': 'Degrees about ' + 'XYZ'[i], placeholder: 'XYZ'[i], onchange: () => {
    const texts = angles.map(a => a.value.trim().replace(',', '.'));                  // what is no number the tool refuses with a sentence
    texts.some(t => t && Number(t) !== 0) ? set.turns[which.value] = texts.map(t => t || 0) : delete set.turns[which.value];
  }}));
  const fill = () => angles.forEach((a, i) => { a.value = (set.turns[which.value] || [])[i] || ''; });
  which.onchange = fill; fill();
  return node('div', {}, node('p', {className: 'soft', style: 'margin-bottom:4px'}, 'Turn a limb by more degrees than were found'), which, node('div', {className: 'row', style: 'margin-top:4px'}, angles));
}

// --------------------------------------------------------------------------------------------------------------- a job
let waiting = null, asking = false;

function follow(job, done) {
  $('told')?.remove(); $('caption').querySelector('.error')?.remove();              // what was refused before is over
  waiting = done || null; showJob(job); if (!asking) poll();
}

function showJob(job) {
  $('job').hidden = !job.title;
  if (!job.title) return;
  $('jobtitle').textContent = job.title;
  const last = job.lines[job.lines.length - 1] || '', made = job.result && job.result.written, failed = job.result && job.result.failed;
  $('jobline').textContent = job.state === 'runs' ? last || 'starting ...' : job.state === 'failed' ? 'did not work: ' + last : job.state === 'cancelled' ? 'stopped'
    : (made ? 'finished: ' + made.join(', ') : 'finished') + (failed && failed.length ? '; did not work: ' + failed.join(', ') : '');
  $('jobline').className = job.state === 'failed' || (failed && failed.length) ? 'error' : '';
  $('jobstop').hidden = job.state !== 'runs';
  $('jobtext').textContent = [...job.lines, ...((job.result && job.result.notes) || [])].join('\n');
}

async function poll() {
  asking = true;
  try {
    for (;;) {
      const job = await get('job');
      showJob(job);
      if (job.state !== 'runs') { const done = waiting; waiting = null; if (job.state === 'done' && done) await done(job.result); return; }
      await new Promise(next => setTimeout(next, 400));
    }
  } catch (e) { fail(e); } finally { asking = false; }
}
$('joblines').onclick = () => { $('jobtext').hidden = !$('jobtext').hidden; };
$('jobstop').onclick = guard(() => post('cancel'));

// ---------------------------------------------------------------------------------------------------------------- start
async function showBody(name) {                      // the original for another tab, without the lists of this one
  const mine = ++people.asked;
  view.clear(); $('caption').textContent = 'Loading ...';
  const data = await parts(await answer('model', {name}));
  if (mine !== people.asked) return;
  view.setModel(0, data, path => file('texture', {path}));
  people.who = name; people.side = 'original'; frame();
}
const openFights = fights({
  node, get, sheet, listOf, matches, guard, seconds, show: showBody, play: name => playClip(name), status: () => status, shown: () => shownTab === 'fights',
  say: text => { $('caption').textContent = text; }, left: (...a) => $('left').replaceChildren(...a), right: (...a) => $('right').replaceChildren(...a),
  holdAt: time => { view.playing = false; $('play').textContent = 'Play'; view.time = Math.min(time, view.seconds); view.onTime(view.time); }});
const tabs = {characters: async () => { drawPeople(); await showPerson(people.who || people.all[0].name); }, fights: openFights, combat: drawCombat, port: drawPort};

const openTab = guard(async name => {
  shownTab = name; port.sheet = ''; people.asked++;
  history.replaceState(null, '', '#' + new URLSearchParams({key, tab: name}));
  for (const b of $('tabs').children) b.setAttribute('aria-pressed', String(b.dataset.tab === name));
  sheet(); view.clear(); $('caption').textContent = ''; $('right').replaceChildren(); $('left').replaceChildren();
  await tabs[name]();
});

guard(async () => {
  status = await get('status');
  $('folders').textContent = status.game + (status.ja ? '  |  ' + status.ja : ''); $('folders').title = $('folders').textContent;
  people.all = await get('characters');
  startView();
  for (const b of $('tabs').children) b.onclick = () => openTab(b.dataset.tab);
  if (status.problems.length) fail(new Error(status.problems.join('\n')));
  const job = await get('job'); if (job.state === 'runs') follow(job);
  await openTab(tabs[hash.get('tab')] ? hash.get('tab') : 'characters');
})();

// Inside another program (the module for Durasteel Studio) that has tabs of its own and chooses them through the address.
$('tabs').hidden = hash.has('inside');
window.addEventListener('hashchange', () => {
  const name = new URLSearchParams(location.hash.slice(1)).get('tab');
  if (tabs[name] && name !== shownTab) openTab(name);
});
