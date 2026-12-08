// Who's Most Likely: the seated screens and the public table share these
// pieces, since nothing in this game is secret except each phone's own vote
// (and, with anonymous votes, each player's score until the end).

import { likelyPrompt, t } from './i18n';
import type { GameView, LikelyReveal, Seat, TableView, View } from './types';
import { Countdown, nameOf, PhaseHeader, useApp, Who } from './ui';
import { TargetGrid } from './vampires';

function names(view: View, pids: number[]): string {
  return pids.map((p) => nameOf(view, p)).join(', ');
}

/** Spoken and shown summary of a reveal. */
export function revealLine(reveal: LikelyReveal, view: View): string {
  return reveal.top.length ? t('mostVotes', { names: names(view, reveal.top) }) : t('noVotes');
}

export function winnersLine(winners: number[] | undefined, view: View): string {
  if (!winners?.length) return t('noWinner');
  return t(winners.length > 1 ? 'winnersAre' : 'winnerIs', { names: names(view, winners) });
}

function Prompt({ g }: { g: TableView }) {
  if (g.prompt === undefined) return null;
  return <p class="headline prompt">{likelyPrompt(g.prompt)}</p>;
}

function Counts({ reveal }: { reveal: LikelyReveal }) {
  const counts = [...(reveal.counts ?? [])].sort((a, b) => b.n - a.n);
  const max = Math.max(1, ...counts.map((c) => c.n));
  return (
    <ul class="bars">
      {counts.map((c) => (
        <li key={c.pid}>
          <Who pid={c.pid} small />
          <span class="bar" style={{ width: `${(c.n / max) * 100}%` }} />
          <span class="num">{c.n}</span>
        </li>
      ))}
    </ul>
  );
}

function RevealView({ g }: { g: GameView }) {
  const { view } = useApp();
  const reveal = g.reveal;
  if (!reveal) return null;
  return (
    <>
      <p class="headline small">{revealLine(reveal, view)}</p>
      {reveal.counts?.length > 0 && (
        <section class="card">
          <Counts reveal={reveal} />
        </section>
      )}
      {g.seated && g.scoredMe !== undefined && <p class="center">{t(g.scoredMe ? 'youScored' : 'youMissed')}</p>}
      {reveal.votes && reveal.votes.length > 0 && (
        <section class="card">
          <h2>{t('votes')}</h2>
          <ul class="votes">
            {reveal.votes.map((v) => (
              <li key={v.voter}>
                <Who pid={v.voter} small />
                <span class="arrow">→</span>
                <Who pid={v.target} small />
              </li>
            ))}
          </ul>
        </section>
      )}
      {reveal.scored && reveal.scored.length > 0 && (
        <p class="muted center">
          {t('scored')}: {names(view, reveal.scored)}
        </p>
      )}
    </>
  );
}

/** Scores this phone may see, highest first; with anonymous votes only mine until the end. */
function Scores({ g }: { g: GameView }) {
  const { view } = useApp();
  const seats: Seat[] = (g.players ?? []).filter((s) => s.score !== undefined);
  if (!seats.length) return null;
  const everyone = seats.length === (g.players ?? []).length;
  if (!everyone) {
    const mine = seats.find((s) => s.pid === view.me);
    return (
      <section class="card">
        <p>{t('yourScore', { n: mine?.score ?? 0 })}</p>
        <p class="muted small">{t('scoresAtEnd')}</p>
      </section>
    );
  }
  return (
    <section class="card">
      <h2>{t('scores')}</h2>
      <ul class="seats">
        {[...seats]
          .sort((a, b) => (b.score ?? 0) - (a.score ?? 0))
          .map((s) => (
            <li key={s.pid}>
              <Who pid={s.pid} small />
              <span class="num">{t('points', { n: s.score ?? 0 })}</span>
            </li>
          ))}
      </ul>
    </section>
  );
}

/** Body of a Who's Most Likely game for a seated phone (`seated`) or the public table. */
export function LikelyBody({ g }: { g: GameView }) {
  const { view, send } = useApp();
  const ask = g.phase === 'ask';
  const vote = g.vote;
  return (
    <>
      {g.phase !== 'end' && <Prompt g={g} />}
      {ask && (
        <>
          <div class="center">
            <Countdown big />
          </div>
          {g.seated && (
            <section class="card stack">
              <TargetGrid
                targets={(g.players ?? []).map((s) => s.pid)}
                picked={vote?.mine ?? -1}
                onPick={(pid) => send({ t: 'vote', phaseId: g.phaseId, target: pid })}
              />
              <p class="muted small">{t(g.openVotes ? 'likelyHintOpen' : 'likelyHint')}</p>
            </section>
          )}
          {vote && <p class="center">{t('votesCast', { n: vote.cast, total: vote.voters })}</p>}
        </>
      )}
      {g.phase === 'reveal' && <RevealView g={g} />}
      {g.phase === 'end' && <p class="headline winner">{winnersLine(g.winners, view)}</p>}
      <Scores g={g} />
    </>
  );
}

export function LikelyScreen({ g }: { g: GameView }) {
  const { view, send } = useApp();
  return (
    <div class="stack">
      <section class="card">
        <PhaseHeader g={g} />
      </section>
      <LikelyBody g={g} />
      {g.phase === 'end' &&
        (view.isAdmin ? (
          <button class="primary" onClick={() => send({ t: 'end' })}>
            {t('backToLobby')}
          </button>
        ) : (
          <p class="muted center">{t('waitLobby')}</p>
        ))}
    </div>
  );
}
