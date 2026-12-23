#!/usr/bin/env python3
"""Stage 5.7 in-game tests (test game only, private display :73; never the user's desktop). Needs a session with
CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1 (ingame_session.py --stay).

  decoy      Green Beret: Q drops his decoy (original); hovering it gives the Hand + CUR_COGER; hovering and the wheel
             never retrieve or switch it (on/off bit +0x38 & 4, knapsack slots unchanged); the original I still switches
             it and the Hand is still offered when it is on; leaving -> Move; the click is the original retrieval
  weapons    parameterised over the Mission 1 commandos with targeted weapons (Marine, Driver; the Green Beret is the
             4.3-5.6 regression): a living enemy -> the commando's default; the wheel cycles his list in order, wraps,
             both directions; leaving -> Move. Never clicks on a soldier (no shot is fired).
Names are analyst-assigned."""
import os, re, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402
import stage53_decoy as D  # noqa: E402
import stage56_body as B  # noqa: E402
from stage42_experiments import T, check, log_mark  # noqa: E402

HAND, DECOY, ON, OFF = 0x0F, 0x25, 0x27, 0x26
COMMANDOS = (  # key, token, list (wheel order), enemy default (D121)
    (3, 'LANCHERO', (0x07, 0x01, 0x48), 0x07),
    (5, 'CONDUC', (0x01, 0x20), 0x01),
    (1, 'COMANDO', (0x07, 0x01), 0x07),
)
NAMES = {0x07: 'CUCHILLO', 0x01: 'PISTOLA', 0x48: 'ARPON', 0x20: 'METRALLETA'}


def slots(g):
    eng, s = g.sub(); arr = g.m.u32(s + 0xD80); out = {}
    for i in range(16):
        t = g.m.u32(arr + i * 0x94 + 0x20)
        if not t: break
        out[t] = g.m.u32(arr + i * 0x94 + 0x2C)
    return out


def decoy_elem(g):
    for n, e in g.elems().items():
        if g.m.u32(e + 0x228) & 0x100 and not g.m.u32(e + 0x228) & 0x1000: return n, e
    return None, 0


def quiet(g, e):
    """the decoy's switch bit and the knapsack decoy slots (what hovering/scrolling must never change)"""
    sl = slots(g)
    return (g.m.u32(e + 0x38) & 4, sl.get(DECOY), sl.get(OFF), sl.get(ON))


def grp_decoy(g):
    print('== decoy: Hand over the deployed decoy; hovering/scrolling never retrieve or switch it', flush=True)
    T('post', 1); time.sleep(1.0)
    g.centre_on(g.elems()['COMANDO']); g.to_movement()
    T('post', 'Q'); time.sleep(2.5)
    n, e = decoy_elem(g)
    check(bool(e) and slots(g).get(DECOY) == 0, f'decoy: Q deployed it (original) ({n})')
    if not e: return
    p = g.on_screen(e)
    gq = (p[0] + 70, p[1] + 70)
    g.hover(*gq, 0.5); g.to_movement()
    q0 = quiet(g, e); mk = log_mark()
    g.hover(*p); s, ms = g.wait(lambda s: s.get('sel') == HAND, 1.5)
    check(ms is not None and s.get('state') == 3, f'decoy: Move + decoy -> Hand ({ms} ms)')
    check(g.wait_cursor('CUR_COGER'), f'decoy: the game shows its own Hand cursor ({g.cursor()})')
    check(B.lines(mk, 'hand: decoy') and 'Hand offered' in B.lines(mk, 'hand: decoy')[-1], 'decoy: eligibility logged (the Hand\'s element test)')
    time.sleep(1.0)
    check(quiet(g, e) == q0 and decoy_elem(g)[1] == e, f'decoy: hovering neither retrieved nor switched it ({quiet(g, e)})')
    mk = log_mark(); D.wheel(1); D.wheel(-1); D.wheel(-1); time.sleep(0.6)
    ign = B.lines(mk, 'the only action here is HAND (single-action context: deployed decoy)')
    check(g.snap().get('sel') == HAND and len(ign) == 3, f'decoy: the wheel keeps the Hand ({len(ign)}/3 steps logged)')
    check(quiet(g, e) == q0 and decoy_elem(g)[1] == e, 'decoy: scrolling neither retrieved nor switched it')
    g.hover(*gq); s, ms = g.wait(lambda s: s.get('state') == 2, 1.5)
    check(ms is not None, f'decoy: leaving to ground -> Move ({ms} ms)')
    # the original I still switches it; switched on, the Hand is still offered and nothing switches it back
    T('post', 'I'); time.sleep(1.0)
    q1 = quiet(g, e)
    check(q1[0] != q0[0], f'decoy: the original I switches it ({q0[0]} -> {q1[0]})')
    g.to_movement(); g.hover(*p); s, ms = g.wait(lambda s: s.get('sel') == HAND, 1.5)
    D.wheel(1); time.sleep(0.6)
    check(ms is not None and quiet(g, e) == q1 and g.snap().get('sel') == HAND, 'decoy: switched on: Hand offered, wheel keeps it, state kept')
    g.hover(*gq); g.wait(lambda s: s.get('state') == 2, 1.5)
    T('post', 'I'); time.sleep(1.0)
    check(quiet(g, e) == q0, 'decoy: the original I switches it back')
    # the click is the original retrieval (Hand order: approach + pick up)
    g.hover(*p); g.wait(lambda s: s.get('sel') == HAND, 1.5)
    mk = log_mark(); T('seq', 0, f'W:{p[0]},{p[1]}', f'c:{p[0]},{p[1]}')
    # retrieved: back in the knapsack; the element stays, held (+0x134 = his container) and in no list (+0x38 = 0) (F.21.2)
    ok = g.until(lambda: slots(g).get(DECOY) == 1 and g.m.u32(e + 0x134) != 0 and not g.m.u32(e + 0x38) & 0x10, 12)
    check(ok is not None, f'decoy: click -> original retrieval (in the knapsack: {slots(g).get(DECOY)}, held +0x134={g.m.u32(e + 0x134):#x})')
    g.idle(3); g.to_movement(); mk = log_mark(); g.hover(*p, 1.0)
    check(g.snap().get('state') == 2 and not B.selects(mk), 'decoy: after retrieval its old place -> no Hand (held decoy never offered)')
    sel_calls = [l for l in B.auto_calls(mk) if '(OnCommand)' in l]
    check(not sel_calls, f'decoy: no selection call by the DLL for the click (original execution) {[l[11:90] for l in sel_calls]}')
    g.idle(4); g.to_movement()


def grp_weapons(g):
    print('== weapons: per commando, enemy default + wheel cycle over a living enemy (never fires)', flush=True)
    for key, tok, items, dflt in COMMANDOS:
        T('post', key); time.sleep(1.2)
        if g.snap().get('token') != tok:
            check(False, f'{tok}: selected with key {key} ({g.snap().get("token")})'); continue
        E = g.elems(); g.centre_on(E[B.SENTRY]); sp = g.on_screen(E[B.SENTRY])
        if not sp: check(False, f'{tok}: sentry on screen'); continue
        gq = (sp[0] + 60, sp[1] + 80)
        g.hover(*gq, 0.5); g.to_movement()
        mk = log_mark(); g.hover(*sp); s, ms = g.wait(lambda s: s.get('sel') == dflt, 1.5)
        check(ms is not None and s.get('state') == 3, f'{tok}: living enemy -> {NAMES[dflt]} ({ms} ms)')
        seen = [g.snap().get('sel')]
        for _ in range(len(items)):
            D.wheel(1); time.sleep(0.5); seen.append(g.snap().get('sel'))
        i0 = items.index(dflt)
        want = [items[(i0 + k) % len(items)] for k in range(len(items) + 1)]
        check(seen == want, f'{tok}: wheel up cycles {[NAMES[t] for t in want]} ({[NAMES.get(t, t) for t in seen]})')
        back = []
        for _ in range(len(items)):
            D.wheel(-1); time.sleep(0.5); back.append(g.snap().get('sel'))
        wantb = [items[(i0 - k) % len(items)] for k in range(1, len(items) + 1)]
        check(back == wantb, f'{tok}: wheel down reverses ({[NAMES.get(t, t) for t in back]})')
        check(g.snap().get('state') == 3 and not g.order()[0], f'{tok}: nothing executed (state 3, no order)')
        g.hover(*gq); s, ms = g.wait(lambda s: s.get('state') == 2, 1.5)
        check(ms is not None, f'{tok}: leaving to ground -> Move ({ms} ms)')
        g.to_movement()
    T('post', 1); time.sleep(1.0)


def main():
    which = sys.argv[1:] or ['decoy', 'weapons']
    lt = X.log_text()
    if 'CEC_TEST_HOOKS=1' not in lt or 'CEC_TARGET_DIAG=1' not in lt:
        sys.exit('needs a session with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1')
    # Stage 6.1: the Sniper's list is PISTOLA,MIRILLA and every list is verified (D124)
    check(('0.5.7-stage5.7' in lt or re.search(r'-stage[6-9]', lt)) and 'LANCHERO[CUCHILLO,PISTOLA,ARPON]' in lt and
          'CONDUC[PISTOLA,METRALLETA]' in lt and ('FRANCOT[PISTOLA,FUSIL](unverified)' in lt or 'FRANCOT[PISTOLA,MIRILLA]' in lt),
          'startup: version 5.7 or later, weapon lists logged')
    g = B.restart(B.G())
    if 'weapons' in which: grp_weapons(g)
    if 'decoy' in which: grp_decoy(g)
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in B.notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
