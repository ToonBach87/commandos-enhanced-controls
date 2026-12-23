#!/usr/bin/env python3
"""Stage 5.3-5.4 contextual decoy for the Green Beret, in-game (test game only: working copy, cec-test or cec-proton
prefix, private display :73).

Needs a session started with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1 ... ingame_session.py --stay, with the
contextual decoy on (the default). Mission 1, Green Beret, starting area; the mission is restarted between groups.
Input: cec_sendkey (posted / SendInput; the real pointer of the private display is warped). Evidence: the DLL's
'terrain wheel', 'decoy', 'sequencer:', 'move #' log lines, the knapsack slots and panel read through /proc/<pid>/mem
(read-only), and screenshots of the private display compared with the composed cursor (built from the install's own
WARGAME.DIR by builds/tools/cec_artpreview into logs/stage53_shots, git-ignored: the shots contain game artwork).

Groups (default: all):
  wheel        wheel up/down Move <-> Decoy (both directions, wrapping), nothing changes in the game, cursor on screen
               (screenshot match), back to Move; mouse moves over open ground keep the pending decoy
  transitions  pending decoy ended by: an enemy (automatic knife follows), an object, the interface, a key (X: the
               player's knife), a right-click, Q (the original drop), another commando; nothing deployed
  success      decoy deployed after the confirmed arrival with camera arrow keys while pending and while walking, edge
               scrolling while walking; one call; afterwards not offered again (no retry, no duplicate)
  negative     right-click during the walk, replacement click, unreachable destination, adjusted destination,
               unobserved arrival, pause during the walk, mission restart during the walk
  original     original Q drop, I on/off switching, retrieval by the original controls, availability afterwards
Usage: stage53_decoy.py [group ...]
"""
import math, os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage43_context as C  # noqa: E402
import stage42_experiments as X  # noqa: E402
import stage51_move as M  # noqa: E402
from stage42_experiments import T, check, log_mark, log_since, ROOT  # noqa: E402

SHOTS = os.path.join(ROOT, 'logs', 'stage53_shots')
notes = []
A, MID, FAR, ADJ = M.A, M.MID, M.FAR, M.ADJ


def note(s): notes.append(s); print('note:', s, flush=True)


def lines(mk, key): return [l for l in log_since(mk).splitlines() if key in l]


def tw(mk): return lines(mk, 'terrain wheel')


def ended(mk): return [l for l in lines(mk, 'sequencer: ended in state')]


def calls(mk): return M.oncommand_calls(mk)


def wheel(d, n=1):
    for _ in range(n): T('wheel', 120 * d, 1, 0, 0); time.sleep(0.25)


def pending(g): return bool(g.dll_pending())


class G(M.G5):
    def dll_pending(self, mk=None):
        """pending decoy according to the log: the last terrain-wheel arming not followed by an end"""
        lt = X.log_text()
        a = lt.rfind('Move -> Decoy'); e = lt.rfind('sequencer: ended in state')
        return a > e

    def ground(self, w):
        x, y = self.client(w); self.hover(x, y, 0.3); return x, y


# ------------------------------------------------------------------------------------------------ presentation
def grab():
    os.makedirs(SHOTS, exist_ok=True)
    r = subprocess.run(['ffmpeg', '-loglevel', 'error', '-f', 'x11grab', '-draw_mouse', '0', '-video_size', '648x506',
                        '-i', os.environ.get('DISPLAY', ':73'), '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'rgb24',
                        '-'], capture_output=True, env=_tool_env())
    if len(r.stdout) == 648 * 506 * 3: return r.stdout
    note(f'screen capture failed (ffmpeg rc {r.returncode}: {r.stderr[-160:]!r}): on-screen checks NOT run')
    return None


def _tool_env():
    # native tools (ffmpeg) must not inherit a Proton runtime's library path
    e = dict(os.environ); e.pop('LD_LIBRARY_PATH', None); return e


def save_png(raw, w, h, path):
    subprocess.run(['ffmpeg', '-loglevel', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-video_size', f'{w}x{h}',
                    '-i', '-', '-frames:v', '1', path], input=raw, capture_output=True, env=_tool_env())


def composite(item='0x25'):
    out = os.path.join(SHOTS, 'composite' if item == '0x25' else 'composite_' + item)
    os.makedirs(SHOTS, exist_ok=True)
    r = subprocess.run([os.path.join(ROOT, 'builds', 'tools', 'cec_artpreview'), os.path.join(ROOT, 'game', 'working', 'WARGAME.DIR'),
                        item, out, '8'], capture_output=True, text=True, env=_tool_env())
    m = re.search(r'icon box (\d+) (\d+) (\d+) (\d+)', r.stdout)
    if r.returncode or not m: return None
    d = open(out + '.rgba', 'rb').read(); hdr, px = d.split(b'\n', 1); w, h = map(int, hdr.split())
    return {'w': w, 'h': h, 'px': px, 'icon': tuple(map(int, m.groups()))}


def match(raw, comp, ox, oy, region=None, tol=12):
    """share of the composite's opaque pixels (optionally inside region x,y,w,h of the composite) found on screen at ox,oy"""
    n = ok = 0
    for y in range(comp['h']):
        for x in range(comp['w']):
            if region and not (region[0] <= x < region[0] + region[2] and region[1] <= y < region[1] + region[3]): continue
            p = (y * comp['w'] + x) * 4
            if comp['px'][p + 3] != 255: continue
            sx, sy = ox + x, oy + y
            if not (0 <= sx < 648 and 0 <= sy < 506): continue
            q = (sy * 648 + sx) * 3
            n += 1
            ok += all(abs(raw[q + k] - comp['px'][p + k]) <= tol for k in range(3))
    return ok / n if n else 0.0


def locate(raw, comp, x, y):
    """best screen offset of the composite near client point x,y (the window's client origin is not assumed)"""
    best = (0.0, 0, 0)
    for oy in range(y - 5, y + 40):
        for ox in range(x - 5, x + 15):
            r = match(raw, comp, ox, oy, region=(0, 0, 24, 16))   # the arrow head: cheap first pass
            if r > best[0]: best = (r, ox, oy)
    return best


def crop_save(raw, ox, oy, name, scale=8):
    w, h = 64, 48
    x0, y0 = max(0, ox - 10), max(0, oy - 8)
    one = bytearray()
    for y in range(h):
        one += raw[((y0 + y) * 648 + x0) * 3:((y0 + y) * 648 + x0 + w) * 3]
    big = bytearray()
    for y in range(h * scale):
        row = one[(y // scale) * w * 3:(y // scale + 1) * w * 3]
        big += b''.join(bytes(row[x * 3:x * 3 + 3]) * scale for x in range(w))
    save_png(bytes(one), w, h, os.path.join(SHOTS, name + '_1x.png'))
    save_png(bytes(big), w * scale, h * scale, os.path.join(SHOTS, name + f'_{scale}x.png'))


# ------------------------------------------------------------------------------------------------ groups
def grp_wheel(g, comp):
    print('== wheel: Move <-> Decoy over open ground', flush=True)
    g.to_movement(); g.idle(); before = g.slots()
    x, y = g.ground(A)
    for d, label in ((1, 'up'), (-1, 'down')):
        mk = log_mark(); s0 = g.snap(); wheel(d); time.sleep(0.3); s1 = g.snap()
        l = tw(mk)
        check(l and 'Move -> Decoy' in l[-1] and g.slots() == before and s1.get('state') == 2 and not s1.get('action')
              and calls(mk) == 0, f'wheel {label} on open ground: Move -> Decoy, DLL state only (panel 2, no order, decoy '
              f'held, no call) | {l[-1][11:90] if l else "no terrain-wheel line"}')
        if d == 1 and comp:
            time.sleep(0.3); raw = grab()
            check(raw is not None, 'screen captured for the on-screen cursor check')
            if raw:
                r, ox, oy = locate(raw, comp, x, y)
                full = match(raw, comp, ox, oy); icon = match(raw, comp, ox, oy, comp['icon'])
                check(full > 0.9 and icon > 0.9, f'decoy cursor on screen: the composed cursor found at the pointer '
                      f'({full:.0%} of its opaque pixels, {icon:.0%} of the decoy art; screen offset {ox},{oy})')
                crop_save(raw, ox, oy, 'decoy_cursor')
                # mouse moves over open ground keep it
                for dx, dy in ((15, 0), (-10, 12), (0, 0)): g.hover(x + dx, y + dy, 0.2)
                check(g.dll_pending(), 'pointer moves over open ground keep the pending decoy')
                g.hover(x, y, 0.3)
        mk = log_mark(); wheel(d); time.sleep(0.3)
        l = tw(mk)
        check(l and 'Decoy -> Move' in l[-1] and not g.dll_pending() and calls(mk) == 0,
              f'wheel {label} again: Decoy -> Move (wraps; pending cleared, nothing called)')
        if d == 1 and comp:
            time.sleep(0.3); raw = grab()
            check(raw is not None, 'screen captured for the on-screen cursor check')
            if raw:
                icon = match(raw, comp, ox, oy, comp['icon']); arrow = match(raw, comp, ox, oy, (0, 0, 24, 16))
                check(icon < 0.3 and arrow > 0.6, f'back to Move: the decoy art is gone, the arrow stays (decoy art '
                      f'{icon:.0%}, arrow head {arrow:.0%})')
                crop_save(raw, ox, oy, 'move_cursor')
    # two notches in one go come back to Move (wrap)
    mk = log_mark(); wheel(1, 2); time.sleep(0.3)
    check(not g.dll_pending() and len(tw(mk)) == 2, 'two wheel notches: Move -> Decoy -> Move')
    check(g.slots() == before, 'wheel group: decoy still held, nothing deployed')


def grp_transitions(g):
    print('== pending decoy and pointer/input transitions', flush=True)
    g.to_movement(); g.idle(); before = g.slots()
    E = g.elems()
    # enemy: the pending decoy ends at once and the automatic knife follows
    g.centre_on(E[C.SENTRY]); time.sleep(0.3)
    sp = g.on_screen(E[C.SENTRY])
    gp = None
    if sp:
        for dx, dy in ((-120, 40), (-90, -30), (-150, 0), (-60, 60), (100, 40), (60, -60), (-40, 90), (140, -10)):
            x, y = sp[0] + dx, sp[1] + dy
            if not (40 < x < 480 and 80 < y < 380): continue
            g.hover(x, y, 0.3); mk = log_mark(); wheel(1)
            if g.dll_pending(): gp = (x, y); break
        if gp:
            g.hover(*sp); s, ms = g.wait(lambda s: s.get('sel') == C.KNIFE, 2.0)
            dl = lines(mk, 'decoy: pending decoy ended')
            check(not g.dll_pending() and dl and ms is not None and calls(mk) == 0,
                  f'pointer onto an enemy: pending decoy ended, then the automatic knife ({ms} ms) | {dl[-1][11:120] if dl else ""}')
            g.hover(*gp, 0.5)
            check(not g.dll_pending() and g.snap().get('state') == 2, 'back on ground: Move (the decoy is not restored)')
        else:
            note(f'no ground point near the sentry offered the decoy: {tw(mk)[-1][11:140] if tw(mk) else "-"}')
    else:
        note('sentry off screen: enemy transition skipped')
    g = M.restart(g); g = G(); g.to_movement(); g.idle()
    E = g.elems()
    # interface: the pointer into the knapsack / top band ends it
    x, y = g.ground(A); mk = log_mark(); wheel(1)
    g.hover(300, 25, 0.6, confirm=False)
    check(not g.dll_pending() and calls(mk) == 0 and g.slots() == before, 'pointer into the interface (top band): pending decoy ended, nothing deployed')
    # an object (truck / hut / barrel when on screen)
    for name in (C.FRIEND, 'COMANDO', C.TRUCK, C.HUT, C.BARREL):
        e = E.get(name)
        op = g.on_screen(e) if e else None
        if op:
            x, y = g.ground(A); op = g.on_screen(e)
            if not op: continue
            mk = log_mark(); wheel(1); pend = g.dll_pending()
            g.hover(*op, 0.5)
            check(pend and not g.dll_pending() and calls(mk) == 0, f'pointer onto an object ({name}): pending decoy ended')
            break
    else:
        note('no object on screen near the start: object transition skipped')
    # key X: the player's explicit knife (the key is passed on unchanged; the pending decoy ends)
    x, y = g.ground(A); mk = log_mark(); wheel(1); T('post', 'X'); time.sleep(0.6)
    s = g.snap()
    check(not g.dll_pending() and s.get('sel') == C.KNIFE and calls(mk) == 0, f'key X while pending: ended, the knife selected by the player (state {s.get("state")})')
    g.to_movement(); g.idle()
    # right-click while pending
    x, y = g.ground(A); mk = log_mark(); wheel(1); T('seq', 0, f'r:{x},{y}'); time.sleep(0.6)
    check(not g.dll_pending() and calls(mk) == 0 and g.slots() == before, 'right-click while pending: ended, nothing deployed')
    # another commando, then back
    x, y = g.ground(A); mk = log_mark(); wheel(1); T('seq', 0, 'W:95,22', 'c:95,22'); time.sleep(1.0)
    tok = g.snap().get('token'); T('seq', 0, 'W:30,22', 'c:30,22'); time.sleep(1.0)
    check(not g.dll_pending() and calls(mk) == 0 and g.slots() == before and g.snap().get('token') == 'COMANDO',
          f'other commando selected while pending ({tok}): ended, nothing deployed')
    g.to_movement(); g.idle()
    # Q while pending: ended by the key; the original Q drops the decoy where the commando stands
    x, y = g.ground(A); mk = log_mark(); wheel(1); T('post', 'Q'); time.sleep(2.0)
    check(not g.dll_pending() and calls(mk) == 0 and g.slots() == (0, 1, 0),
          'Q while pending: the pending decoy ends; the original Q drops the decoy in place (no sequencer call)')
    x, y = g.ground(A); mk = log_mark(); wheel(1); time.sleep(0.3)
    l = tw(mk)
    check(l and 'decoy not offered' in l[-1] and ('already out' in l[-1] or 'DISPONIBLE 0' in l[-1]) and not g.dll_pending(),
          f'decoy out: the wheel offers Move only | {l[-1][11:130] if l else ""}')
    return M.restart(g)


def walk_success(g, label, during_pending=None, during_walk=None, run=False):
    """wheel to Decoy over the destination, click (double-click = run), optional disturbances; returns the end line"""
    w = g.farther(); x, y = g.client(w); g.hover(x, y, 0.3)
    mk = log_mark(); wheel(1)
    if not g.dll_pending():
        note(f'{label}: decoy not offered at {w}: {tw(mk)[-1][11:140] if tw(mk) else "-"}'); return mk, None
    if during_pending: during_pending(x, y)
    T('seq', 0, f'W:{x},{y}', f'{"d" if run else "c"}:{x},{y}')
    if during_walk:
        M.wait_line(mk, lambda l: 'bound to move' in l, 3); during_walk(x, y)
    M.wait_line(mk, lambda l: 'sequencer: ended in state' in l, 40); time.sleep(0.5)
    e = ended(mk)
    return mk, e[-1] if e else ''


CAM = []   # camera moves seen during the disturbances: (what, before, after)


def camera_keys(x, y):
    g = G(); c0 = g.cam()
    T('sendinput', 'LEFT', 300); time.sleep(0.2); c1 = g.cam(); T('sendinput', 'RIGHT', 300); time.sleep(0.2)
    T('seq', 0, 'K:38', 'K:40')   # posted Up/Down (no hold)
    CAM.append(('arrow keys', c0, c1))


def edge_scroll(x, y):
    g = G(); c0 = g.cam()
    T('seq', 0, 'W:0,240', 'v:0,240'); time.sleep(0.5); c1 = g.cam(); T('seq', 0, f'W:{x},{y}', f'v:{x},{y}')
    CAM.append(('edge scrolling', c0, c1))


def grp_success(g):
    print('== success: deployment after the confirmed arrival; camera during the sequence', flush=True)
    g.to_movement(); g.idle()
    if g.slots() != (1, 0, 0): g = G(); g = M.restart(g); g = G()
    mk, e = walk_success(g, 'camera keys', during_pending=camera_keys, during_walk=camera_keys)
    cam = lines(mk, 'sequencer: ending input')
    check(e and 'decoy placed' in e and calls(mk) == 1 and g.slots() == (0, 1, 0) and not cam,
          f'decoy deployed once after the confirmed arrival; camera arrow keys while pending and while walking did not '
          f'cancel | {e[11:160] if e else "no end line"}')
    moved = [c for c in CAM if c[1] != c[2]]
    check(len(CAM) == 2 and len(moved) == 2, f'the camera really scrolled with the arrow keys while pending and while walking {CAM}')
    bound = lines(mk, 'bound to move'); conf = lines(mk, 'CONFIRMED'); clk = lines(mk, 'destination click at')
    check(clk and 'decoy cursor was on screen' in clk[-1] and bound and conf, 'the click was the original Move (bound, confirmed)')
    st = [l for l in log_since(mk).splitlines() if '] move #' in l and 'arrived at step' in l]
    p = [l for l in log_since(mk).splitlines() if 'OnCommand(5, 0x25) called once' in l]
    if st and p: check(C.stamp(st[-1]) <= C.stamp(p[-1]), 'the call came after the arrival line')
    s = g.snap()
    check(s.get('state') in (2, 4) and not g.dll_pending(), 'after the deployment: back to Move (no pending decoy)')
    g.idle(); x, y = g.ground(A); mk2 = log_mark(); wheel(1); time.sleep(0.3)
    l = tw(mk2)
    check(l and 'not offered' in l[-1] and calls(mk2) == 0, f'after the deployment the decoy is no longer offered | {l[-1][11:130] if l else ""}')
    time.sleep(2.0)
    check(calls(mk) == 1, 'no automatic retry or second call')
    # edge scrolling during the walk (new mission)
    g = M.restart(g); g = G(); g.to_movement(); g.idle()
    mk, e = walk_success(g, 'edge scrolling', during_walk=edge_scroll)
    check(e and 'decoy placed' in e and calls(mk) == 1 and CAM and CAM[-1][0] == 'edge scrolling' and CAM[-1][1] != CAM[-1][2],
          f'edge scrolling during the walk (camera {CAM[-1][1:] if CAM else "?"}) did not cancel; deployed once | {e[11:120] if e else ""}')
    # double-click run
    g = M.restart(g); g = G(); g.to_movement(); g.idle()
    mk, e = walk_success(g, 'run', run=True)
    check(e and 'decoy placed' in e and calls(mk) == 1 and any('run' in l for l in lines(mk, 'started at step')),
          f'double-click (run) with the decoy: deployed once after the arrival | {e[11:120] if e else ""}')
    return M.restart(g)


def no_deploy(g, mk, label, before, wait=3.0, need='bound to move'):
    time.sleep(wait)
    s = g.slots(); e = ended(mk)
    reached = not need or any(need in l for l in M.seq_lines(mk))
    check(s == before and calls(mk) == 0 and e and 'NOT deployed' in e[-1] and reached,
          f'{label}: no decoy (slots {s}), no call{"" if reached else " - SCENARIO NOT REACHED: no " + repr(need)} | '
          f'{e[-1][11:150] if e else "no end line"}')


def arm_at(g, w):
    x, y = g.client(w); g.hover(x, y, 0.3); mk = log_mark(); wheel(1)
    return x, y, mk, g.dll_pending()


def grp_negative(g):
    print('== negative: never deployed', flush=True)
    g.to_movement(); g.idle(); before = g.slots()
    if before != (1, 0, 0): g = M.restart(g); g = G(); before = g.slots()
    # right-click during the walk
    x, y, mk, ok = arm_at(g, g.farther()); T('seq', 0, f'c:{x},{y}'); time.sleep(1.2); g.rclick_near_unit()
    no_deploy(g, mk, 'right-click during the walk', before)
    g.idle(); g.click_world(A); M.end_of(log_mark(), 30); g.idle()
    # replacement click during the walk
    w = g.farther(); x, y = g.client(w); p = g.unit_pos(); t2 = ((p[0] + w[0]) / 2, (p[1] + w[1]) / 2 + 6)
    x2, y2 = g.client(t2, recentre=False); g.hover(x, y, 0.3); mk = log_mark(); wheel(1)
    T('seq', 0, f'c:{x},{y}'); time.sleep(1.5); T('seq', 0, f'W:{x2},{y2}', f'c:{x2},{y2}')
    M.wait_line(mk, lambda l: 'arrived at step' in l, 30); no_deploy(g, mk, 'replacement click during the walk', before, 1.0)
    g.idle()
    # adjusted destination (F.17 point): record what the player sees and whether the decoy is offered
    g.click_world(A); M.end_of(log_mark(), 20); g.idle()
    x, y = g.client(ADJ); g.hover(x, y, 0.4)
    tl = [l for l in X.log_text().splitlines() if '] target:' in l]
    mk = log_mark(); wheel(1); l = tw(mk)
    if g.dll_pending():
        T('seq', 0, f'c:{x},{y}'); M.end_of(mk, 20)
        no_deploy(g, mk, 'adjusted destination (offered, then refused at the bind)', before, 1.0, need='destination click at')
        bl = [l for l in lines(mk, 'move #') if 'started at step' in l]
        note(f'adjusted destination: {bl[-1][11:200] if bl else "no move line"}')
    else:
        check(l and 'not offered' in l[-1], f'adjusted destination: decoy not offered where the game would redirect | {l[-1][11:150] if l else ""}')
        note(f'adjusted destination hover: {tl[-1][11:260] if tl else "-"}')
    g.idle(); g.click_world(A); M.end_of(log_mark(), 20); g.idle()
    # unobserved arrival (test hook)
    x, y, mk, ok = arm_at(g, g.farther()); T('seq', 0, f'c:{x},{y}')
    M.wait_line(mk, lambda l: 'bound to move' in l, 3); T('seq', 0, 'm:CEC_TEST_MOVE_BLIND,200')
    M.end_of(mk, 20); no_deploy(g, mk, 'arrival inside unobserved logic steps', before, 2.0)
    g.idle()
    # pause key during the walk
    x, y, mk, ok = arm_at(g, g.farther()); T('seq', 0, f'c:{x},{y}'); time.sleep(1.0); T('post', 'P'); time.sleep(0.8); T('post', 'P')
    M.wait_line(mk, lambda l: 'arrived at step' in l, 30); no_deploy(g, mk, 'pause key during the walk', before, 1.0)
    g.idle(); g.click_world(A); M.end_of(log_mark(), 60); g.idle()
    # unreachable destination
    dest = M.unreachable_point(g)
    if dest:
        g.hover(*dest, 0.3); mk = log_mark(); wheel(1)
        if g.dll_pending():
            T('seq', 0, f'W:{dest[0]},{dest[1]}', f'c:{dest[0]},{dest[1]}'); M.end_of(mk, 15)
            no_deploy(g, mk, 'unreachable destination', before, 1.0, need='destination click at')
        else:
            l = tw(mk); note(f'unreachable point: decoy not offered | {l[-1][11:140] if l else "-"}')
    else:
        note('unreachable: sentry off screen (skipped)')
    g.to_movement()
    # mission restart during the walk
    x, y, mk, ok = arm_at(g, g.farther()); T('seq', 0, f'c:{x},{y}'); time.sleep(1.0)
    g = M.restart(g); g = G(); time.sleep(1.0)
    e = ended(mk)
    check(calls(mk) == 0 and e and g.slots() == (1, 0, 0), f'mission restart during the walk: ended, no call, decoy held | {e[-1][11:140] if e else ""}')
    return g


def grp_original(g):
    print('== original decoy controls', flush=True)
    g.to_movement(); g.idle()
    if g.slots() != (1, 0, 0): g = M.restart(g); g = G()
    mk = log_mark(); T('post', 'Q'); time.sleep(2.0)
    check(g.slots() == (0, 1, 0) and not M.seq_lines(mk), 'original Q drops the decoy (sequencer not involved)')
    s0 = g.slots(); T('post', 'I'); time.sleep(1.2); s1 = g.slots(); T('post', 'I'); time.sleep(1.2); s2 = g.slots()
    check(s1 != s0 and s2 == s0, f'original I switches the decoy on/off and back (slots {s0} -> {s1} -> {s2})')
    # retrieval: the original game's own way - Hand (H), then a click on the lying decoy (CUR_COGER); the DLL does
    # not take part (contextual retrieval is not implemented)
    E = g.elems(); d = next((e for n, e in E.items() if n.startswith('SEGNUELO')), None)
    dp = g.on_screen(d) if d else None
    if dp:
        g.hover(*dp, 0.4); c2 = g.cursor()
        T('post', 'H'); time.sleep(0.5); g.hover(dp[0] + 1, dp[1], 0.4); ch = g.cursor()
        mk = log_mark(); T('seq', 0, f'c:{dp[0] + 1},{dp[1]}'); time.sleep(5.0)
        check(g.slots() == (1, 0, 0) and not M.seq_lines(mk) and calls(mk) == 0,
              f'original retrieval: Hand + click on the lying decoy picks it up (cursor in Move {c2}, with the hand {ch}); '
              f'the sequencer is not involved')
        g.to_movement(); g.idle()
        x, y = g.ground(A); mk = log_mark(); wheel(1)
        check(g.dll_pending(), 'after the retrieval the wheel offers the decoy again')
        wheel(1)
    else:
        note('placed decoy not on screen: retrieval skipped')
    return M.restart(g)


def grp_load(g):
    print('== saved game loaded during the walk', flush=True)
    g.to_movement(); g.idle()
    x, y, mk, ok = arm_at(g, g.farther()); T('seq', 0, f'c:{x},{y}'); time.sleep(1.0)
    py = os.path.join(ROOT, 'tools', 'vendor', 'venv', 'bin', 'python')
    out = subprocess.run([py, '-I', os.path.join(HERE, 'stage43_life.py'), 'load'], capture_output=True, text=True).stdout
    print('  load: ' + (out.strip().splitlines()[-1][:100] if out.strip() else 'no output'), flush=True)
    g = G(); g.idle(10); time.sleep(1.0)
    e = ended(mk)
    check(ok and calls(mk) == 0 and e and 'NOT deployed' in e[-1], f'saved game loaded during the walk: ended, no call | {e[-1][11:140] if e else ""}')
    sl = g.slots()
    x, y = g.ground(A); mk = log_mark(); wheel(1); time.sleep(0.3); l = tw(mk)
    want = 'Move -> Decoy' if sl == (1, 0, 0) else 'not offered'
    check(l and want in l[-1], f'after the load (decoy slots {sl}) the wheel follows the loaded game: {want} | {l[-1][11:120] if l else ""}')
    if g.dll_pending(): wheel(1)
    return M.restart(g)


def grp_off(g):
    """a session where the contextual decoy is off (CEC_DECOY_CONTEXT=0, CEC_CURSOR_H2=0, or missing/invalid artwork)"""
    print('== contextual decoy off: original Stage 4.6 wheel on ground', flush=True)
    lt = X.log_text()
    h2 = [l for l in lt.splitlines() if 'H-2 installed' in l]
    check('contextual decoy ON' not in lt and (not h2 or ('cursors for items none' in h2[-1] and 'move-camera cursor' in h2[-1])),
          'contextual decoy off; H-2 not installed or only for the move-camera cursor (Stage 8.1) | '
          + (h2[-1][11:40] + '...' + h2[-1][-80:] if h2 else 'H-2 not installed'))
    if 'CEC_TEST_ART_FILE' in os.environ.get('CEC_EXPECT', '') or 'artwork NOT available' in lt:
        al = [l for l in lt.splitlines() if '] decoy cursor artwork' in l]
        check(al and 'NOT available' in al[-1], f'missing/invalid artwork reported, feature off | {al[-1][11:200] if al else ""}')
    g.to_movement(); g.idle(); x, y = g.ground(A)
    mk = log_mark(); wheel(1); s, ms = g.wait(lambda s: s.get('sel') == C.KNIFE, 2.0)
    check(ms is not None and not tw(mk), f'wheel on ground in Move: the knife as in Stage 4.6 (no terrain cycle) ({ms} ms)')
    g.to_movement()
    mk = log_mark(); T('post', 'Q'); time.sleep(2.0)
    check(g.slots() == (0, 1, 0) and not M.seq_lines(mk), 'original Q still drops the decoy')
    return M.restart(g)


def grp_badlut(g):
    """session with CEC_TEST_H2_BADLUT=1: the game's live cursor palette differs from the expected one"""
    print('== H-2 palette check refuses (test hook)', flush=True)
    g.to_movement(); g.idle(); x, y = g.ground(A)
    mk = log_mark(); wheel(1); time.sleep(0.8)
    lt = log_since(mk)
    check('contextual cursor disabled' in lt and not g.dll_pending() and calls(mk) == 0,
          'palette mismatch: H-2 refuses at the first draw, the pending decoy ends, nothing called')
    raw = grab(); comp = composite()
    if raw and comp:
        r, ox, oy = locate(raw, comp, x, y)
        check(match(raw, comp, ox, oy, comp['icon']) < 0.3, 'palette mismatch: no decoy art on screen (the original arrow)')
    mk = log_mark(); wheel(1); time.sleep(0.3); l = tw(mk)
    check(l and 'contextual cursor unavailable' in l[-1] and not g.dll_pending(), f'afterwards the decoy is not offered | {l[-1][11:140] if l else ""}')


def main():
    which = sys.argv[1:] or ['wheel', 'transitions', 'success', 'negative', 'original', 'load']
    if which == ['badlut']:
        g = G(); grp_badlut(g)
        r = X.results; print(f'\n{sum(r)}/{len(r)} checks passed', flush=True); sys.exit(0 if all(r) else 1)
    if which == ['off']:
        g = G(); g = M.restart(g); g = G(); grp_off(g)
        r = X.results; print(f'\n{sum(r)}/{len(r)} checks passed', flush=True); sys.exit(0 if all(r) else 1)
    lt = X.log_text()
    if 'CEC_TEST_HOOKS=1' not in lt or 'CEC_MOVE_DIAG=1' not in lt or 'CEC_TARGET_DIAG=1' not in lt:
        sys.exit('needs a session with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1')
    check('decoy cursor artwork composed' in lt, 'startup: the decoy cursor composed from the install (read-only)')
    check('H-2 installed' in lt, 'startup: H-2 verified and installed')
    check('contextual decoy ON' in lt, 'startup: contextual decoy on (default)')
    comp = composite()
    check(comp is not None, 'composite rebuilt by the native preview tool from the same file (for the screen match)')
    g = G()
    g = M.restart(g); g = G()
    if 'wheel' in which: grp_wheel(g, comp)
    if 'transitions' in which: g = grp_transitions(g); g = G()
    if 'success' in which: g = grp_success(g); g = G()
    if 'negative' in which: g = grp_negative(g); g = G()
    if 'original' in which: g = grp_original(g); g = G()
    if 'load' in which: g = grp_load(g); g = G()
    T('seq', 0, 'm:CEC_TEST_CONTEXT_STATS'); time.sleep(0.5)
    for k in ('movement stats:', 'decoy stats:'):
        st = [l for l in X.log_text().splitlines() if k in l]
        if st: print('  ' + st[-1][11:], flush=True)
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
