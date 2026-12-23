"""Render a local HTML file to PDF with the installed Firefox: headless, a throwaway profile in a temporary
directory (the user's own Firefox profile is never used), driven through Firefox's built-in Marionette protocol
(WebDriver:Print, A4, no margins, backgrounds on). Usage: python -I render_pdf.py <in.html> <out.pdf>"""
import base64, json, os, shutil, socket, subprocess, sys, tempfile, time

PORT = 28291


def send(sock, msg_id, cmd, params):
    data = json.dumps([0, msg_id, cmd, params]).encode()
    sock.sendall(str(len(data)).encode() + b':' + data)
    return recv(sock)


def recv(sock):
    buf = b''
    while b':' not in buf:
        buf += sock.recv(1)
    n, rest = buf.split(b':', 1)
    n = int(n)
    while len(rest) < n:
        rest += sock.recv(n - len(rest))
    return json.loads(rest)


def main():
    src, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    prof = tempfile.mkdtemp(prefix='cec_ff_')
    with open(os.path.join(prof, 'user.js'), 'w') as f:
        f.write(f'user_pref("marionette.port", {PORT});\nuser_pref("browser.shell.checkDefaultBrowser", false);\n'
                'user_pref("datareporting.policy.dataSubmissionEnabled", false);\nuser_pref("toolkit.telemetry.enabled", false);\n'
                'user_pref("app.update.enabled", false);\nuser_pref("browser.startup.homepage_override.mstone", "ignore");\n')
    env = dict(os.environ, MOZ_HEADLESS='1')
    ff = subprocess.Popen(['firefox', '--headless', '--marionette', '--no-remote', '--profile', prof, 'about:blank'],
                          env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        sock = None
        for _ in range(60):
            try:
                sock = socket.create_connection(('127.0.0.1', PORT), timeout=30)
                break
            except OSError:
                time.sleep(0.5)
        if not sock:
            sys.exit('Firefox Marionette did not start')
        recv(sock)  # hello
        r = send(sock, 1, 'WebDriver:NewSession', {'capabilities': {}})
        if r[2]: sys.exit(f'NewSession: {r[2]}')
        r = send(sock, 2, 'WebDriver:Navigate', {'url': 'file://' + src})
        if r[2]: sys.exit(f'Navigate: {r[2]}')
        time.sleep(1.0)  # web fonts
        r = send(sock, 3, 'WebDriver:Print', {'orientation': 'portrait', 'scale': 1, 'background': True,
                                              'page': {'width': 21.0, 'height': 29.7},
                                              'margin': {'top': 0, 'bottom': 0, 'left': 0, 'right': 0},
                                              'shrinkToFit': False})
        if r[2]: sys.exit(f'Print: {r[2]}')
        with open(out, 'wb') as f:
            f.write(base64.b64decode(r[3]['value']))
        try: send(sock, 4, 'Marionette:Quit', {'flags': ['eForceQuit']})
        except Exception: pass
    finally:
        try: ff.wait(timeout=10)
        except subprocess.TimeoutExpired: ff.kill()
        shutil.rmtree(prof, ignore_errors=True)
    print('wrote', out)


if __name__ == '__main__':
    main()
