// Public table view (`board`) plus the result pieces the seated screens share.

import { canSpeak } from './device';
import { impostorWord, likelyPrompt, spyWord, t, tOr } from './i18n';
import { LikelyBody, revealLine, winnersLine } from './likely';
import { questionText, sameRevealLine, TextGameBody } from './text';
import type { BoardView, Clues, Dawn, Seat, Secret, SpyGuess, Tally, View } from './types';
import { nameOf, PhaseHeader, Progress, roleName, useApp, Who, WinnerBanner } from './ui';

export { PhaseHeader };

/** Games scored in points, with no roles or seats to list. */
const SCORE_GAMES = ['likely', 'wrote', 'same'];

export function DawnSummary({ dawn }: { dawn?: Dawn }) {
  const { view } = useApp();
  if (!dawn) return null;
  const sus = dawn.suspicion ?? [];
  const max = Math.max(1, ...sus.map((s) => s.n));
  return (
    <>
      <p class="headline">{dawn.died >= 0 ? t('died', { name: nameOf(view, dawn.died) }) : t('nobodyDied')}</p>
      {sus.length > 0 && (
        <section class="card">
          <h2>{t('suspicion')}</h2>
          <ul class="bars">
            {[...sus]
              .sort((a, b) => b.n - a.n)
              .map((s) => (
                <li key={s.pid}>
                  <Who pid={s.pid} small />
                  <span class="bar" style={{ width: `${(s.n / max) * 100}%` }} />
                  <span class="num">{s.n}</span>
                </li>
              ))}
          </ul>
        </section>
      )}
    </>
  );
}

/** The verdict in words: who is out and what they were, per game. */
function verdictLines(tally: Tally, game: string | undefined, view: View): string[] {
  if (tally.runoff) return [t('runoff')];
  if (game === 'spy' || game === 'impostor') {
    const out = tally.out ?? -1;
    if (out < 0) return [t('nobodyOut')];
    const name = nameOf(view, out);
    const caught = tally.role === 'spy' || tally.role === 'impostor';
    const line = game === 'spy' ? (caught ? 'wasSpy' : 'notSpy') : caught ? 'wasImpostor' : 'notImpostor';
    return [t('votedOut', { name }), t(line, { name })];
  }
  const lynched = tally.lynched ?? -1;
  if (lynched < 0) return [t('nobodyLynched')];
  const name = nameOf(view, lynched);
  return tally.role ? [t('lynched', { name }), t('wasRole', { name, role: roleName(tally.role) })] : [t('lynched', { name })];
}

export function TallyView({ tally, game }: { tally?: Tally; game?: string }) {
  const { view } = useApp();
  if (!tally) return null;
  const votes = tally.votes ?? [];
  return (
    <>
      {verdictLines(tally, game, view).map((line, i) => (
        <p key={i} class={i ? 'headline small' : 'headline'}>
          {line}
        </p>
      ))}
      <section class="card">
        <h2>{t('votes')}</h2>
        {votes.length ? (
          <ul class="votes">
            {votes.map((v) => (
              <li key={v.voter}>
                <Who pid={v.voter} small />
                <span class="arrow">→</span>
                {v.target >= 0 ? <Who pid={v.target} small /> : <span class="muted">{t('nobody')}</span>}
              </li>
            ))}
          </ul>
        ) : (
          <p class="muted">{t('noVotes')}</p>
        )}
      </section>
    </>
  );
}

/** Who's the Spy: who gives a clue when, starting with `clues.first`. */
export function ClueOrder({ clues }: { clues?: Clues }) {
  if (!clues?.order?.length) return null;
  return (
    <section class="card stack">
      <h2>{t('clueOrder')}</h2>
      <ol class="seats">
        {clues.order.map((pid, i) => (
          <li key={pid}>
            <span class="num">{i + 1}</span>
            <Who pid={pid} small />
          </li>
        ))}
      </ol>
      <p class="muted small">{t('clueHint')}</p>
    </section>
  );
}

/** Who's the Spy: the caught spy is choosing; everyone else waits. */
export function GuessWait({ guess }: { guess?: SpyGuess }) {
  const { view } = useApp();
  if (!guess) return null;
  return <p class="headline">{t('guessWait', { name: nameOf(view, guess.spy) })}</p>;
}

/** Who's the Spy, at the end: the spy's guess (if any) and the secret word. */
export function SpyReveal({ secret, guess }: { secret?: Secret; guess?: SpyGuess }) {
  if (secret?.pair !== undefined && secret.side !== undefined) {
    // Impostor Word: both words of the pair.
    return (
      <>
        <p class="headline small">{t('civiliansWord', { word: impostorWord(secret.pair, secret.side) })}</p>
        <p class="headline small">{t('impostorsWord', { word: impostorWord(secret.pair, 1 - secret.side) })}</p>
      </>
    );
  }
  if (secret?.category === undefined || secret.word === undefined) return null;
  const word = spyWord(secret.category, secret.word);
  const right = guess?.pick === secret.word;
  return (
    <>
      {guess && (
        <p class="headline small">
          {guess.pick < 0
            ? t('guessNone')
            : right
              ? t('guessRight', { word })
              : t('guessWrong', { guess: spyWord(secret.category, guess.pick) })}
        </p>
      )}
      {!right && <p class="headline small">{t('theWordWas', { word })}</p>}
    </>
  );
}

export function Winner({ winner }: { winner?: string }) {
  if (!winner) return null;
  return <WinnerBanner tone={winner} text={tOr(`win_${winner}`, winner)} />;
}

/**
 * Everyone in the game, dead ones struck through, with the roles this phone
 * may know. `hideLiving` keeps living players' roles (mine, fellow vampires)
 * off a living player's list, where anyone glancing at the phone would see them.
 */
export function SeatList({ seats, hideLiving, game }: { seats?: Seat[]; hideLiving?: boolean; game?: string }) {
  const { view } = useApp();
  if (!seats?.length) return null;
  return (
    <ul class="seats">
      {seats.map((s) => {
        const p = view.players.find((x) => x.pid === s.pid);
        return (
          <li key={s.pid} class={s.alive === false ? 'dead' : undefined}>
            <Who pid={s.pid} small />
            {p && !p.online && <span class="dot" title={t('offline')} />}
            {s.role && !(hideLiving && s.alive) && <span class={`role-tag ${s.role}`}>{roleName(s.role)}</span>}
            {s.alive === false && <span class="muted small">{t(game === 'spy' || game === 'impostor' ? 'outTag' : 'dead')}</span>}
          </li>
        );
      })}
    </ul>
  );
}

export function Board({ board }: { board: BoardView }) {
  const scoreGame = SCORE_GAMES.includes(board.id);
  const { narrate, setNarrate } = useApp();
  const acted = board.acted ?? 0;
  const actors = board.actors ?? 0;
  return (
    <div class="stack">
      <PhaseHeader g={board.id === 'wrote' && board.phase === 'guess' ? { ...board, phase: 'guess_wrote' } : board} />
      {canSpeak() && (
        <label class="card switch">
          <span>{t('narration')}</span>
          <input type="checkbox" checked={narrate} onChange={(e) => setNarrate(e.currentTarget.checked)} />
        </label>
      )}
      {(board.phase === 'role' || board.phase === 'night') && actors > 0 && (
        <Progress n={acted} total={actors} text={t(board.phase === 'role' ? 'ackCount' : 'chose', { n: acted, total: actors })} />
      )}
      {board.phase === 'vote' && board.vote && (
        <>
          {board.vote.round > 1 && <p class="headline small">{t('runoffTitle')}</p>}
          <Progress
            n={board.vote.cast}
            total={board.vote.voters}
            text={t('votesCast', { n: board.vote.cast, total: board.vote.voters })}
          />
        </>
      )}
      {(board.phase === 'dawn' || board.phase === 'discussion') && <DawnSummary dawn={board.dawn} />}
      {board.id === 'likely' && <LikelyBody g={{ ...board, seated: false }} />}
      {scoreGame && board.id !== 'likely' && <TextGameBody g={{ ...board, seated: false }} />}
      {board.phase === 'clues' && <ClueOrder clues={board.clues} />}
      {board.phase === 'verdict' && <TallyView tally={board.tally} game={board.id} />}
      {board.phase === 'guess' && !scoreGame && <GuessWait guess={board.guess} />}
      {board.phase === 'end' && !scoreGame && (
        <>
          <Winner winner={board.winner} />
          <SpyReveal secret={board.secret} guess={board.guess} />
        </>
      )}
      {!scoreGame && (
        <section class="card">
          <SeatList seats={board.players} game={board.id} />
        </section>
      )}
    </div>
  );
}

/** What the narrator says when the board enters a new phase; null = stay quiet. */
export function narration(board: BoardView, view: View): string | null {
  switch (board.phase) {
    case 'role':
      return t('say_role');
    case 'night':
      return t('say_night', { n: board.round ?? 1 });
    case 'dawn':
      return board.dawn ? (board.dawn.died >= 0 ? t('died', { name: nameOf(view, board.dawn.died) }) : t('nobodyDied')) : null;
    case 'discussion':
      return t('say_discussion');
    case 'clues':
      return board.clues
        ? t('say_clues', { n: board.round ?? 1, name: nameOf(view, board.clues.first) })
        : null;
    case 'vote':
      return t(board.id === 'spy' ? 'say_spyVote' : board.id === 'impostor' ? 'say_impostorVote' : 'say_vote');
    case 'verdict':
      return board.tally ? verdictLines(board.tally, board.id, view).join(' ') : null;
    case 'guess':
      return t(board.id === 'wrote' ? 'say_guessWho' : 'say_guess');
    case 'write':
      return t('say_write', { n: board.round ?? 1, question: questionText({ ...board, seated: false }) });
    case 'ask':
      return board.prompt !== undefined ? t('say_ask', { n: board.round ?? 1, prompt: likelyPrompt(board.prompt) }) : null;
    case 'reveal':
      if (board.id === 'same') return sameRevealLine({ ...board, seated: false });
      return board.reveal ? revealLine(board.reveal, view) : null;
    case 'end': {
      if (SCORE_GAMES.includes(board.id)) return winnersLine(board.winners, view);
      const win = board.winner ? tOr(`win_${board.winner}`, '') : '';
      const secret = board.secret;
      const word =
        secret?.pair !== undefined && secret.side !== undefined
          ? t('civiliansWord', { word: impostorWord(secret.pair, secret.side) })
          : secret?.category !== undefined && secret.word !== undefined
            ? t('theWordWas', { word: spyWord(secret.category, secret.word) })
            : '';
      return [win, word].filter(Boolean).join(' ') || null;
    }
    default:
      return null;
  }
}
