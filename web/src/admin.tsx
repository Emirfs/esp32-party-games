// Admin tab: start a game with its options, run the current one, manage
// players and the box. Never shows hidden information.

import { useState } from 'preact/hooks';
import { t, tOr } from './i18n';
import { PlayerRow } from './lobby';
import { Qr, wifiQrText } from './qr';
import type { GameInfo, GameOptions } from './types';
import { clock, GAME_ICONS, nameOf, PhaseTitle, useApp } from './ui';

interface OptionSpec {
  defaults: GameOptions;
  flags: string[];
  /** [name, min, max, step], ranges as in docs/protocol.md. */
  numbers: [string, number, number, number][];
}

/** Each game's start options; a game missing here starts with the box's defaults. */
const OPTION_SPECS: Record<string, OptionSpec> = {
  vampires: {
    defaults: { revealRole: true, ghostsSeeRoles: true, suspicion: true, jester: false, discussionSec: 180, voteSec: 60 },
    flags: ['revealRole', 'ghostsSeeRoles', 'suspicion', 'jester'],
    numbers: [
      ['discussionSec', 30, 600, 30],
      ['voteSec', 20, 180, 10],
    ],
  },
  spy: {
    defaults: { spyKnowsCategory: true, lastGuess: true, rounds: 3, clueSec: 180, voteSec: 60 },
    flags: ['spyKnowsCategory', 'lastGuess'],
    numbers: [
      ['rounds', 1, 5, 1],
      ['clueSec', 30, 600, 30],
      ['voteSec', 20, 180, 10],
    ],
  },
  impostor: {
    defaults: { rounds: 3, clueSec: 180, voteSec: 60 },
    flags: [],
    numbers: [
      ['rounds', 1, 5, 1],
      ['clueSec', 30, 600, 30],
      ['voteSec', 20, 180, 10],
    ],
  },
  wrote: {
    defaults: { rounds: 5, writeSec: 60, guessSec: 60 },
    flags: [],
    numbers: [
      ['rounds', 3, 10, 1],
      ['writeSec', 20, 180, 10],
      ['guessSec', 20, 180, 10],
    ],
  },
  same: {
    defaults: { rounds: 8, writeSec: 30 },
    flags: [],
    numbers: [
      ['rounds', 3, 15, 1],
      ['writeSec', 15, 120, 5],
    ],
  },
  likely: {
    defaults: { openVotes: false, rounds: 10, voteSec: 30 },
    flags: ['openVotes'],
    numbers: [
      ['rounds', 3, 20, 1],
      ['voteSec', 10, 120, 5],
    ],
  },
};

export type AllOptions = Record<string, GameOptions>;

export function defaultOptions(): AllOptions {
  const all: AllOptions = {};
  for (const [id, spec] of Object.entries(OPTION_SPECS)) all[id] = { ...spec.defaults };
  return all;
}

const BOX_URL = 'http://192.168.4.1';

// The admin's game pick outlives the tab switch (the tab unmounts StartGame).
let lastGameId = '';

function OptionsForm({ spec, opts, onChange }: { spec: OptionSpec; opts: GameOptions; onChange: (o: GameOptions) => void }) {
  return (
    <div class="stack">
      {spec.flags.map((k) => (
        <label class="switch" key={k}>
          <span>{tOr(`opt_${k}`, k)}</span>
          <input type="checkbox" checked={!!opts[k]} onChange={(e) => onChange({ ...opts, [k]: e.currentTarget.checked })} />
        </label>
      ))}
      {spec.numbers.map(([k, min, max, step]) => {
        const n = Number(opts[k]);
        const text = k.endsWith('Sec') ? clock(n) : String(n);
        return (
          <label class="slider" key={k}>
            <span>{tOr(`opt_${k}`, k)}</span>
            <output>{text}</output>
            <input
              type="range"
              min={min}
              max={max}
              step={step}
              value={n}
              aria-valuetext={text}
              onInput={(e) => onChange({ ...opts, [k]: Number(e.currentTarget.value) })}
            />
          </label>
        );
      })}
    </div>
  );
}

function StartGame({ opts, setOpts }: { opts: AllOptions; setOpts: (o: AllOptions) => void }) {
  const { view, send } = useApp();
  const games = view.games ?? [];
  const [gameId, setGameIdState] = useState(lastGameId || (games[0]?.id ?? ''));
  const setGameId = (id: string) => {
    lastGameId = id;
    setGameIdState(id);
  };
  const game: GameInfo | undefined = games.find((g) => g.id === gameId) ?? games[0];
  if (!game) return null;
  const ready = view.players.filter((p) => p.ready).length;
  const fitsGame = (g: GameInfo) => ready >= g.min && ready <= g.max;
  const fits = fitsGame(game);
  const spec = OPTION_SPECS[game.id];
  const options = opts[game.id] ?? spec?.defaults ?? {};
  return (
    <section class="card stack">
      <h2>{t('game')}</h2>
      <div class="games" role="group" aria-label={t('game')}>
        {games.map((g) => (
          <button key={g.id} class={fitsGame(g) ? 'game' : 'game unfit'} aria-pressed={g.id === game.id} onClick={() => setGameId(g.id)}>
            <span class="game-icon" aria-hidden="true">
              {GAME_ICONS[g.id] ?? '🎲'}
            </span>
            <span class="game-name">{tOr(`game_${g.id}`, g.id)}</span>
            <span class="game-size">{t('playerRange', { min: g.min, max: g.max })}</span>
          </button>
        ))}
      </div>
      {spec && (
        <details>
          <summary>{t('options')}</summary>
          <OptionsForm spec={spec} opts={options} onChange={(o) => setOpts({ ...opts, [game.id]: o })} />
        </details>
      )}
      <button class="primary" disabled={!fits} onClick={() => send({ t: 'start', game: game.id, options })}>
        {t('start', { n: ready })}
      </button>
      {!fits && <p class="muted small center">{t('needPlayers', { min: game.min, max: game.max })}</p>}
    </section>
  );
}

function RunningGame() {
  const { view, send } = useApp();
  const g = view.game ?? view.board;
  if (!g) return null;
  const ended = g.phase === 'end';
  return (
    <section class="card stack">
      <h2>
        {tOr(`game_${g.id}`, g.id)} · <PhaseTitle phase={g.phase} round={g.round} />
      </h2>
      {!ended && (
        // The box refuses skip at night and during the spy's guess (docs/protocol.md).
        <button
          class="secondary"
          disabled={g.phase === 'night' || (g.id === 'spy' && g.phase === 'guess')}
          onClick={() => send({ t: 'skip' })}
        >
          {g.phase === 'discussion' ? t('endDiscussion') : g.phase === 'clues' ? t('toVote') : t('skip')}
        </button>
      )}
      <button
        class={ended ? 'primary' : 'danger'}
        onClick={() => (ended || confirm(t('confirmEnd'))) && send({ t: 'end' })}
      >
        {ended ? t('backToLobby') : t('endGame')}
      </button>
    </section>
  );
}

function WifiSettings() {
  const { send } = useApp();
  const [pass, setPass] = useState('');
  const valid = /^[\x20-\x7e]{8,63}$/.test(pass);
  return (
    <section class="card stack">
      <h2>{t('wifiPass')}</h2>
      <form
        class="row"
        onSubmit={(e) => {
          e.preventDefault();
          if (!valid) return;
          send({ t: 'settings', wifiPass: pass });
          setPass('');
        }}
      >
        <input class="grow" value={pass} maxLength={63} autoComplete="off" autoCapitalize="off" onInput={(e) => setPass(e.currentTarget.value)} />
        <button class="secondary" type="submit" disabled={!valid}>
          {t('save')}
        </button>
      </form>
      <p class="muted small">{t('wifiHint')}</p>
      <button class="danger" onClick={() => confirm(t('confirmRestart')) && send({ t: 'restart' })}>
        {t('restart')}
      </button>
    </section>
  );
}

export function AdminTab({ opts, setOpts }: { opts: AllOptions; setOpts: (o: AllOptions) => void }) {
  const { view, send } = useApp();
  const box = view.box;
  return (
    <>
      {view.game ? <RunningGame /> : <StartGame opts={opts} setOpts={setOpts} />}

      <section class="card">
        <h2>{t('players', { n: view.players.length })}</h2>
        <ul class="players">
          {view.players.map((p) => (
            <PlayerRow key={p.pid} p={p}>
              {p.pid !== view.me && (
                <span class="row-actions">
                  <button
                    class="icon secondary"
                    aria-label={t('makeAdmin')}
                    title={t('makeAdmin')}
                    onClick={() => confirm(t('confirmTransfer', { name: nameOf(view, p.pid) })) && send({ t: 'transfer', pid: p.pid })}
                  >
                    👑
                  </button>
                  {!view.game && (
                    <button
                      class="icon danger"
                      aria-label={t('kick')}
                      title={t('kick')}
                      onClick={() => confirm(t('confirmKick', { name: nameOf(view, p.pid) })) && send({ t: 'kick', pid: p.pid })}
                    >
                      ✕
                    </button>
                  )}
                </span>
              )}
            </PlayerRow>
          ))}
        </ul>
      </section>

      {box && (
        <section class="card">
          <h2>{t('joinBox')}</h2>
          <div class="qrs">
            <Qr text={wifiQrText(box.ssid, box.wifiPass)} label={`${t('qrWifi')}: ${box.ssid}`} />
            <Qr text={BOX_URL} label={`${t('qrUrl')}: 192.168.4.1`} />
          </div>
          <p class="muted small center">
            {box.ssid} · {box.wifiPass}
          </p>
        </section>
      )}

      {box && <WifiSettings />}

      <a class="link center" href="#diag">
        {t('diagnostics')}
      </a>
    </>
  );
}
