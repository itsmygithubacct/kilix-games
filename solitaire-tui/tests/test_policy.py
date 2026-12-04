import dataclasses
import os
import pathlib
import struct
import tempfile
import unittest
from unittest import mock

from solitaire_tui import engine, features, policy, sim, tui
from solitaire_tui.agents import GreedyAgent
from solitaire_tui.engine import Move


def pack(widths, values, temperature=1.0) -> bytes:
    """An independent KXPOLICY v1 writer (the SDK tool is the reference)."""
    body = (b"KXPOLICY" + struct.pack("<II", 1, len(widths) - 1)
            + struct.pack(f"<{len(widths)}I", *widths) + struct.pack("<f", temperature)
            + struct.pack(f"<{len(values)}f", *values))
    return body + struct.pack("<Q", policy.fnv1a64(body))


# 2 -> 3 -> 2, the kilix-game-kit reference network and digest
REF = [1, -1, 0.5, 0.5, -2, 1, 0, 0.25, -0.5, 1, 2, -1, -1, 0.5, 3, 0.1, -0.2]


class ReaderTest(unittest.TestCase):
    def test_reference_blob_digest_and_forward(self):
        blob = pack([2, 3, 2], REF, 1.5)
        # the digest the C and Python SDK tests assert for this blob
        self.assertEqual(struct.unpack_from("<Q", blob, len(blob) - 8)[0],
                         0xc08fcc42e5238118)
        net = policy.Policy(blob)
        # Layer 0 weights [[1,-1],[.5,.5],[-2,1]], biases [0,.25,-.5]:
        # hidden = relu([1, 1.75, -3.5]) = [1, 1.75, 0]. Layer 1 weights
        # [[1,2,-1],[-1,.5,3]], biases [.1,-.2]: out = [4.6, -0.325], the
        # values kilix-game-kit's C test asserts for this blob.
        out = net.forward([2.0, 1.0])
        self.assertAlmostEqual(out[0], 4.6, places=6)
        self.assertAlmostEqual(out[1], -0.325, places=6)
        self.assertAlmostEqual(net.temperature, 1.5)

    def test_refuses_damage(self):
        blob = pack([2, 3, 2], REF)
        cases = {
            "magic": b"KXPOLICZ" + blob[8:],
            "truncated": blob[:-1],
            "trailing": blob + b"\0",
            "flipped": blob[:40] + bytes([blob[40] ^ 1]) + blob[41:],
            "version": pack([2, 3, 2], REF)[:8] + struct.pack("<I", 2) + blob[12:],
            "nan": pack([2, 3, 2], [float("nan")] + REF[1:]),
            "too wide": pack([257, 1], [0.0] * 258),
        }
        for name, bad in cases.items():
            with self.subTest(name):
                with self.assertRaises(policy.PolicyError):
                    policy.Policy(bad)
        policy.Policy(pack([256, 1], [0.0] * 257))          # the SDK's bound itself loads

    def test_truncated_headers_are_policy_errors(self):
        shipped = policy.BLOB.read_bytes()
        for n in (0, 8, 15, 16, 17, 20, 24, 28, 40):
            with self.subTest(bytes=n):
                with self.assertRaises(policy.PolicyError):
                    policy.Policy(shipped[:n])


class ShippedPlayerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.net = policy.default_policy()
        if cls.net is None:
            raise AssertionError(f"shipped policy missing or damaged: {policy.BLOB}")

    def test_shape_matches_the_game(self):
        self.assertEqual(self.net.widths[0], features.FEATURE_COUNT)
        self.assertEqual(self.net.widths[-1], 1)

    def test_plays_legal_games(self):
        for seed in (1, 2):
            agent = policy.NeuralAgent(self.net)
            result = sim.play(agent, seed)                 # apply() checks legality
            self.assertIn(result.reason, ("won", "resigned", "stuck"))


def _zero_network() -> policy.Policy:
    """A valid blob whose network scores every move 0: the move priority
    alone, first candidate on a tie."""
    widths = [features.FEATURE_COUNT, 64, 64, 1]
    count = sum(widths[i] * widths[i + 1] + widths[i + 1] for i in range(len(widths) - 1))
    return policy.Policy(pack(widths, [0.0] * count))


def _play(args):
    kind, seed = args
    agent = {"greedy": GreedyAgent,
             "neural": policy.NeuralAgent,
             "zero": lambda: policy.NeuralAgent(_zero_network())}[kind]()
    return kind, sim.play(agent, seed, False, 1000).won


class StrengthGateTest(unittest.TestCase):
    """The shipped player must still play: on regression deals 700000-700199
    (used by no training, selection or held-out run) it wins 105 when
    shipped, greedy 28, and the same move priority with an all-zero network
    (a valid digest, every score 0) 90. Games are deterministic, so the
    counts are exact; the margins below leave room for harmless float drift,
    not for a broken network or a lost move priority."""

    def test_neural_beats_greedy_and_the_bare_priority(self):
        from multiprocessing import Pool
        kinds = ("greedy", "neural", "zero")
        jobs = [(k, s) for k in kinds for s in range(700000, 700200)]
        with Pool(min(8, os.cpu_count() or 1)) as pool:
            results = pool.map(_play, jobs, chunksize=10)
        wins = {k: sum(w for kind, w in results if kind == k) for k in kinds}
        self.assertGreaterEqual(wins["neural"], wins["greedy"] + 60, wins)
        self.assertGreaterEqual(wins["neural"], wins["zero"] + 8, wins)


class PriorityTest(unittest.TestCase):
    """policy.priority: the tiers the network chooses within."""

    def test_unsafe_home_waits_behind_waste_plays(self):
        three = engine.card(3, 0)                       # 3 of spades on the waste
        red_four = engine.card(4, 1)                    # 4 of hearts it could go on
        rest = tuple(c for c in range(52)
                     if c not in (three, red_four) and not (engine.suit_of(c) == 0
                                                            and engine.rank_of(c) <= 2))
        s = engine.State(stock=rest, waste=(three,), found=(2, 0, 0, 0),
                         tableau=((red_four,), (), (), (), (), (), ()))
        home, onto = Move(engine.WASTE_FOUND), Move(engine.WASTE_TAB, dst=0)
        self.assertIn(home, engine.legal_moves(s))
        self.assertIn(onto, engine.legal_moves(s))
        # hearts and diamonds have no 2 home: the 3 of spades may still be built on
        self.assertLess(policy.priority(s, home), policy.priority(s, onto))
        safe = dataclasses.replace(s, found=(2, 2, 2, 0))
        self.assertGreater(policy.priority(safe, home), policy.priority(safe, onto))

    def test_freeing_a_home_card_comes_before_dealing(self):
        ace, five, four, six = (engine.card(1, 0), engine.card(5, 1),
                                engine.card(4, 0), engine.card(6, 0))
        s = engine.State(stock=tuple(c for c in range(52) if c not in (ace, five, four, six)),
                         tableau=((ace, five, four), (six,), (), (), (), (), ()))
        run = Move(engine.TAB_TAB, src=0, dst=1, count=2)
        self.assertIn(run, engine.legal_moves(s))
        self.assertGreater(policy.priority(s, run), policy.priority(s, Move(engine.DEAL)))

    def test_turn_ups_share_one_tier(self):
        s = engine.deal(3)
        reveals = [m for m in engine.legal_moves(s) if m.kind == engine.TAB_TAB
                   and m.count == len(s.face_up(m.src)) and s.down[m.src] > 0]
        for seed in range(4, 60):
            if len(reveals) > 1 and len({s.down[m.src] for m in reveals}) > 1:
                break
            s = engine.deal(seed)
            reveals = [m for m in engine.legal_moves(s) if m.kind == engine.TAB_TAB
                       and m.count == len(s.face_up(m.src)) and s.down[m.src] > 0]
        self.assertGreater(len({s.down[m.src] for m in reveals}), 1)
        self.assertEqual({policy.priority(s, m) for m in reveals}, {80.0})


class DamagedPolicyFallbackTest(unittest.TestCase):
    def test_a_damaged_blob_falls_back_to_greedy(self):
        with tempfile.TemporaryDirectory() as tmp:
            bad = pathlib.Path(tmp) / "damaged.kxpol"
            bad.write_bytes(policy.BLOB.read_bytes()[:20])
            with mock.patch.object(policy, "BLOB", bad), mock.patch.object(policy, "_cached", None):
                self.assertIsNone(policy.default_policy())
                g = tui.Game.new(7)
                g.show_hint()
                self.assertTrue(g.message.startswith("hint (greedy): "), g.message)


class TuiPlayerTest(unittest.TestCase):
    def test_hint_is_neural_in_both_modes(self):
        g = tui.Game.new(7)
        g.show_hint()
        self.assertTrue(g.message.startswith("hint (neural): "), g.message)
        g3 = tui.Game.new(7, draw3=True)
        g3.show_hint()
        self.assertTrue(g3.message.startswith("hint (neural): "), g3.message)

    def test_autoplay_moves_and_any_key_stops_it(self):
        g = tui.Game.new(7)
        g.key(ord("p"))
        self.assertTrue(g.autoplay)
        before = g.state
        g.autoplay_step()
        self.assertNotEqual(g.state, before)
        self.assertEqual(len(g.undo), 1)                   # undo still works
        g.key(ord("x"))
        self.assertFalse(g.autoplay)
        g.autoplay_step()                                  # stopped: no move
        self.assertEqual(len(g.undo), 1)

    def test_autoplay_stops_on_a_deal_that_only_cycles(self):
        # Deals 1 and 7 end "stuck" in sim.play after 72 and 81 moves (a
        # position seen a third time); auto-play must stop at the same point.
        for seed, moves in ((1, 72), (7, 81)):
            with self.subTest(seed=seed):
                g = tui.Game.new(seed)
                g.toggle_autoplay()
                steps = 0
                while g.autoplay and steps < 700:
                    g.autoplay_step()
                    steps += 1
                self.assertFalse(g.autoplay)
                self.assertEqual(steps, moves)
                self.assertIn("stuck", g.message)

    def test_autoplay_plays_deal_three(self):
        g = tui.Game.new(7, draw3=True)
        g.toggle_autoplay()
        self.assertTrue(g.autoplay)
        before = g.state
        g.autoplay_step()
        self.assertNotEqual(g.state, before)
        self.assertTrue(g.state.draw3)

    def test_neural_move_matches_the_agent(self):
        g = tui.Game.new(12)
        agent = policy.NeuralAgent(policy.default_policy())
        for _ in range(15):
            move, who = g.advice()
            self.assertEqual(who, "neural")
            expected = agent.choose(g.state, engine.legal_moves(g.state))
            self.assertEqual(move, expected)
            if move is None:
                break
            g.play(move)


if __name__ == "__main__":
    unittest.main()
