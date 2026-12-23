// Shared context and small building blocks used by every screen.

import type { ComponentChildren } from 'preact';
import { createContext } from 'preact';
import { useContext, useEffect, useState } from 'preact/hooks';
import { t, tOr } from './i18n';
import type { Player, Seat, View } from './types';

export type Send = (msg: { t: string } & Record<string, unknown>) => void;

export interface AppCtx {
  view: View;
  /** performance.now() when view.endsIn runs out; null = no timer. */
  deadline: number | null;
  send: Send;
  narrate: boolean;
  setNarrate(on: boolean): void;
}

export const Ctx = createContext<AppCtx>(null as unknown as AppCtx);

export function useApp(): AppCtx {
  return useContext(Ctx);
}

/** Profile colours, indexed by `color` 0–11. */
export const COLORS = [
  '#f87171', '#fb923c', '#facc15', '#a3e635', '#4ade80', '#2dd4bf',
  '#38bdf8', '#818cf8', '#a78bfa', '#e879f9', '#f472b6', '#d6d3d1',
];

/** Pictures are emoji, like the avatars: nothing to load, and every phone has them. */
export const GAME_ICONS: Record<string, string> = {
  vampires: '🧛',
  spy: '🕵️',
  likely: '🎯',
  impostor: '🎭',
  wrote: '✍️',
  same: '🧠',
};

const PHASE_ICONS: Record<string, string> = {
  role: '🃏',
  night: '🌙',
  dawn: '🌅',
  discussion: '💬',
  clues: '💬',
  vote: '🗳️',
  verdict: '⚖️',
  guess: '🔍',
  guess_wrote: '🔍',
  write: '✏️',
  ask: '❓',
  reveal: '📊',
  end: '🏁',
};

export function colorOf(i: number | undefined): string {
  return COLORS[i ?? -1] ?? COLORS[11];
}

export function findPlayer(view: View, pid: number): Player | undefined {
  return view.players.find((p) => p.pid === pid);
}

export function nameOf(view: View, pid: number): string {
  return findPlayer(view, pid)?.name ?? t('player', { n: pid + 1 });
}

export function roleName(role: string): string {
  return tOr(`role_${role}`, role);
}

export function Avatar({ pid, small }: { pid: number; small?: boolean }) {
  const p = findPlayer(useApp().view, pid);
  return (
    <span class={small ? 'avatar small' : 'avatar'} style={{ background: colorOf(p?.color) }} aria-hidden="true">
      {p?.avatar ?? '?'}
    </span>
  );
}

/** Avatar plus name, with "(you)" for my own pid. */
export function Who({ pid, small }: { pid: number; small?: boolean }) {
  const { view } = useApp();
  return (
    <span class="who">
      <Avatar pid={pid} small={small} />
      <span class="who-name">
        {nameOf(view, pid)}
        {pid === view.me && <span class="muted"> ({t('you')})</span>}
      </span>
    </span>
  );
}

/** Seconds left on the phase timer, ticking; null when there is no timer. */
export function useSecondsLeft(): number | null {
  const { deadline } = useApp();
  const [now, setNow] = useState(() => performance.now());
  useEffect(() => {
    if (deadline === null) return;
    setNow(performance.now());
    const id = window.setInterval(() => setNow(performance.now()), 250);
    return () => window.clearInterval(id);
  }, [deadline]);
  return deadline === null ? null : Math.max(0, Math.ceil((deadline - now) / 1000));
}

export function clock(seconds: number): string {
  return `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, '0')}`;
}

const LOW_SECONDS = 10;
/** Phases that only show something: running out of time there costs nobody anything. */
const CALM_PHASES = ['dawn', 'verdict', 'reveal'];

function Countdown({ phase }: { phase: string }) {
  const s = useSecondsLeft();
  if (s === null) return null;
  return (
    <span class={s <= LOW_SECONDS && !CALM_PHASES.includes(phase) ? 'countdown low' : 'countdown'} role="timer">
      {clock(s)}
    </span>
  );
}

/** "3/7 voted" with one pip per player. */
export function Progress({ n, total, text }: { n: number; total: number; text: string }) {
  return (
    <div class="progress">
      <span class="pips" aria-hidden="true">
        {Array.from({ length: total }, (_, i) => (
          <i key={i} class={i < n ? 'on' : undefined} />
        ))}
      </span>
      {text}
    </div>
  );
}

/** `tone`: the winning side of a role game; score games have none. */
export function WinnerBanner({ text, tone }: { text: string; tone?: string }) {
  return (
    <section class={`winner ${tone ?? ''}`}>
      <span class="winner-icon" aria-hidden="true">
        🏆
      </span>
      <p>{text}</p>
    </section>
  );
}

/** Highest score first; everyone tied for the lead stands out. */
export function ScoreList({ seats }: { seats: Seat[] }) {
  const best = Math.max(1, ...seats.map((s) => s.score ?? 0));
  return (
    <section class="card">
      <h2>{t('scores')}</h2>
      <ul class="seats">
        {[...seats]
          .sort((a, b) => (b.score ?? 0) - (a.score ?? 0))
          .map((s) => (
            <li key={s.pid}>
              <Who pid={s.pid} small />
              <span class={s.score === best ? 'points lead' : 'points'}>{t('points', { n: s.score ?? 0 })}</span>
            </li>
          ))}
      </ul>
    </section>
  );
}

/** Shows `secret` only while pressed; releasing, cancelling or leaving hides it again. */
export function Hold({ label, children, class: cls }: { label: string; children: ComponentChildren; class?: string }) {
  const [shown, setShown] = useState(false);
  const hide = () => setShown(false);
  return (
    <div
      class={`hold ${cls ?? ''} ${shown ? 'shown' : ''}`}
      role="button"
      aria-pressed={shown}
      tabIndex={0}
      onPointerDown={(e) => {
        (e.currentTarget as HTMLElement).setPointerCapture?.(e.pointerId);
        setShown(true);
      }}
      onPointerUp={hide}
      onPointerCancel={hide}
      onLostPointerCapture={hide}
      onKeyDown={(e) => e.key === ' ' && setShown(true)}
      onKeyUp={hide}
      onBlur={hide}
      onContextMenu={(e) => e.preventDefault()}
    >
      {shown ? children : <span class="hold-label">{label}</span>}
    </div>
  );
}

export function PhaseTitle({ phase, round }: { phase: string; round?: number }) {
  return <>{tOr(`phase_${phase}`, phase, { n: round ?? 1 })}</>;
}

export function PhaseHeader({ g }: { g: { id: string; phase: string; round?: number } }) {
  return (
    <section class="phase-bar">
      <span class="phase-icon" aria-hidden="true">
        {PHASE_ICONS[g.phase] ?? '🎲'}
      </span>
      <div class="grow">
        <p class="eyebrow">{tOr(`game_${g.id}`, g.id)}</p>
        <h2>
          <PhaseTitle phase={g.phase} round={g.round} />
        </h2>
      </div>
      <Countdown phase={g.phase} />
    </section>
  );
}

/**
 * One line of typed text with a send button. The box cleans and limits what
 * arrives (core/text.h); maxLength here only saves typing. `saved` is what the
 * box holds now, shown as the field's starting value; without it the field
 * empties after sending.
 */
export function TextAnswer({
  saved,
  maxLength,
  placeholder,
  button,
  onSend,
}: {
  saved?: string;
  maxLength: number;
  placeholder: string;
  button: string;
  onSend: (text: string) => void;
}) {
  const [value, setValue] = useState(saved ?? '');
  useEffect(() => setValue(saved ?? ''), [saved]);
  const ready = value.trim().length > 0 && value.trim() !== (saved ?? '');
  return (
    <form
      class="row"
      onSubmit={(e) => {
        e.preventDefault();
        if (!ready) return;
        onSend(value.trim());
        if (saved === undefined) setValue('');
      }}
    >
      <input
        class="grow"
        value={value}
        maxLength={maxLength}
        placeholder={placeholder}
        autoComplete="off"
        enterKeyHint="send"
        onInput={(e) => setValue(e.currentTarget.value)}
      />
      <button class="secondary" type="submit" disabled={!ready}>
        {button}
      </button>
    </form>
  );
}
