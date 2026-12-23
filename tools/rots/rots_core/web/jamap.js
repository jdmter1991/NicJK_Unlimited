// Which bones of the game and of Jedi Academy's skeleton belong together: a part of the tab "Characters" for the version on Jedi
// Academy's skeleton. Also the tree of a skeleton.
'use strict';

const colour = (confidence, hand) => hand ? 'ok' : confidence >= 0.8 ? '' : confidence >= 0.5 ? 'look' : 'soft';
const percent = value => Math.round(value * 100) + ' %';

export function skeletonTree(node, view, slot) {      // the bones of a figure in the view, each under its parent; the mouse marks one
  const f = view.figures[slot];
  if (!f) return null;
  const {bones, parents} = f.header, depth = i => parents[i] < 0 ? 0 : 1 + depth(parents[i]);
  const order = [], walk = i => { order.push(i); parents.forEach((p, k) => { if (p === i) walk(k); }); };
  parents.forEach((p, i) => { if (p < 0) walk(i); });
  return node('div', {className: 'scroll tree', onmouseleave: () => { view.pick = []; }}, order.map(i =>
    node('div', {style: 'padding-left:' + (6 + depth(i) * 12) + 'px', onmouseenter: () => { view.pick = [bones[i]]; }}, bones[i])));
}

export function bonesOf(page) {
  const {node, get, post, guard, say, again, folder, view} = page;
  let now = null, asked = '';                          // the answer of the tool, changed by the hand of the user

  const mine = () => ({drives: Object.fromEntries(now.drives.filter(d => d.hand).map(d => [d.bone, d.to])),
    follows: Object.fromEntries(now.follows.filter(f => f.hand).map(f => [f.bone, f.to]))});

  function line(entry, options, first, second) {
    const change = e => {
      entry.hand = e.target.value !== '';
      entry.to = entry.hand ? (Array.isArray(entry.to) ? [e.target.value] : e.target.value) : entry.table;
      cells[0].className = colour(entry.confidence, entry.hand);
    };
    const shown = to => Array.isArray(to) ? to.join(' + ') : to, one = Array.isArray(entry.to) ? entry.to[0] : entry.to;
    const cells = [node('td', {className: colour(entry.confidence, entry.hand)}, entry.bone), node('td', {}, node('select', {'aria-label': first + ' ' + entry.bone, onchange: change},
      node('option', {value: '', selected: !entry.hand}, shown(entry.table) + ' (the tool)'),
      options.map(o => node('option', {value: o, selected: entry.hand && one === o}, o))))];
    const other = shown(entry.found) !== shown(entry.table) ? ', proposed: ' + shown(entry.found) : '';
    return node('tr', {title: percent(entry.confidence) + ', ' + entry.why + other, onmouseenter: () => { view.pick = second(entry); }}, cells,
      node('td', {className: other ? 'look' : 'soft', style: 'white-space:nowrap'}, percent(entry.confidence)));
  }

  function draw(box) {
    const differ = [...now.drives, ...now.follows].filter(e => String(e.found) !== String(e.table)).length, low = [...now.drives, ...now.follows].filter(e => e.confidence < 0.7).length;
    const names = [...now.bones].sort();
    box.replaceChildren(
      node('p', {className: 'soft'}, 'Skeleton ' + now.set + (now.file ? ', with your mapping ' + now.file : '') + '. The tool found ' + now.drives.length + ' bones by names, tree and places; '
        + (differ ? differ + ' differ from its table' : 'all as in its table') + (low ? ', ' + low + ' are worth a look' : '') + '. Hover for the reason. Green: set by hand.'),
      node('h2', {}, 'Jedi Academy\'s bone takes its turns from'),
      node('div', {className: 'scroll', onmouseleave: () => { view.pick = []; }}, node('table', {}, now.drives.map(d => line(d, names, 'Source of', e => [e.bone, ...[].concat(e.to)])))),
      node('h2', {}, 'The skin of the game\'s bone goes to'),
      node('div', {className: 'scroll', onmouseleave: () => { view.pick = []; }}, node('table', {}, now.follows.map(f => line(f, now.targets, 'Skin of', e => [e.bone, e.to])))),
      node('p', {className: 'group'},
        node('button', {className: 'main', title: 'Makes the figure anew in memory; nothing is written', onclick: guard(async () => { say('Making the skeleton anew ...'); now = await post('ja/bones', {name: now.name, ...mine()}); draw(box); await again(); })}, 'Apply'),
        node('button', {onclick: guard(async () => { now = await post('ja/bones', {name: now.name, drives: {}, follows: {}}); draw(box); await again(); })}, 'Start over'),
        node('button', {title: 'Writes ja_map_' + now.set + '.json into the folder of the export', onclick: guard(async () => { say('Kept in ' + (await post('ja/bones/keep', {name: now.name, folder: folder(), ...mine()})).path); })}, 'Keep')),
      node('p', {className: 'soft'}, 'An export uses what is kept in its folder. The table that comes with the tool and the skeletons of the game stay as they are.'));
  }

  return who => {                                      // the box for a character; asks the tool only when it is opened
    const box = node('div', {}, node('p', {className: 'soft'}, 'Reading the bones ...'));
    return {box, fill: guard(async () => {
      if (!now || now.name !== who) { asked = who; const found = await get('ja/bones', {name: who}); if (asked !== who) return; now = found; }
      draw(box);
    })};
  };
}
