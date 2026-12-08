// Who's the Spy and Impostor Word, seated player screens. The spy's card has
// the same layout as everyone else's (role, a word line, a description), so a
// glance at a phone gives nothing away; the word itself stays behind a hold.
// In Impostor Word nobody knows their role, so the card shows only a word.

import type { ComponentChildren } from 'preact';
import { ClueOrder, GuessWait, PhaseHeader, SeatList, SpyReveal, TallyView, Winner } from './board';
import { impostorWord, spyCategory, spyWord, t, tOr } from './i18n';
import type { GameView, SpyGuess } from './types';
import { Countdown, Hold, roleName, useApp } from './ui';
import { TargetGrid } from './vampires';

function SecretFace({ g }: { g: GameView }) {
  if (g.id === 'impostor') {
    const secret = g.secret ?? {};
    return (
      <div class={`role-face ${g.role ?? ''}`}>
        {g.role && <strong class="role-name">{roleName(g.role)}</strong>}
        {secret.pair !== undefined && secret.side !== undefined && (
          <p class="secret-word">
            {t('yourWord')}: <strong>{impostorWord(secret.pair, secret.side)}</strong>
          </p>
        )}
        <p class="muted small">{t('roleDesc_impostorGame')}</p>
      </div>
    );
  }
  const role = g.role ?? '';
  const secret = g.secret ?? {};
  const category = secret.category;
  return (
    <div class={`role-face ${role}`}>
      <strong class="role-name">{roleName(role)}</strong>
      {category !== undefined && (
        <p>
          {t('category')}: <strong>{spyCategory(category)}</strong>
        </p>
      )}
      {secret.word !== undefined && category !== undefined ? (
        <p class="secret-word">
          {t('secretWord')}: <strong>{spyWord(category, secret.word)}</strong>
        </p>
      ) : (
        role === 'spy' && category === undefined && <p>{t('noHint')}</p>
      )}
      <p class="muted small">{tOr(`roleDesc_${role}`, '')}</p>
    </div>
  );
}

function RolePhase({ g }: { g: GameView }) {
  const { send } = useApp();
  return (
    <>
      <Hold class="role-card" label={t(g.id === 'impostor' ? 'holdWord' : 'holdToSee')}>
        <SecretFace g={g} />
      </Hold>
      <button class="primary" disabled={!!g.acked} onClick={() => send({ t: 'ack', phaseId: g.phaseId })}>
        {g.acked ? '✓ ' : ''}
        {t('gotIt')}
      </button>
      <p class="muted center">{t('ackCount', { n: g.ackCount ?? 0, total: g.ackTotal ?? 0 })}</p>
    </>
  );
}

function Clues({ g }: { g: GameView }) {
  const { view, send } = useApp();
  return (
    <>
      <div class="center">
        <Countdown big />
      </div>
      <ClueOrder clues={g.clues} />
      {view.isAdmin && (
        <button class="primary" onClick={() => send({ t: 'skip' })}>
          {t('toVote')}
        </button>
      )}
    </>
  );
}

function Vote({ g }: { g: GameView }) {
  const { send } = useApp();
  const vote = g.vote;
  if (!vote) return null;
  return (
    <section class="card stack">
      <h2>{vote.round > 1 ? t('runoffTitle') : t(g.id === 'impostor' ? 'impostorVoteTitle' : 'spyVoteTitle')}</h2>
      {g.alive !== false ? (
        <>
          <TargetGrid
            targets={vote.candidates ?? []}
            picked={vote.mine ?? -2}
            nobody
            onPick={(pid) => send({ t: 'vote', phaseId: g.phaseId, target: pid })}
          />
          <p class="muted small">{t('voteHint')}</p>
        </>
      ) : (
        <p class="muted">{t('outNoVote')}</p>
      )}
      <p class="center">{t('votesCast', { n: vote.cast, total: vote.voters })}</p>
    </section>
  );
}

function Guess({ g, guess }: { g: GameView; guess?: SpyGuess }) {
  const { view, send } = useApp();
  if (!guess) return null;
  if (guess.spy !== view.me) return <GuessWait guess={guess} />;
  return (
    <section class="card stack">
      <h2>{t('guessTitle')}</h2>
      <p class="muted">
        {t('category')}: {spyCategory(guess.category)}
      </p>
      <div class="tiles">
        {guess.choices.map((w) => (
          <button
            key={w}
            class="tile word"
            aria-pressed={w === guess.pick}
            onClick={() => send({ t: 'act', phaseId: g.phaseId, target: w })}
          >
            <span class="tile-name">{spyWord(guess.category, w)}</span>
          </button>
        ))}
      </div>
    </section>
  );
}

function End({ g }: { g: GameView }) {
  const { view, send } = useApp();
  return (
    <>
      <Winner winner={g.winner} />
      <SpyReveal secret={g.secret} guess={g.guess} />
      {view.isAdmin ? (
        <button class="primary" onClick={() => send({ t: 'end' })}>
          {t('backToLobby')}
        </button>
      ) : (
        <p class="muted center">{t('waitLobby')}</p>
      )}
    </>
  );
}

export function SpyScreen({ g }: { g: GameView }) {
  const { view } = useApp();
  let body: ComponentChildren = null;
  switch (g.phase) {
    case 'role':
      body = <RolePhase g={g} />;
      break;
    case 'clues':
      body = <Clues g={g} />;
      break;
    case 'vote':
      body = <Vote g={g} />;
      break;
    case 'verdict':
      body = <TallyView tally={g.tally} game={g.id} />;
      break;
    case 'guess':
      body = <Guess g={g} guess={g.guess} />;
      break;
    case 'end':
      body = <End g={g} />;
      break;
  }
  return (
    <div class="stack">
      <section class="card">
        <PhaseHeader g={g} />
      </section>
      {g.alive === false && g.phase !== 'end' && g.guess?.spy !== view.me && <p class="notice">{t('outPlayer')}</p>}
      {body}
      {(g.role || g.secret) && g.phase !== 'role' && g.phase !== 'end' && (
        <Hold class="role-mini" label={t('holdWord')}>
          <SecretFace g={g} />
        </Hold>
      )}
      {g.phase !== 'role' && (
        <section class="card">
          <SeatList seats={g.players} hideLiving={g.alive !== false && g.phase !== 'end'} game={g.id} />
        </section>
      )}
    </div>
  );
}
