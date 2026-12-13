#!/usr/bin/env python3
# PSFlyCast - the local server shell/ps5/tests/tls/run.sh tests ps5_tls.cpp against: answers of
# every shape, well made or not, over TLS (a certificate the client trusts, the same with TLS 1.2
# only, one from an authority it does not) and over plain HTTP. Written by hand on a raw socket,
# not http.server, so that an answer can be as broken as a server's can be.
#
#   server.py <folder with srv.pem, srv.key, bad.pem, bad.key> <ports file>
#
# The ports (chosen by the system) go into the ports file as "tls tls12 untrusted plain".
#
# Copyright 2026 Press5elect and the PSFlyCast contributors
# SPDX-License-Identifier: GPL-3.0-or-later
import os, socket, ssl, struct, sys, threading, time

folder, ports_file = sys.argv[1], sys.argv[2]
HUGE = 9 * 1024 * 1024  # over the client's 8 MiB for a request()
BIG = bytes((i * 7 + 3) & 0xFF for i in range(3 * 1024 * 1024 + 123))
ports = {}


def answer(code, body, extra=b''):
    return (b'HTTP/1.1 %d X\r\nContent-Length: %d\r\n' % (code, len(body)) + extra + b'\r\n' + body)


def chunked(parts, extra=b''):
    out = b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n' + extra + b'\r\n'
    for p in parts:
        out += b'%x\r\n' % len(p) + p + b'\r\n'
    return out + b'0\r\n\r\n'


def handle(c):
    try:
        data = b''
        while b'\r\n\r\n' not in data:
            d = c.recv(65536)
            if not d:
                return
            data += d
        head, _, body = data.partition(b'\r\n\r\n')
        lines = head.decode('latin-1').split('\r\n')
        method, path = lines[0].split(' ')[0], lines[0].split(' ')[1]
        headers = {}
        for line in lines[1:]:
            k, _, v = line.partition(':')
            headers[k.strip().lower()] = v.strip()
        want = int(headers.get('content-length', '0'))
        while len(body) < want:
            d = c.recv(65536)
            if not d:
                break
            body += d
        send = c.sendall
        here = 'localhost:%d' % ports['tls']
        if path == '/ok':
            send(answer(200, b'hello ua=' + headers.get('user-agent', '').encode()))
        elif path == '/echo':
            # What arrived: the method, the body, and whether it carried an Authorization.
            send(answer(200, b'%s %s auth=%s' % (method.encode(), body, b'yes' if 'authorization' in headers else b'no')))
        elif path == '/chunked':
            send(chunked([b'chunk-one,', b'chunk-two,', b'x' * 20000, b'y' * 40000]))
        elif path == '/chunk-ext':
            send(b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n'
                 b'5;name=value\r\nhello\r\n6 ; x="y"\r\n world\r\n0\r\nTrailer-One: 1\r\nTrailer-Two: 2\r\n\r\n')
        elif path == '/bad-chunk':
            send(b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\nzz\r\nxx\r\n0\r\n\r\n')
        elif path == '/bad-chunk-sign':
            send(b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n-5\r\nhello\r\n0\r\n\r\n')
        elif path == '/close':
            send(b'HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nuntil the close, ' + b'z' * 50000)
        elif path == '/short':
            send(b'HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\nonly some')
        elif path in ('/reset', '/reset-length', '/reset-chunked', '/reset-no-body'):
            send({'/reset': b'HTTP/1.1 200 OK\r\nConnection: close\r\n\r\npartial',
                  '/reset-length': b'HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\npartial',
                  '/reset-chunked': b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n7\r\npartial\r\n',
                  '/reset-no-body': b'HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n'}[path])
            time.sleep(0.05)
            # Linger 0: the close is a reset, and SSLSocket.close() sends no TLS goodbye.
            c.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))
            c.close()
            return
        elif path == '/fragment':
            send(answer(302, b'', b'Location: /ok#part\r\n'))
        elif path == '/control-location':
            # A lone CR inside the value: the next request's head would get a line of the server's.
            send(answer(302, b'', b'Location: /ok\rX-Injected: 1\r\n'))
        elif path == '/nul-location':
            send(answer(302, b'', b'Location: /o\x00k\r\n'))
        elif path == '/continue':
            send(b'HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 103 Early Hints\r\nLink: </x>\r\n\r\n' + answer(200, b'after 1xx'))
        elif path == '/endless-103':
            try:
                while True:
                    send(b'HTTP/1.1 103 Early Hints\r\nLink: </x>\r\n\r\n')
                    time.sleep(0.005)
            except Exception:
                pass
        elif path == '/dir/page?q=1':
            send(answer(302, b'', b'Location: ?q=2\r\n'))
        elif path == '/dir/page?q=2':
            send(answer(200, b'q2'))
        elif path == '/dir/rel':
            send(answer(301, b'', b'Location: sibling\r\n'))
        elif path == '/dir/sibling':
            send(answer(200, b'sibling'))
        elif path == '/abs':
            send(answer(302, b'', b'Location: https://%s/ok\r\n' % here.encode()))
        elif path == '/to-plain':
            send(answer(302, b'', b'Location: http://localhost:%d/ok\r\n' % ports['plain']))
        elif path == '/post-307-same':
            send(answer(307, b'', b'Location: /echo\r\n'))
        elif path == '/post-307-other':
            # Another host: the same server, by its address rather than its name.
            send(answer(307, b'', b'Location: https://127.0.0.1:%d/echo\r\n' % ports['tls']))
        elif path == '/post-303-other':
            send(answer(303, b'', b'Location: http://127.0.0.1:%d/echo\r\n' % ports['plain']))
        elif path == '/get-302-other':
            send(answer(302, b'', b'Location: http://127.0.0.1:%d/echo\r\n' % ports['plain']))
        elif path == '/loop':
            send(answer(302, b'', b'Location: /loop\r\n'))
        elif path == '/bad-length':
            send(b'HTTP/1.1 200 OK\r\nContent-Length: abc\r\n\r\nhello')
        elif path == '/bad-length-neg':
            send(b'HTTP/1.1 200 OK\r\nContent-Length: -5\r\n\r\nhello')
        elif path == '/bad-length-tail':
            send(b'HTTP/1.1 200 OK\r\nContent-Length: 5x\r\n\r\nhello')
        elif path == '/long-header':
            send(b'HTTP/1.1 200 OK\r\nX-Long: ' + b'a' * 20000 + b'\r\nContent-Length: 2\r\n\r\nok')
        elif path == '/near-cap-header':
            send(b'HTTP/1.1 200 OK\r\nX-Long: ' + b'a' * 16000 + b'\r\nContent-Length: 2\r\n\r\nok')
        elif path == '/not-http':
            send(b'SSH-2.0-OpenSSH\r\n\r\n')
        elif path == '/missing':
            send(answer(404, b'{"Error":"not here"}'))
        elif path == '/huge':
            send(b'HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n' % HUGE)
            block = b'h' * 65536
            for _ in range(HUGE // 65536):
                send(block)
        elif path == '/big':
            send(answer(200, BIG))
        elif path == '/big-chunked':
            send(chunked([BIG[i:i + 70000] for i in range(0, len(BIG), 70000)]))
        else:
            send(answer(404, b'no such case'))
    except Exception:
        pass
    finally:
        try:
            c.close()
        except Exception:
            pass


def serve(name, context):
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(('127.0.0.1', 0))
    s.listen(64)
    ports[name] = s.getsockname()[1]

    def loop():
        while True:
            raw, _ = s.accept()

            def one(raw=raw):
                c = raw
                if context is not None:
                    try:
                        raw.settimeout(10)
                        c = context.wrap_socket(raw, server_side=True)
                    except Exception:
                        raw.close()
                        return
                handle(c)
            threading.Thread(target=one, daemon=True).start()
    threading.Thread(target=loop, daemon=True).start()


def context(cert, key, tls12=False):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(os.path.join(folder, cert), os.path.join(folder, key))
    if tls12:
        ctx.maximum_version = ssl.TLSVersion.TLSv1_2
    return ctx


serve('tls', context('srv.pem', 'srv.key'))
serve('tls12', context('srv.pem', 'srv.key', tls12=True))
serve('untrusted', context('bad.pem', 'bad.key'))
serve('plain', None)
with open(ports_file + '.part', 'w') as f:
    f.write('%d %d %d %d\n' % (ports['tls'], ports['tls12'], ports['untrusted'], ports['plain']))
os.rename(ports_file + '.part', ports_file)
while True:
    time.sleep(3600)
