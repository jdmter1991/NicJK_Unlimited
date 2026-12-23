// The tab "Fighters": every fighter of rots.dat with his characters, moves and animations, and the logs of fights in the game
// ("rots log NAME"). Everything plays in the same view as the other tabs.
'use strict';

const kinds = ['', 'attack', 'fast', 'strong', 'Force', 'counter', 'block', 'reaction', 'grab', 'for two', 'on the ground', 'in the air', 'saber lock'];
const percent = value => value === null ? 'set by the game' : Math.round(value * 100) + ' %';
const between = ([low, high]) => low < 0 && high < 0 ? 'any' : low + ' to ' + high;

export function fights(page) {
  const {node, get, sheet, listOf, matches, guard, show, play, holdAt, seconds, say, shown} = page;
  const now = {all: null, logs: [], profile: null, body: null, move: null, filter: '', kind: 'attack', log: null, change: null, who: ''};

  const table = pairs => node('table', {}, pairs.filter(Boolean).map(([name, value]) => node('tr', {}, node('th', {scope: 'row'}, name), node('td', {}, String(value)))));

  async function open(name, body) {
    if (!now.profile || now.profile.name !== name) now.profile = await get('fighter', {name});
    const mine = now.profile.bodies.map(b => b.name);
    if (body === undefined) body = mine.includes(now.body) ? now.body : mine[0];
    if (body && body !== now.body) { now.body = body; await show(body); }
  }

  async function choose(name) {
    now.log = now.change = now.move = null; sheet();
    await open(name); draw();
    const first = now.profile.moves.find(m => m.kinds.includes('attack') && m.row && m.row.damage) || now.profile.moves[0];
    if (first) await playMove(first);
  }

  async function playMove(move) {
    now.move = move; draw();
    if (move.clip) await play(move.clip); else say(move.name + ' has no animation of its own.');
  }

  function aboutMove(move) {
    const row = move.row;
    return table([['Animation', move.clip || 'none'], ['Length', move.ticks + ' ticks, ' + seconds(move.ticks)], move.speed !== 1 && ['Speed', move.speed],
      ['Kind', move.kinds.join(', ') || 'other'], row && ['Damage', row.damage ? row.damage + ' (Versus doubles it)' : 'none of its own'], row && ['Power', row.power],
      row && row.force > 0 && ['Force', row.force], row && ['Distance of the target', between(row.range)], row && row.recovery > 0 && ['Recovery', row.recovery],
      row && row.flags.length > 0 && ['Rules', row.flags.join(', ')], row && row.against && ['Answers', row.against], move.next && ['Followed by', move.next],
      ['Function in the original', move.address]]);
  }

  function drawFighter() {
    const p = now.profile, list = node('div', {});
    const fill = () => {
      const some = p.moves.filter(m => (!now.kind || m.kinds.includes(now.kind)) && matches(m.name + ' ' + m.clip + ' ' + (m.row ? m.row.flags.join(' ') : ''), now.filter));
      list.replaceChildren(node('p', {className: 'soft'}, some.length + ' of ' + p.moves.length),
        listOf(some.map(m => ({id: m.name, title: m.name, more: m.clip + (m.row && m.row.damage ? ', damage ' + m.row.damage + ', power ' + m.row.power : ''), move: m})),
          now.move && now.move.name, guard(e => playMove(e.move))));
      list.lastChild.style.maxHeight = '38vh';
    };
    fill();
    return [node('h2', {}, p.name),
      node('div', {className: 'group wrap', role: 'group', 'aria-label': 'Character'}, p.bodies.map(b => node('button', {'aria-pressed': String(b.name === now.body),
        onclick: guard(async () => { await open(p.name, b.name); draw(); if (now.move) await playMove(now.move); })}, b.title))),
      table([['Health', p.health], ['Force', p.force], ['Can be finished below', p.critical], ['Lightsabers', p.blades], ['Size', p.scale], ['Body', p.radius + ' wide, ' + p.height + ' high']]),
      now.move && node('h2', {}, now.move.name), now.move && aboutMove(now.move),
      node('h2', {}, 'Moves'),
      node('p', {}, node('select', {'aria-label': 'Kind of move', onchange: e => { now.kind = e.target.value; fill(); }},
        kinds.map(k => node('option', {value: k, selected: k === now.kind}, k || 'all kinds'))), ' ',
      node('input', {type: 'search', placeholder: 'Filter, for example lunge', value: now.filter, 'aria-label': 'Filter the moves', oninput: e => { now.filter = e.target.value; fill(); }})),
      list,
      node('details', {}, node('summary', {}, 'Counters (' + p.counters.length + ')'),
        node('p', {className: 'soft'}, 'While an attacker holds a window open, his target may answer with this move. The chance counts for computer opponents.'),
        table(p.counters.map(c => [c.window, c.to + ', ' + percent(c.chance)]))),
      node('details', {}, node('summary', {}, 'His own versions of moves (' + p.instead.length + ')'), table(p.instead.map(s => [s.of, s.to + (s.always ? '' : ', at times')])))];
  }

  // ------------------------------------------------------------------------------------------------------------------ logs
  async function openLog(name) {
    now.log = await get('log', {name}); now.change = null; now.who = '';
    draw();
  }

  const title = who => { const f = now.log.fighters.find(f => f.who === who); return f ? f.rules + ' (' + who + ')' : who; };

  function drawLog() {
    const events = new Map();
    for (const e of now.log.events) events.set(e.tick, [...(events.get(e.tick) || []), e]);
    const ticks = [...new Set([...now.log.changes.map(c => c.tick), ...events.keys()])].sort((a, b) => a - b), rows = [];
    for (const tick of ticks) {
      for (const c of now.log.changes) {
        if (c.tick === tick && (!now.who || c.who === now.who)) rows.push(node('tr', {},
          node('td', {}, tick), node('td', {}, title(c.who)), node('td', {}, node('button', {onclick: guard(() => showChange(c))}, c.sequence)),
          node('td', {}, c.until - c.tick + 1), node('td', {}, c.why), node('td', {}, c.buttons), node('td', {}, c.health), node('td', {}, c.force), node('td', {}, c.distance), node('td', {}, c.windows)));
      }
      for (const e of events.get(tick) || []) {
        if (!now.who || e.attacker === now.who || e.victim === now.who) rows.push(node('tr', {className: 'soft'}, node('td', {}, tick), node('td', {}, title(e.attacker)),
          node('td', {colSpan: 8}, (e.kind === 'shot' ? 'bolt at ' : e.kind === 'blocked' ? 'blocked by ' : 'hits ') + title(e.victim) + ': ' + e.attack
            + (Number(e.damage) ? ', damage ' + e.damage + ', health left ' + e.health_left : '') + (e.victim_plays !== '-' ? ', plays ' + e.victim_plays : ''))));
      }
    }
    sheet(node('table', {}, node('thead', {}, node('tr', {}, ['Tick', 'Who', 'Move', 'Ticks', 'Why', 'Keys', 'Health', 'Force', 'Distance', 'Open windows'].map(h => node('th', {}, h)))), node('tbody', {}, rows)));
  }

  async function showChange(change) {              // the move of one line, at the frame where the log has it
    now.change = change; sheet();
    const fighter = now.all && now.all.find(f => f.name.toLowerCase() === change.class.toLowerCase());
    if (!fighter) throw new Error('No fighter "' + change.class + '".');
    if (fighter.bodies.length) await open(fighter.name);
    draw();
    await play(change.animation);
    holdAt(Number(change.frame) / 60);
  }

  function drawChange() {
    const l = now.log, c = now.change;
    return [node('h2', {}, 'Log ' + l.name),
      node('p', {className: 'soft'}, l.ticks + ' ticks, ' + seconds(l.ticks) + ', ' + l.changes.length + ' moves, ' + l.events.length + ' blows' + (l.left_out ? '. ' + l.left_out + ' more moves are left out.' : '')),
      node('div', {className: 'group wrap', role: 'group', 'aria-label': 'Fighter'}, [['', 'Everybody'], ...l.fighters.map(f => [f.who, title(f.who)])].map(([who, text]) => node('button', {
        'aria-pressed': String(now.who === who), onclick: () => { now.who = who; now.change = null; draw(); }}, text))),
      c && node('p', {}, node('button', {onclick: () => { now.change = null; draw(); }}, 'Back to the log')),
      c && node('h2', {}, title(c.who) + ' at tick ' + c.tick),
      c && table(Object.entries(c).filter(([name, value]) => name !== 'until' && value !== '' && value !== '-').map(([name, value]) => [name.replaceAll('_', ' '), value]))];
  }

  function draw() {
    if (!shown()) return;
    page.left(node('h2', {}, 'Fighters'),
      listOf((now.all || []).map(f => ({id: f.name, title: f.name, more: f.bodies.map(b => b.name).join(', ') || 'no character of his own'})), now.log ? null : now.profile && now.profile.name, guard(e => choose(e.id))),
      node('h2', {}, 'Logs of fights'),
      now.logs.length ? listOf(now.logs.map(l => ({id: l.name, title: l.name, more: new Date(l.time * 1000).toLocaleString()})), now.log && now.log.name, guard(e => openLog(e.id)))
        : node('p', {className: 'soft'}, page.status().logs ? 'No log in ' + page.status().logs + ' yet.' : 'Start the tool with --logs and the folder rots_logs of NicJK. "rots log NAME" in the game writes them.'));
    if (now.log) { page.right(...drawChange().filter(Boolean)); if (!now.change) drawLog(); } else if (now.profile) page.right(...drawFighter().filter(Boolean));
  }

  return async function openTab() {
    if (!now.all) now.all = await get('fighters');
    now.logs = await get('logs');
    now.body = null;                               // another tab may show somebody else
    if (now.log) { now.change = null; draw(); } else await choose(now.profile ? now.profile.name : now.all[0].name);
  };
}
