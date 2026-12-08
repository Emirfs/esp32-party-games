// The typed-answer games, Who Wrote It ("wrote") and Same Mind ("same"):
// seated screens and the public table share these pieces. While writing, a
// phone only ever holds its own answer; the box cleans every text it accepts.

import { samePrompt, t, wrotePrompt } from './i18n';
import type { GameView, Seat, View } from './types';
import { Avatar, Countdown, nameOf, PhaseHeader, TextAnswer, useApp, Who } from './ui';

const ANSWER_CHARS: Record<string, number> = { wrote: 40, same: 24 };
const QUESTION_CHARS = 80;

function names(view: View, pids: number[]): string {
  return pids.map((p) => nameOf(view, p)).join(', ');
}

/** The round's question: the admin's own, or a built-in one. */
export function questionText(g: GameView): string {
  if (g.question) return g.question;
  if (g.prompt === undefined) return '';
  return g.id === 'same' ? samePrompt(g.prompt) : wrotePrompt(g.prompt);
}

/** Admin only, while writing: replace the question with their own. */
function OwnQuestion({ g }: { g: GameView }) {
  const { view, send } = useApp();
  if (!view.isAdmin || g.phase !== 'write') return null;
  return (
    <details class="card">
      <summary>{t('ownQuestion')}</summary>
      <div class="stack">
        <TextAnswer
          maxLength={QUESTION_CHARS}
          placeholder={t('ownQuestion')}
          button={t('ask')}
          onSend={(text) => send({ t: 'question', phaseId: g.phaseId, text })}
        />
        <p class="muted small">{t('ownQuestionHint')}</p>
      </div>
    </details>
  );
}

function Scoreboard({ g }: { g: GameView }) {
  const seats: Seat[] = g.players ?? [];
  if (!seats.length) return null;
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

function Writing({ g }: { g: GameView }) {
  const { send } = useApp();
  const mine = typeof g.mine === 'string' ? g.mine : '';
  return (
    <>
      <div class="center">
        <Countdown big />
      </div>
      {g.seated && (
        <section class="card stack">
          <TextAnswer
            saved={mine}
            maxLength={ANSWER_CHARS[g.id] ?? 40}
            placeholder={t('yourAnswer')}
            button={t('send')}
            onSend={(text) => send({ t: 'answer', phaseId: g.phaseId, text })}
          />
          <p class="muted small">{mine ? t('answerSaved') : t(g.id === 'same' ? 'sameHint' : 'wroteHint')}</p>
        </section>
      )}
      {g.progress && <p class="center">{t('answersIn', { n: g.progress.done, total: g.progress.total })}</p>}
    </>
  );
}

/** Who Wrote It, guessing: every answer but mine gets a row of player chips. */
function Guessing({ g }: { g: GameView }) {
  const { view, send } = useApp();
  const others = (g.players ?? []).map((s) => s.pid).filter((p) => p !== view.me);
  return (
    <>
      <div class="center">
        <Countdown big />
      </div>
      {(g.answers ?? []).map((a) => (
        <section class="card stack" key={a.k}>
          <p class="headline small">“{a.text}”</p>
          {a.mine ? (
            <p class="muted center">({t('yours')})</p>
          ) : g.seated ? (
            <div class="chips" role="group" aria-label={t('whoWroteThis')}>
              {others.map((pid) => (
                <button
                  key={pid}
                  class="chip"
                  aria-pressed={a.guess === pid}
                  onClick={() => send({ t: 'act', phaseId: g.phaseId, answer: a.k, target: pid })}
                >
                  <Avatar pid={pid} small />
                  <span>{nameOf(view, pid)}</span>
                </button>
              ))}
            </div>
          ) : null}
        </section>
      ))}
      {g.progress && <p class="center">{t('guessesIn', { n: g.progress.done, total: g.progress.total })}</p>}
    </>
  );
}

function WroteReveal({ g }: { g: GameView }) {
  const { view } = useApp();
  return (
    <>
      {g.seated && g.correctMe !== undefined && <p class="headline small">{t('correctMe', { n: g.correctMe })}</p>}
      {(g.answers ?? []).map((a) => (
        <section class="card stack" key={a.k}>
          <p class="headline small">“{a.text}”</p>
          {a.author !== undefined && (
            <p class="center">
              <Who pid={a.author} small />
            </p>
          )}
          <p class="muted small center">
            {a.right?.length ? t('rightGuessers', { names: names(view, a.right) }) : t('nobodyGuessed')}
          </p>
        </section>
      ))}
    </>
  );
}

function SameReveal({ g }: { g: GameView }) {
  return (
    <>
      {(g.groups ?? []).length === 0 && <p class="headline small">{t('noVotes')}</p>}
      {(g.groups ?? []).map((grp, i) => (
        <section class={grp.scored ? 'card stack scored' : 'card stack'} key={i}>
          <p class="headline small">{grp.answer}</p>
          <div class="chips">
            {grp.players.map((p) => (
              <Who pid={p} small key={p} />
            ))}
          </div>
          {grp.scored && <p class="muted small center">{t('sameScored')}</p>}
        </section>
      ))}
    </>
  );
}

/** Spoken summary of a Same Mind reveal. */
export function sameRevealLine(g: GameView): string {
  const top = (g.groups ?? []).find((x) => x.scored);
  return top ? t('say_sameTop', { answer: top.answer }) : t('say_noMatch');
}

/** Body of a typed-answer game for a seated phone or the public table (seated: false). */
export function TextGameBody({ g }: { g: GameView }) {
  const { view } = useApp();
  const winners = g.winners ?? [];
  return (
    <>
      {g.phase !== 'end' && <p class="headline prompt">{questionText(g)}</p>}
      {g.phase === 'write' && <Writing g={g} />}
      {g.phase === 'guess' && <Guessing g={g} />}
      {g.phase === 'reveal' && (g.id === 'same' ? <SameReveal g={g} /> : <WroteReveal g={g} />)}
      {g.phase === 'end' && (
        <p class="headline winner">
          {winners.length
            ? t(winners.length > 1 ? 'winnersAre' : 'winnerIs', { names: names(view, winners) })
            : t('noWinner')}
        </p>
      )}
      <OwnQuestion g={g} />
      <Scoreboard g={g} />
    </>
  );
}

export function TextGameScreen({ g }: { g: GameView }) {
  const { view, send } = useApp();
  return (
    <div class="stack">
      <section class="card">
        <PhaseHeader g={g.phase === 'guess' ? { ...g, phase: 'guess_wrote' } : g} />
      </section>
      <TextGameBody g={g} />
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
