"""devloop.py against a stand-in for the receiver: python3 -m unittest discover tests"""
import contextlib
import io
import os
import socket
import struct
import sys
import tempfile
import threading
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import devloop

KEY = b'abcdefgh2345'
FREEZE = b'mygame: no frame for 60 s\n'
CRASH = (b'CRASH mygame: data abort in thread main, pc 00101234, lr 00101200, sp 08001000, address 00000010, '
         b'status 00000005\n')


class Console(threading.Thread):
    """The protocol from PROTOCOL.md. Starting a program "restarts" the receiver at once and leaves a report."""

    def __init__(self):
        super().__init__(daemon=True)
        self.files, self.boot, self.ran, self.note = {}, 1, [], None
        self.s = socket.create_server(('127.0.0.1', 0))
        self.port = self.s.getsockname()[1]
        self.start()

    def run(self):
        while True:
            try:
                c, _ = self.s.accept()
            except OSError:
                return
            with c, c.makefile('rb') as f:
                if f.read(32) != KEY.ljust(32, b'\0'):
                    continue
                cmd = f.read(4)[:1]
                n, size = struct.unpack('<II', f.read(8))
                path, data = f.read(n).decode(), f.read(size)
                status, out = 0, b''
                if cmd == b'P':
                    out = struct.pack('<III', self.boot, 0, 3)
                elif cmd == b'W':
                    self.files[path] = data
                elif path not in self.files:
                    status = 3
                elif cmd == b'R':
                    out = self.files[path]
                elif cmd == b'D':
                    del self.files[path]
                elif cmd == b'X':
                    self.ran.append((path, dict(self.files)))
                    self.files['/3ds/report.txt'] = b'fine'
                    if self.note:
                        self.files[devloop.FROZE] = self.note
                    self.boot += 1
                c.sendall(struct.pack('<II', status, len(out)) + out)


class Loop(unittest.TestCase):
    def setUp(self):
        self.console = Console()
        self.addCleanup(self.console.s.close)
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.dir, devloop.PORT, devloop.CONFIG = d.name, self.console.port, os.path.join(d.name, 'config')
        for name in ('build.3dsx', 'test.txt'):
            devloop.write(self.path(name), name.encode())

    def path(self, name):
        return os.path.join(self.dir, name)

    def pair(self):
        devloop.pair('127.0.0.1', 'ABCD-EFGH-2345')

    def play(self, get='/3ds/report.txt'):
        return devloop.play(self.path('build.3dsx'), '/3ds/build.3dsx', [(self.path('test.txt'), '/3ds/test.txt')],
                            [(get, self.path('report.txt'))], 10)

    def test_wrong_code_saves_nothing(self):
        with self.assertRaises(ConnectionError):
            devloop.pair('127.0.0.1', 'wrongcode')
        self.assertFalse(os.path.exists(devloop.CONFIG))

    def test_play_fetches_and_cleans_up(self):
        self.pair()
        self.assertEqual(self.play(), 0)
        path, card = self.console.ran[0]
        self.assertEqual((path, card['/3ds/test.txt']), ('/3ds/build.3dsx', b'test.txt'))
        self.assertEqual(devloop.read(self.path('report.txt')), b'fine')
        self.assertNotIn('/3ds/test.txt', self.console.files)

    def test_missing_result_is_a_failure(self):
        self.pair()
        self.assertEqual(self.play(get='/3ds/none.txt'), 1)
        self.assertNotIn('/3ds/test.txt', self.console.files)

    def test_a_freeze_is_a_failure_with_its_log(self):
        self.pair()
        self.console.note = FREEZE
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(self.play(), 1)
        self.assertIn('FROZE, the watchdog restarted the 3DS: mygame: no frame for 60 s', out.getvalue())
        self.assertEqual(devloop.read(self.path('report.txt')), b'fine')
        self.assertEqual(self.console.files.keys(), {'/3ds/build.3dsx', '/3ds/report.txt'})

    def test_an_unread_freeze_stops_the_next_run(self):
        self.pair()
        self.console.files[devloop.FROZE] = FREEZE
        with self.assertRaisesRegex(devloop.Refused, 'an earlier run froze .* mygame'):
            self.play()
        self.assertEqual(self.console.ran, [])
        self.assertIn(devloop.FROZE, self.console.files)

    def test_a_crash_is_told_apart_from_a_freeze(self):
        self.pair()
        self.console.note = CRASH
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(self.play(), 1)
        self.assertIn('CRASHED, the watchdog restarted the 3DS: mygame: data abort in thread main, pc 00101234', out.getvalue())
        self.assertNotIn('FROZE', out.getvalue())
        self.assertEqual(devloop.read(self.path('report.txt')), b'fine')
        self.assertEqual(self.console.files.keys(), {'/3ds/build.3dsx', '/3ds/report.txt'})

    def test_an_unread_crash_stops_the_next_run(self):
        self.pair()
        self.console.files[devloop.FROZE] = CRASH
        with self.assertRaisesRegex(devloop.Refused, 'an earlier run crashed .* mygame: data abort'):
            self.play()
        self.assertEqual(self.console.ran, [])
        self.assertIn(devloop.FROZE, self.console.files)

    def test_play_keeps_a_file_that_was_there(self):
        self.pair()
        self.console.files['/3ds/test.txt'] = b'mine'
        with self.assertRaises(devloop.Refused):
            self.play()
        self.assertEqual(self.console.files['/3ds/test.txt'], b'mine')
        self.assertEqual(self.console.ran, [])

    def test_paths_outside_are_refused(self):
        self.pair()
        for card in ('/luma/x', '/3ds/../x', '/3ds/', 'x'):
            with self.assertRaises(devloop.Refused):
                devloop.put(self.path('test.txt'), card)


if __name__ == '__main__':
    unittest.main()
