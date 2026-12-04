#!/usr/bin/env python3
"""Classify the bundled puzzles by tactical theme (needs python-chess).

    python3 tools/puzzle_themes.py [src/puzzles.inc]

For each puzzle it finds the key move, the main line (the defence that
delays mate longest, then the fastest mate) and reports the themes the line
shows, judged from the positions themselves:

  sacrifice      the key move hands over material (the piece can be taken,
                 or a capture loses value), and the line still mates
  quiet          the key move neither checks nor captures
  checks         every attacking move in the line gives check
  double-check, discovered-check
  back-rank      the mated king stands on its back rank, held there by its
                 own pieces on the rank in front
  smothered      a knight mates a king whose every flight square holds its
                 own pieces
  kiss           a queen mates from a square next to the king, defended
  corridor       a rook or queen mates along a rank or file the king cannot
                 leave because its own pieces block the sides
  two-rooks / queen-and-rook   the heavy pieces that take part in the mate
  king-hunt      checks drive the king at least two squares from where it
                 stood
  open-king      the king is mated at least three ranks from its back rank
  knight-mate, bishop-mate, pawn-mate   the mating piece, when not heavy
  promotion      a pawn promotes in the line

It prints the theme set and the name in puzzles.inc so a name can be checked
against what the position really shows. It exits 1 if a name claims a theme
(by keyword) the line does not show.
"""
import re
import sys

import chess

VALUE = {chess.PAWN: 1, chess.KNIGHT: 3, chess.BISHOP: 3, chess.ROOK: 5,
         chess.QUEEN: 9, chess.KING: 0}

# name keyword -> theme it claims
CLAIMS = {
    "back rank": "back-rank", "smothered": "smothered", "kiss": "kiss",
    "corridor": "corridor", "sacrifice": "sacrifice", "quiet": "quiet",
    "hunt": "king-hunt", "rook ladder": "two-rooks", "two rooks": "two-rooks",
    "queen and rook": "queen-and-rook", "promotion": "promotion",
    "discovered": "discovered-check", "double check": "double-check",
    "checks": "checks", "open": "open-king", "knight": "knight-mate",
    "bishop": "bishop-mate",
}


_memo = {}


def _ordered(board):
    """Checks first, then captures, then the rest: mates are found early."""
    moves = list(board.legal_moves)
    moves.sort(key=lambda m: (not board.gives_check(m), not board.is_capture(m)))
    return moves


def mates(board, n):
    """Can the side to move force mate within n of its own moves?"""
    if n <= 0:
        return False
    key = (board._transposition_key(), n)
    if key in _memo:
        return _memo[key]
    result = False
    for mv in _ordered(board):
        board.push(mv)
        ok = forced(board, n - 1)
        board.pop()
        if ok:
            result = True
            break
    _memo[key] = result
    return result


def forced(board, n):
    """After the attacker's move: does every defence lose within n more?"""
    if board.is_checkmate():
        return True
    if n <= 0 or board.is_game_over():
        return False
    for dm in board.legal_moves:
        board.push(dm)
        good = mates(board, n)
        board.pop()
        if not good:
            return False
    return True


def mate_in(board, n):
    """Moves that force mate in <= n (the side to move mates)."""
    out = []
    for mv in _ordered(board):
        board.push(mv)
        ok = forced(board, n - 1)
        board.pop()
        if ok:
            out.append(mv)
    return out


def depth_to_mate(board, limit):
    for d in range(1, limit + 1):
        if mates(board, d):
            return d
    return None


def main_line(board, n):
    """Key move, then longest defence and quickest mate."""
    line = []
    b = board.copy()
    for ply in range(2 * n - 1):
        if ply % 2 == 0:
            left = n - ply // 2
            for d in range(1, left + 1):
                moves = mate_in(b, d)
                if moves:
                    mv = moves[0]
                    break
        else:
            best, best_d = None, -1
            for dm in b.legal_moves:
                b.push(dm)
                d = depth_to_mate(b, n) or 99
                b.pop()
                if d > best_d:
                    best, best_d = dm, d
            mv = best
        line.append(mv)
        b.push(mv)
        if b.is_checkmate():
            break
    return line


def hangs(board, mv):
    """Does the moved piece stand en prise with a losing exchange?"""
    mover = board.piece_at(mv.from_square)
    gain = VALUE[board.piece_at(mv.to_square).piece_type] if board.is_capture(mv) and \
        board.piece_at(mv.to_square) else 0
    b = board.copy()
    b.push(mv)
    attackers = b.attackers(b.turn, mv.to_square)
    if not attackers:
        return False
    piece = mover.piece_type if not mv.promotion else mv.promotion
    defended = bool(b.attackers(not b.turn, mv.to_square))
    cheapest = min(VALUE[b.piece_at(s).piece_type] or 100 for s in attackers)
    loss = VALUE[piece] if not defended else max(0, VALUE[piece] - cheapest)
    return loss - gain >= 2


def themes(fen, n):
    board = chess.Board(fen)
    attacker = board.turn
    home_rank = 7 if attacker == chess.WHITE else 0   # defender's back rank
    king_home = board.king(not attacker)
    line = main_line(board, n)
    t = set()
    b = board.copy()
    key = line[0]
    if not b.is_capture(key) and not b.gives_check(key):
        t.add("quiet")
    attacking_checks = True
    for i, mv in enumerate(line):
        if i % 2 == 0:
            if hangs(b, mv):
                t.add("sacrifice")
            if not b.gives_check(mv):
                attacking_checks = False
            if mv.promotion:
                t.add("promotion")
            b.push(mv)
            if b.is_check():
                checkers = b.checkers()
                if len(checkers) > 1:
                    t.add("double-check")
                elif mv.to_square not in checkers:
                    t.add("discovered-check")
        else:
            b.push(mv)
    if attacking_checks:
        t.add("checks")
    assert b.is_checkmate(), fen
    ksq = b.king(not attacker)
    last = line[-1]
    mater = b.piece_at(last.to_square)
    kr, kf = chess.square_rank(ksq), chess.square_file(ksq)
    if chess.square_distance(ksq, king_home) >= 2 and "checks" in t:
        t.add("king-hunt")
    if abs(kr - home_rank) >= 3:
        t.add("open-king")
    if mater.piece_type in (chess.KNIGHT, chess.BISHOP, chess.PAWN):
        t.add(chess.piece_name(mater.piece_type) + "-mate")
    flights = [s for s in chess.SquareSet(chess.BB_KING_ATTACKS[ksq])]
    own = [s for s in flights if b.piece_at(s) and b.piece_at(s).color != attacker]
    if mater.piece_type == chess.KNIGHT and len(own) == len(flights) - \
            sum(1 for s in flights if b.piece_at(s) and b.piece_at(s).color == attacker):
        if all(b.piece_at(s) for s in flights):
            t.add("smothered")
    if mater.piece_type in (chess.ROOK, chess.QUEEN):
        same_rank = chess.square_rank(last.to_square) == kr
        same_file = chess.square_file(last.to_square) == kf
        if kr == home_rank and same_rank:
            fwd = kr - 1 if home_rank == 7 else kr + 1
            front = [chess.square(f, fwd) for f in range(max(0, kf - 1), min(7, kf + 1) + 1)]
            if any(b.piece_at(s) and b.piece_at(s).color != attacker for s in front):
                t.add("back-rank")
        if mater.piece_type == chess.QUEEN and chess.square_distance(last.to_square, ksq) == 1 \
                and b.attackers(attacker, last.to_square):
            t.add("kiss")
        if (same_rank or same_file) and chess.square_distance(last.to_square, ksq) > 1:
            side = [chess.square(kf + d, kr) for d in (-1, 1) if 0 <= kf + d < 8] if same_file \
                else [chess.square(kf, kr + d) for d in (-1, 1) if 0 <= kr + d < 8]
            if side and all(b.piece_at(s) and b.piece_at(s).color != attacker for s in side):
                t.add("corridor")
    heavy = {}
    for sq in b.attackers(attacker, ksq) | chess.SquareSet(
            s for f in flights for s in b.attackers(attacker, f)):
        p = b.piece_at(sq)
        if p.piece_type in (chess.ROOK, chess.QUEEN):
            heavy[p.piece_type] = heavy.get(p.piece_type, 0) + 1
    if heavy.get(chess.ROOK, 0) >= 2:
        t.add("two-rooks")
    if heavy.get(chess.ROOK) and heavy.get(chess.QUEEN):
        t.add("queen-and-rook")
    return t, line, mater


def main(argv):
    path = argv[1] if len(argv) > 1 else "src/puzzles.inc"
    rx = re.compile(r'\{ "([^"]+)", (\d), "([^"]+)" \}')
    bad = 0
    for i, m in enumerate(rx.finditer(open(path).read())):
        fen, n, name = m.group(1), int(m.group(2)), m.group(3)
        t, line, mater = themes(fen, n)
        board = chess.Board(fen)
        san = board.variation_san(line)
        claims = {v for k, v in CLAIMS.items() if k in name.lower()}
        missing = claims - t
        bad += bool(missing)
        print(f"{i:2d} m{n} {name:22s} {'MISMATCH ' + str(sorted(missing)) if missing else 'ok'}"
              f"\n      {san}  [{chess.piece_name(mater.piece_type)} mates]  {', '.join(sorted(t))}", flush=True)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
