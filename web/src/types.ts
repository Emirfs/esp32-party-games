// Shapes of the box's `view` message (docs/protocol.md). Keys the protocol
// marks optional, and game keys that only exist in some phases, are optional
// here too: the UI must survive any of them missing.

export interface Profile {
  name: string;
  avatar: string;
  color: number;
  played?: number;
  won?: number;
}

export interface Player {
  pid: number;
  name: string;
  avatar: string;
  color: number;
  online: boolean;
  ready: boolean;
  inGame: boolean;
}

export interface GameInfo {
  id: string;
  min: number;
  max: number;
}

export interface BoxInfo {
  ssid: string;
  wifiPass: string;
}

export interface Seat {
  pid: number;
  /** Vampires, Who's the Spy. */
  alive?: boolean;
  role?: string;
  /** Who's Most Likely: present only where the view may show it. */
  score?: number;
}

export interface Dawn {
  died: number;
  suspicion?: { pid: number; n: number }[];
}

export interface VoteState {
  round: number;
  candidates: number[];
  /** -2 = not voted, -1 = nobody. Absent on the board. */
  mine?: number;
  cast: number;
  voters: number;
}

export interface Tally {
  round: number;
  votes: { voter: number; target: number }[];
  /** Vampires: the lynched player, -1 = nobody. */
  lynched?: number;
  /** Who's the Spy: the voted-out player, -1 = nobody. */
  out?: number;
  role?: string;
  runoff?: boolean;
}

export interface VampiresOptions {
  revealRole: boolean;
  ghostsSeeRoles: boolean;
  suspicion: boolean;
  jester: boolean;
  discussionSec: number;
  voteSec: number;
}

export interface SpyOptions {
  spyKnowsCategory: boolean;
  lastGuess: boolean;
  rounds: number;
  clueSec: number;
  voteSec: number;
}

/** Start options of any game, by option name. */
export type GameOptions = Record<string, boolean | number>;

/** Who's the Spy: word indexes into SPY_WORDS (web/src/i18n.ts). */
export interface Secret {
  category?: number;
  word?: number;
  /** Impostor Word: the word pair and this phone's side of it (at the end: the civilians' side). */
  pair?: number;
  side?: number;
}

export interface Clues {
  first: number;
  order: number[];
}

export interface SpyGuess {
  spy: number;
  category: number;
  choices: number[];
  /** -1 = no guess (yet). */
  pick: number;
}

export interface LikelyReveal {
  counts: { pid: number; n: number }[];
  top: number[];
  /** Only with open votes. */
  votes?: { voter: number; target: number }[];
  scored?: number[];
}

/** Who Wrote It: one answer while guessing (no author) or at the reveal. */
export interface WroteAnswer {
  k: number;
  text: string;
  mine?: boolean;
  guess?: number;
  author?: number;
  right?: number[];
}

/** Same Mind: everyone who wrote the same answer. */
export interface SameGroup {
  answer: string;
  scored: boolean;
  players: number[];
}

/** Keys shared by the private game view and the public board. */
export interface TableView {
  id: string;
  phase: string;
  phaseId: number;
  round?: number;
  players?: Seat[];
  dawn?: Dawn;
  vote?: VoteState;
  tally?: Tally;
  winner?: string;
  // Who's the Spy
  rounds?: number;
  secret?: Secret;
  clues?: Clues;
  guess?: SpyGuess;
  // Who's Most Likely: my pick at reveal. Who Wrote It, Same Mind: my answer while writing.
  mine?: number | string;
  scoredMe?: boolean;
  correctMe?: number;
  prompt?: number;
  openVotes?: boolean;
  reveal?: LikelyReveal;
  winners?: number[];
  // Who Wrote It, Same Mind
  question?: string;
  progress?: { done: number; total: number };
  answers?: WroteAnswer[];
  groups?: SameGroup[];
}

export interface GameView extends TableView {
  seated: boolean;
  options?: Partial<GameOptions>;
  role?: string;
  alive?: boolean;
  acked?: boolean;
  ackCount?: number;
  ackTotal?: number;
  task?: { kind: string; targets: number[]; pick: number };
  allies?: { pid: number; pick: number }[];
  seen?: { pid: number; vampire: boolean }[];
}

export interface BoardView extends TableView {
  acted?: number;
  actors?: number;
}

export interface View {
  me: number;
  profile: Profile | null;
  admin: number;
  isAdmin: boolean;
  full: boolean;
  players: Player[];
  games: GameInfo[];
  endsIn: number;
  box?: BoxInfo;
  game?: GameView;
  board?: BoardView;
}
